#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <complex>
#include <vector>

namespace timbre
{
/** Tone match: compara o espectro medio de longo prazo (LTAS) de uma referencia (guitarra isolada)
    com o do preset tocando o DI do usuario, e guarda a diferenca como uma curva de 1/6 de oitava.

    A curva vale de 40 Hz a 16 kHz. Fora da faixa da guitarra (abaixo de ~70 Hz e acima de ~10 kHz)
    a correcao vai sumindo, para nao realcar ruido nem o corte do MP3. Ela e normalizada para nao
    mudar o volume: so muda o timbre. */
namespace tonematch
{
    constexpr int kPoints = 53;            // 40 Hz * 2^(i/6), i = 0..52 -> 40 Hz .. 16 kHz
    constexpr double kFirstHz = 40.0;
    constexpr float kMaxDb = 15.0f;
    using Curve = std::array<float, kPoints>;

    inline double freqAt (int i) { return kFirstHz * std::pow (2.0, i / 6.0); }

    inline juce::String toString (const Curve& c)
    {
        juce::StringArray a;
        for (float v : c) a.add (juce::String (v, 2));
        return a.joinIntoString (",");
    }

    inline bool fromString (const juce::String& s, Curve& c)
    {
        auto a = juce::StringArray::fromTokens (s, ",", {});
        if (a.size() != kPoints) return false;
        for (int i = 0; i < kPoints; ++i) c[(size_t) i] = juce::jlimit (-kMaxDb, kMaxDb, a[i].getFloatValue());
        return true;
    }

    /** Valor da curva (dB) em qualquer frequencia: interpolado em log2; some suavemente fora de 40 Hz-16 kHz. */
    inline float curveAt (const Curve& c, double hz)
    {
        if (hz <= 0.0) return 0.0f;
        const double pos = std::log2 (hz / kFirstHz) * 6.0;
        if (pos <= 0.0) return c[0] * (float) juce::jlimit (0.0, 1.0, 1.0 + pos / 6.0);              // ate 20 Hz
        if (pos >= kPoints - 1) return c[kPoints - 1] * (float) juce::jlimit (0.0, 1.0, 1.0 - (pos - (kPoints - 1)) / 2.0);
        const int i = (int) pos;
        const float t = (float) (pos - i);
        return c[(size_t) i] + (c[(size_t) i + 1] - c[(size_t) i]) * t;
    }

    //==============================================================================
    /** Espectro de potencia medio (Welch, janela de Hann) so dos trechos tocados: quadros mais de 30 dB
        abaixo do mais forte (silencio, respiro entre frases) ficam de fora. */
    struct Ltas
    {
        std::vector<double> power;   // por bin de FFT (0..N/2)
        double sampleRate = 0;
        int fftSize = 0;
        int frames = 0;
    };

