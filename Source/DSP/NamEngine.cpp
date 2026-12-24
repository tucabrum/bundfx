// Compilado na biblioteca bundfx_nam (C++20, junto com o NeuralAmpModelerCore e o Eigen).
#include "NamEngine.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"

namespace timbre
{
namespace
{
    /** Conversor de taxa em fluxo continuo: sinc janelado (Blackman), 32 pontos, 1024 fases.
        Entrada e saida em qualquer quantidade; pos avanca "ratio" amostras de entrada por saida. */
    class StreamResampler
    {
    public:
        void setup (double inRate, double outRate)
        {
            ratio = inRate / outRate;
            const double fc = 0.47 * std::min (1.0, outRate / inRate);  // ciclos por amostra de entrada
            table.assign ((size_t) (kPhases + 1) * kTaps, 0.0f);
            for (int ph = 0; ph <= kPhases; ++ph)
            {
                const double frac = (double) ph / kPhases;
                double sum = 0.0;
                for (int k = 0; k < kTaps; ++k)
                {
                    const double t = (double) (k - kHalf + 1) - frac;  // distancia ate a amostra k
                    const double x = 2.0 * fc * t;
                    const double sinc = std::abs (x) < 1e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
                    const double w = t / (double) kHalf;               // -1..1
                    const double win = std::abs (w) >= 1.0 ? 0.0
                                     : 0.42 + 0.5 * std::cos (kPi * w) + 0.08 * std::cos (2.0 * kPi * w);
                    const double h = 2.0 * fc * sinc * win;
                    table[(size_t) ph * kTaps + (size_t) k] = (float) h;
                    sum += h;
                }
                for (int k = 0; k < kTaps; ++k)  // ganho DC exato em todas as fases
                    table[(size_t) ph * kTaps + (size_t) k] = (float) (table[(size_t) ph * kTaps + (size_t) k] / sum);
            }
            reset();
        }

        void reset()
        {
            std::fill (std::begin (ring), std::end (ring), 0.0f);
            written = kHalf;   // historico de zeros: a primeira saida ja tem vizinhos
            pos = 0.0;
        }

        void push (float x) noexcept { ring[(size_t) (written++ & kMask)] = x; }

        bool canPop() const noexcept { return (long long) pos + kHalf < written; }

        float pop() noexcept
        {
            const auto i0 = (long long) pos;
            const double frac = pos - (double) i0;
            const float* h = table.data() + (size_t) (frac * kPhases + 0.5) * kTaps;
            float acc = 0.0f;
            long long idx = i0 - kHalf + 1;
            for (int k = 0; k < kTaps; ++k, ++idx)
                acc += h[k] * ring[(size_t) (idx & kMask)];
            pos += ratio;
            return acc;
        }

    private:
        static constexpr int kHalf = 16, kTaps = 2 * kHalf, kPhases = 1024;
        static constexpr long long kMask = 8191;
        static constexpr double kPi = 3.14159265358979323846;
        float ring[8192] {};
        std::vector<float> table;
        long long written = 0;
        double pos = 0.0, ratio = 1.0;
    };

    /** Fila simples de amostras ja convertidas de volta para a taxa da placa. */
    struct SampleFifo
    {
        std::vector<float> data;
        size_t head = 0, count = 0;
        void setSize (size_t n) { data.assign (n, 0.0f); head = count = 0; }
        void push (float x) noexcept
        {
            if (count == data.size()) return;  // cheia: nao deve acontecer
            data[(head + count) % data.size()] = x;
            ++count;
        }
        float pop() noexcept
        {
            if (count == 0) return 0.0f;
            const float x = data[head];
            head = (head + 1) % data.size();
            --count;
            return x;
        }
    };
} // namespace

struct NamModel::Impl
{
    std::unique_ptr<nam::DSP> dsp;
    std::string architecture, gear;
    double modelRate = 48000.0, deviceRate = 48000.0;
    bool resampling = false;
    int chunk = 512;          // maior bloco que o modelo recebe de uma vez
    float normGain = 1.0f;

    StreamResampler up, down;
    SampleFifo outFifo;
    std::vector<float> inBuf, outBuf;

    void prepare (double newDeviceRate, int maxBlock)
    {
        deviceRate = newDeviceRate;
        resampling = std::abs (deviceRate - modelRate) > 1.0;
        maxBlock = std::max (maxBlock, 16);
        chunk = resampling ? (int) std::ceil (maxBlock * modelRate / deviceRate) + 8 : maxBlock;
        inBuf.assign ((size_t) chunk, 0.0f);
        outBuf.assign ((size_t) chunk, 0.0f);
        dsp->Reset (modelRate, chunk);   // tambem aquece o modelo (prewarm)
        if (resampling)
        {
            up.setup (deviceRate, modelRate);
            down.setup (modelRate, deviceRate);
            outFifo.setSize ((size_t) maxBlock * 4 + 256);
            primeFifo();
        }
    }

    void primeFifo()
    {
        // folga para os dois conversores terem historico suficiente: ~64 amostras (1,3 ms a 48 kHz)
        for (int i = 0; i < 64; ++i) outFifo.push (0.0f);
    }

    void runModel (int n) noexcept
    {
        float* in = inBuf.data();
        float* out = outBuf.data();
        dsp->process (&in, &out, n);
    }

    void process (const float* in, float* out, int n) noexcept
    {
        if (! resampling)
        {
            for (int start = 0; start < n; start += chunk)
            {
                const int len = std::min (chunk, n - start);
                std::copy (in + start, in + start + len, inBuf.data());
                runModel (len);
                std::copy (outBuf.data(), outBuf.data() + len, out + start);
            }
            return;
        }

        int m = 0;
        for (int i = 0; i < n; ++i)
        {
            up.push (in[i]);
            while (up.canPop())
            {
                inBuf[(size_t) m++] = up.pop();
                if (m == chunk) { flushModel (m); m = 0; }
            }
        }
        if (m > 0) flushModel (m);

        for (int i = 0; i < n; ++i)
            out[i] = outFifo.pop();
    }

    void flushModel (int m) noexcept
    {
        runModel (m);
        for (int i = 0; i < m; ++i)
        {
            down.push (outBuf[(size_t) i]);
            while (down.canPop())
                outFifo.push (down.pop());
        }
    }
};

NamModel::NamModel() : impl (std::make_unique<Impl>()) {}
NamModel::~NamModel() = default;

std::unique_ptr<NamModel> NamModel::load (const std::wstring& path, double deviceRate, int maxBlock, std::string& error)
{
    try
    {
        nam::dspData data;
        nam::DspLoadOptions options;
        options.prewarm = false;   // o aquecimento acontece no prepare, ja na taxa certa
        auto dsp = nam::get_dsp (std::filesystem::path (path), data, options);
        if (dsp == nullptr) { error = "This file is not a NAM capture."; return nullptr; }
        if (dsp->NumInputChannels() != 1 || dsp->NumOutputChannels() != 1)
        {
            error = "Only mono captures are supported.";
            return nullptr;
        }

        std::unique_ptr<NamModel> model (new NamModel());
        auto& d = *model->impl;
        d.dsp = std::move (dsp);
        d.architecture = data.architecture;
        const double sr = d.dsp->GetExpectedSampleRate();
        d.modelRate = sr > 0.0 ? sr : 48000.0;   // arquivos antigos nao dizem: o padrao do NAM e 48 kHz
        if (d.dsp->HasLoudness())
            d.normGain = (float) std::pow (10.0, (-18.0 - d.dsp->GetLoudness()) / 20.0);

        if (data.metadata.is_object())
        {
            auto text = [&] (const char* key) -> std::string
            {
                const auto it = data.metadata.find (key);
                return it != data.metadata.end() && it->is_string() ? it->get<std::string>() : std::string();
            };
            const auto make = text ("gear_make"), gearModel = text ("gear_model");
            d.gear = make.empty() ? gearModel : (gearModel.empty() ? make : make + " " + gearModel);
        }

        d.prepare (deviceRate, maxBlock);
        return model;
    }
    catch (const std::exception& e)
    {
        error = e.what();
    }
    catch (...)
    {
        error = "Unknown error while reading the capture.";
    }
    return nullptr;
}

void NamModel::prepare (double deviceRate, int maxBlock) { impl->prepare (deviceRate, maxBlock); }
void NamModel::process (const float* in, float* out, int n) noexcept { impl->process (in, out, n); }

void NamModel::reset() noexcept
{
    if (impl->resampling)
    {
        impl->up.reset();
        impl->down.reset();
        impl->outFifo.head = impl->outFifo.count = 0;
        impl->primeFifo();
    }
}

double NamModel::getModelRate() const noexcept { return impl->modelRate; }
bool NamModel::isResampling() const noexcept { return impl->resampling; }
float NamModel::getNormalisationGain() const noexcept { return impl->normGain; }

std::string NamModel::getDescription() const
{
    std::string s = impl->architecture.empty() ? std::string ("NAM") : impl->architecture;
    if (! impl->gear.empty()) s = impl->gear + " (" + s + ")";
    return s;
}
} // namespace timbre