    inline Ltas measure (const juce::AudioBuffer<float>& audio, double sampleRate, int order = 13)
    {
        Ltas out;
        out.fftSize = 1 << order;
        out.sampleRate = sampleRate;
        const int n = out.fftSize, hop = n / 2, len = audio.getNumSamples();
        out.power.assign ((size_t) n / 2 + 1, 0.0);
        if (len < n || audio.getNumChannels() == 0) return out;

        std::vector<float> mono ((size_t) len, 0.0f);
        for (int c = 0; c < audio.getNumChannels(); ++c)
            juce::FloatVectorOperations::add (mono.data(), audio.getReadPointer (c), len);

        std::vector<double> frameRms;
        for (int s = 0; s + n <= len; s += hop)
        {
            double sum = 0;
            for (int i = 0; i < n; ++i) sum += (double) mono[(size_t) (s + i)] * mono[(size_t) (s + i)];
            frameRms.push_back (std::sqrt (sum / n));
        }
        const double loudest = frameRms.empty() ? 0.0 : *std::max_element (frameRms.begin(), frameRms.end());
        if (loudest <= 1e-7) return out;
        const double gate = loudest * std::pow (10.0, -30.0 / 20.0);

        juce::dsp::FFT fft (order);
        std::vector<float> buf ((size_t) n * 2);
        std::vector<float> window ((size_t) n);
        for (int i = 0; i < n; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * i / n);

        for (size_t f = 0; f < frameRms.size(); ++f)
        {
            if (frameRms[f] < gate) continue;
            const int s = (int) f * hop;
            std::fill (buf.begin(), buf.end(), 0.0f);
            for (int i = 0; i < n; ++i) buf[(size_t) i] = mono[(size_t) (s + i)] * window[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            for (int k = 0; k <= n / 2; ++k) out.power[(size_t) k] += (double) buf[(size_t) k] * buf[(size_t) k];
            ++out.frames;
        }
        if (out.frames > 0)
            for (auto& p : out.power) p /= out.frames;
        return out;
    }

    /** Potencia media numa faixa de 1/3 de oitava em volta de cada ponto da curva (dB). */
    inline std::array<double, kPoints> bands (const Ltas& l)
    {
        std::array<double, kPoints> db {};
        const double binHz = l.sampleRate / l.fftSize;
        for (int i = 0; i < kPoints; ++i)
        {
            const double f = freqAt (i), lo = f / std::pow (2.0, 1.0 / 6.0), hi = f * std::pow (2.0, 1.0 / 6.0);
            const int k0 = juce::jmax (1, (int) std::ceil (lo / binHz)), k1 = juce::jmin ((int) l.power.size() - 1, (int) std::floor (hi / binHz));
            double sum = 0;
            int count = 0;
            for (int k = k0; k <= k1; ++k) { sum += l.power[(size_t) k]; ++count; }
            if (count == 0)   // faixa mais estreita que um bin (graves): usa o bin mais proximo
            {
                const int k = juce::jlimit (1, (int) l.power.size() - 1, (int) std::round (f / binHz));
                sum = l.power[(size_t) k]; count = 1;
            }
            db[(size_t) i] = 10.0 * std::log10 (sum / count + 1e-20);
        }
        return db;
    }

    /** Quanto a correcao vale em cada ponto: inteira de 80 Hz a 8 kHz, sumindo ate 45 Hz e ate 14 kHz. */
    inline double weightAt (double hz)
    {
        if (hz < 80.0)   return juce::jlimit (0.0, 1.0, std::log2 (hz / 45.0) / std::log2 (80.0 / 45.0));
        if (hz > 8000.0) return juce::jlimit (0.0, 1.0, 1.0 - std::log2 (hz / 8000.0) / std::log2 (14000.0 / 8000.0));
        return 1.0;
    }

    /** Curva que leva o som do preset (mine) para o da referencia (ref), sem mudar o volume. */
    inline Curve compute (const Ltas& ref, const Ltas& mine)
    {
        const auto r = bands (ref), m = bands (mine);
        std::array<double, kPoints> diff {};
        for (int i = 0; i < kPoints; ++i) diff[(size_t) i] = r[(size_t) i] - m[(size_t) i];

        // os espectros chegam com volumes diferentes: tira a diferenca media (pesada pela energia do preset)
        auto energyShift = [&] (const std::array<double, kPoints>& d)
        {
            double before = 0, after = 0;
            for (int i = 0; i < kPoints; ++i)
            {
                // potencia media por bin x largura da faixa (proporcional a frequencia) = energia da faixa
                const double p = std::pow (10.0, m[(size_t) i] / 10.0) * freqAt (i) * weightAt (freqAt (i));
                before += p;
                after += p * std::pow (10.0, d[(size_t) i] / 10.0);
            }
            return before > 0 && after > 0 ? 10.0 * std::log10 (after / before) : 0.0;
        };
        // ajuste em duas passadas: centra, limita, centra de novo (o limite muda a energia)
        double shift = energyShift (diff);
        for (auto& d : diff) d = juce::jlimit (-24.0, 24.0, d - shift);

        // suaviza (1/2 oitava): uma curva de EQ nao deve seguir cada pico de nota
        std::array<double, kPoints> smooth {};
        for (int i = 0; i < kPoints; ++i)
        {
            double sum = 0, wsum = 0;
            for (int j = -2; j <= 2; ++j)
            {
                const int k = juce::jlimit (0, kPoints - 1, i + j);
                const double w = 3.0 - std::abs (j);
                sum += diff[(size_t) k] * w; wsum += w;
            }
            smooth[(size_t) i] = sum / wsum * weightAt (freqAt (i));
        }
        shift = energyShift (smooth);

        Curve c {};
        for (int i = 0; i < kPoints; ++i)
            c[(size_t) i] = (float) juce::jlimit ((double) -kMaxDb, (double) kMaxDb, smooth[(size_t) i] - shift * weightAt (freqAt (i)));
        return c;
    }

    /** Distancia entre dois espectros na faixa da guitarra (desvio RMS em dB, sem contar a diferenca de volume). */
    inline double distanceDb (const Ltas& a, const Ltas& b)
    {
        const auto x = bands (a), y = bands (b);
        double mean = 0, wsum = 0;
        for (int i = 0; i < kPoints; ++i) { const double w = weightAt (freqAt (i)); mean += (x[(size_t) i] - y[(size_t) i]) * w; wsum += w; }
        mean /= wsum;
        double acc = 0;
        for (int i = 0; i < kPoints; ++i)
        {
            const double w = weightAt (freqAt (i)), d = x[(size_t) i] - y[(size_t) i] - mean;
            acc += w * d * d;
        }
        return std::sqrt (acc / wsum);
    }

    //==============================================================================
    /** FIR de fase minima com a resposta da curva (x amount): sem latencia, como um EQ analogico. */
    inline juce::AudioBuffer<float> designFilter (const Curve& c, float amount, double sampleRate, int taps = 2048)
    {
        constexpr int order = 13;
        const int n = 1 << order;
        juce::dsp::FFT fft (order);
        using C = juce::dsp::Complex<float>;
        std::vector<C> a ((size_t) n), b ((size_t) n);

        // log da magnitude, simetrico (sinal real)
        for (int k = 0; k <= n / 2; ++k)
        {
            const double hz = k * sampleRate / n;
            const float ln = curveAt (c, hz) * amount * (float) (std::log (10.0) / 20.0);
            a[(size_t) k] = { ln, 0.0f };
            if (k > 0 && k < n / 2) a[(size_t) (n - k)] = { ln, 0.0f };
        }
        fft.perform (a.data(), b.data(), true);   // cepstro real

        // o JUCE pode ou nao dividir por N na inversa: mede com um impulso
        std::vector<C> one ((size_t) n, C { 1.0f, 0.0f }), probe ((size_t) n);
        fft.perform (one.data(), probe.data(), true);
        const float inv = 1.0f / probe[0].real();

        // dobra o cepstro (fase minima): c0, 2*c[1..N/2-1], c[N/2], zeros
        std::vector<C> folded ((size_t) n, C {});
        folded[0] = { b[0].real() * inv, 0.0f };
        for (int i = 1; i < n / 2; ++i) folded[(size_t) i] = { 2.0f * b[(size_t) i].real() * inv, 0.0f };
        folded[(size_t) n / 2] = { b[(size_t) n / 2].real() * inv, 0.0f };

        fft.perform (folded.data(), a.data(), false);
        for (auto& v : a) v = std::exp (v);
        fft.perform (a.data(), b.data(), true);

        juce::AudioBuffer<float> ir (1, taps);
        const int fade = taps / 4;
        for (int i = 0; i < taps; ++i)
        {
            float v = b[(size_t) i].real() * inv;
            if (i >= taps - fade) v *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (i - (taps - fade)) / (float) fade);
            ir.setSample (0, i, v);
        }
        return ir;
    }
} // namespace tonematch

//==============================================================================
/** O bloco Match: aplica a curva do tone match (FIR de fase minima) com Amount e Level. */
class MatchModule
{
public:
    void prepare (double sr, int maxBlock)
    {
        sampleRate = sr;
        convolution.prepare ({ sr, (juce::uint32) juce::jmax (1, maxBlock), 2 });
        level.reset (sr, 0.03);
        level.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (levelDb));
        loadedAmount = -1.0f;   // o FIR depende da taxa: refaz na proxima atualizacao
    }

    void reset() { convolution.reset(); }

    /** Thread de mensagens: refaz o filtro se a curva ou o Amount mudaram. */
    void update (const tonematch::Curve& c, bool has, float amountPct)
    {
        if (sampleRate <= 0) return;
        const float amount = juce::jlimit (0.0f, 1.5f, amountPct / 100.0f);
        if (has == hasCurve && c == curve && std::abs (amount - loadedAmount) < 0.005f) return;
        curve = c;
        hasCurve = has;
        loadedAmount = amount;
        auto ir = tonematch::designFilter (has ? c : tonematch::Curve {}, amount, sampleRate);
        convolution.loadImpulseResponse (std::move (ir), sampleRate, juce::dsp::Convolution::Stereo::no,
                                         juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }

    void setLevel (float db) { levelDb = db; level.setTargetValue (juce::Decibels::decibelsToGain (db)); }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numCh = juce::jmin (2, buffer.getNumChannels()), n = buffer.getNumSamples();
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));
        for (int i = 0; i < n; ++i)
        {
            const float g = level.getNextValue();
            for (int c = 0; c < numCh; ++c) buffer.getWritePointer (c)[i] *= g;
        }
    }

private:
    juce::dsp::Convolution convolution;
    juce::SmoothedValue<float> level;
    tonematch::Curve curve {};
    bool hasCurve = false;
    float loadedAmount = -1.0f, levelDb = 0.0f;
    double sampleRate = 0;
};
} // namespace timbre
