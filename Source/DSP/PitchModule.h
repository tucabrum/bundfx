#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>
#include <memory>
#include "Filters.h"

namespace timbre
{
//==============================================================================
/** Pitch shift no dominio do tempo: uma linha de atraso lida por duas "cabecas" que andam
    mais rapido (sobe) ou mais devagar (desce) que a escrita, com crossfade sen^2 entre elas.
    Quando uma cabeca recomeca (ganho zero), o ponto de reinicio e escolhido por correlacao com a
    cabeca que esta tocando: a forma de onda emenda em fase e a "trepidacao" tipica some em notas
    sustentadas. Polifonico (nao detecta nota), latencia de ~metade da janela, custo baixo. */
class GrainShifter
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        buf.assign ((size_t) juce::nextPowerOfTwo ((int) (sr * 0.12)), 0.0f);
        mask = (int) buf.size() - 1;
        searchMax = (int) (sr * 0.0125);   // um periodo da corda mais grave (E2 = 82 Hz)
        corrLen = (int) (sr * 0.004);
        reset();
    }

    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; phase = 0.0; off1 = off2 = 0.0; }

    /** ratio = razao de frequencia (0,5 = oitava abaixo); windowMs = tamanho do grao. */
    inline float process (float x, float ratio, float windowMs) noexcept
    {
        buf[(size_t) pos] = x;
        const double W = windowMs * 0.001 * sampleRate;
        const double old1 = phase, old2 = frac (phase + 0.5);
        phase = frac (phase + (1.0 - (double) ratio) / W);
        const double p2 = frac (phase + 0.5);

        // cabeca que acabou de dar a volta esta com ganho zero: escolhe onde ela recomeca
        if (std::abs (phase - old1) > 0.5) off1 = bestOffset (2.0 + phase * W, 2.0 + p2 * W + off2);
        if (std::abs (p2 - old2) > 0.5)    off2 = bestOffset (2.0 + p2 * W, 2.0 + phase * W + off1);

        const float s = std::sin (kPi * (float) phase);
        const float g1 = s * s;
        const float y = g1 * read (2.0 + phase * W + off1) + (1.0f - g1) * read (2.0 + p2 * W + off2);
        pos = (pos + 1) & mask;
        return y;
    }

private:
    static inline double frac (double v) noexcept { return v - std::floor (v); }

    /** Desvio (0..1 periodo) que faz o trecho lido pela cabeca nova parecer o da cabeca que toca. */
    double bestOffset (double baseDelay, double otherDelay) const noexcept
    {
        const int ref = pos - (int) std::lround (otherDelay);
        double e2 = 0.0;
        for (int j = 0; j < corrLen; ++j) { const float b = buf[(size_t) ((ref - j) & mask)]; e2 += (double) b * b; }
        if (e2 < 1.0e-9) return 0.0;

        int best = 0; double bestScore = -2.0;
        const int start = pos - (int) std::lround (baseDelay);
        for (int off = 0; off <= searchMax; ++off)
        {
            double c = 0.0, e1 = 0.0;
            const int cand = start - off;
            for (int j = 0; j < corrLen; ++j)
            {
                const float a = buf[(size_t) ((cand - j) & mask)], b = buf[(size_t) ((ref - j) & mask)];
                c += (double) a * b; e1 += (double) a * a;
            }
            // leve preferencia por desvios pequenos (menos atraso) em empates
            const double score = c / std::sqrt (e1 * e2 + 1.0e-12) - 0.05 * (double) off / (double) searchMax;
            if (score > bestScore) { bestScore = score; best = off; }
        }
        return (double) best;
    }

    inline float read (double delay) const noexcept
    {
        const double rp = (double) pos - delay;
        const int i0 = (int) std::floor (rp);
        const float f = (float) (rp - i0);
        const float y0 = buf[(size_t) ((i0 - 1) & mask)], y1 = buf[(size_t) (i0 & mask)];
        const float y2 = buf[(size_t) ((i0 + 1) & mask)], y3 = buf[(size_t) ((i0 + 2) & mask)];
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    double sampleRate = 48000.0, phase = 0.0, off1 = 0.0, off2 = 0.0;
    std::vector<float> buf;
    int mask = 0, pos = 0, searchMax = 500, corrLen = 160;
};

//==============================================================================
/** Pitch shift espectral (phase vocoder com travamento de fase por picos, Laroche-Dolson).
    Cada pico do espectro e movido para a nova frequencia junto com sua "regiao" de bins,
    preservando a relacao de fase entre eles: soa bem melhor em acordes que o metodo no tempo.
    Nos ataques (aumento brusco de energia) a fase e reiniciada para manter o ataque definido.
    Latencia = tamanho da FFT (2048 amostras a 44,1/48 kHz, ~43 ms). Ate 2 alturas por vez. */
class SpectralShifter
{
public:
    static constexpr int kMaxRatios = 2;

    void prepare (double sr)
    {
        order = sr > 60000.0 ? 12 : 11;
        N = 1 << order;
        H = N / 8;
        fft = std::make_unique<juce::dsp::FFT> (order);
        window.resize ((size_t) N);
        for (int j = 0; j < N; ++j)
            window[(size_t) j] = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) j / (float) N);  // Hann periodica

        const int bins = N / 2 + 1;
        inRing.assign ((size_t) N, 0.0f);
        outAcc.assign ((size_t) N, 0.0f);
        fftData.assign ((size_t) (2 * N), 0.0f);
        mag.assign ((size_t) bins, 0.0f); ph.assign ((size_t) bins, 0.0f);
        prevPh.assign ((size_t) bins, 0.0f); prevMag.assign ((size_t) bins, 0.0f);
        for (auto& v : prevOut) v.assign ((size_t) bins, 0.0f);
        outRe.assign ((size_t) bins, 0.0f); outIm.assign ((size_t) bins, 0.0f);
        peaks.reserve ((size_t) bins);

        // normalizacao do overlap-add (janela de analise x janela de sintese, hop N/8)
        // e da escala da IFFT do JUCE, medidas aqui para nao depender de convencao.
        double wsum = 0.0;
        for (int j = 0; j < N; ++j) wsum += (double) window[(size_t) j] * window[(size_t) j];
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        fftData[1] = 1.0f;
        fft->performRealOnlyForwardTransform (fftData.data());
        fft->performRealOnlyInverseTransform (fftData.data());
        const double ifftScale = fftData[1] != 0.0f ? 1.0 / (double) fftData[1] : 1.0;
        olaScale = (float) ((double) H / wsum * ifftScale);
        reset();
    }

    void reset()
    {
        std::fill (inRing.begin(), inRing.end(), 0.0f);
        std::fill (outAcc.begin(), outAcc.end(), 0.0f);
        std::fill (prevPh.begin(), prevPh.end(), 0.0f);
        std::fill (prevMag.begin(), prevMag.end(), 0.0f);
        for (auto& v : prevOut) std::fill (v.begin(), v.end(), 0.0f);
        ringPos = 0; hopCount = 0;
    }

    int getLatencySamples() const noexcept { return N; }

    /** Uma amostra por vez. ratios/gains: ate kMaxRatios alturas somadas na saida. */
    inline float process (float x, const float* ratios, const float* gains, int numRatios) noexcept
    {
        inRing[(size_t) ringPos] = x;
        const float y = outAcc[(size_t) ringPos];
        outAcc[(size_t) ringPos] = 0.0f;
        ringPos = (ringPos + 1) & (N - 1);
        if (++hopCount >= H)
        {
            hopCount = 0;
            frame (ratios, gains, numRatios);
        }
        return y;
    }

private:
    static inline float princarg (float a) noexcept
    {
        return a - 2.0f * kPi * std::floor ((a + kPi) / (2.0f * kPi));
    }

    void frame (const float* ratios, const float* gains, int numRatios)
    {
        const int bins = N / 2 + 1;
        // quadro de analise: as ultimas N amostras, em ordem, com janela
        for (int j = 0; j < N; ++j)
            fftData[(size_t) j] = inRing[(size_t) ((ringPos + j) & (N - 1))] * window[(size_t) j];
        std::fill (fftData.begin() + N, fftData.end(), 0.0f);
        fft->performRealOnlyForwardTransform (fftData.data());

        float maxMag = 0.0f, flux = 0.0f, prevSum = 0.0f;
        for (int k = 0; k < bins; ++k)
        {
            const float re = fftData[(size_t) (2 * k)], im = fftData[(size_t) (2 * k + 1)];
            mag[(size_t) k] = std::sqrt (re * re + im * im);
            ph[(size_t) k] = std::atan2 (im, re);
            maxMag = std::max (maxMag, mag[(size_t) k]);
            flux += std::max (0.0f, mag[(size_t) k] - prevMag[(size_t) k]);
            prevSum += prevMag[(size_t) k];
        }
        // ataque: energia nova grande em relacao ao quadro anterior -> reinicia as fases
        const bool transient = flux > 0.6f * prevSum + 1e-6f && maxMag > 1e-4f;

        // picos: maximos locais (vizinho imediato) acima de -70 dB do maior. Notas de acorde graves
        // ficam a ~2 bins uma da outra; exigir vizinhanca maior engolia notas inteiras.
        peaks.clear();
        const float thr = maxMag * 3.0e-4f;
        for (int k = 1; k < bins - 1; ++k)
        {
            const float m = mag[(size_t) k];
            if (m > thr && m > mag[(size_t) k - 1] && m >= mag[(size_t) k + 1])
                peaks.push_back (k);
        }

        const float binW = 2.0f * kPi / (float) N;
        for (int r = 0; r < numRatios; ++r)
        {
            std::fill (outRe.begin(), outRe.end(), 0.0f);
            std::fill (outIm.begin(), outIm.end(), 0.0f);
            auto& po = prevOut[(size_t) r];
            const float ratio = ratios[r];

            for (size_t pi = 0; pi < peaks.size(); ++pi)
            {
                const int p = peaks[pi];
                const int lo = pi == 0 ? 0 : (peaks[pi - 1] + p) / 2 + 1;
                const int hi = pi + 1 == peaks.size() ? bins - 1 : (p + peaks[pi + 1]) / 2;
                const int p2 = (int) std::lround ((float) p * ratio);
                const int shift = p2 - p;
                if (p2 < 1 || p2 >= bins - 1) continue;

                // frequencia verdadeira do pico pela diferenca de fase entre quadros
                const float expected = binW * (float) p * (float) H;
                const float omega = binW * (float) p + princarg (ph[(size_t) p] - prevPh[(size_t) p] - expected) / (float) H;
                const float phiPeak = transient ? ph[(size_t) p]
                                                : princarg (po[(size_t) p2] + (float) H * omega * ratio);

                for (int k = lo; k <= hi; ++k)
                {
                    const int k2 = k + shift;
                    if (k2 < 0 || k2 >= bins) continue;
                    const float theta = phiPeak + (ph[(size_t) k] - ph[(size_t) p]);
                    outRe[(size_t) k2] += mag[(size_t) k] * std::cos (theta);
                    outIm[(size_t) k2] += mag[(size_t) k] * std::sin (theta);
                }
            }
            for (int k = 0; k < bins; ++k)
                if (outRe[(size_t) k] != 0.0f || outIm[(size_t) k] != 0.0f)
                    po[(size_t) k] = std::atan2 (outIm[(size_t) k], outRe[(size_t) k]);

            for (int k = 0; k < bins; ++k)
            {
                fftData[(size_t) (2 * k)] = outRe[(size_t) k];
                fftData[(size_t) (2 * k + 1)] = outIm[(size_t) k];
            }
            fft->performRealOnlyInverseTransform (fftData.data());
            const float g = gains[r] * olaScale;
            for (int j = 0; j < N; ++j)
                outAcc[(size_t) ((ringPos + j) & (N - 1))] += fftData[(size_t) j] * window[(size_t) j] * g;
        }

        std::swap (prevPh, ph);
        std::swap (prevMag, mag);
    }

    int order = 11, N = 2048, H = 256;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, inRing, outAcc, fftData, mag, ph, prevPh, prevMag, outRe, outIm;
    std::array<std::vector<float>, kMaxRatios> prevOut;
    std::vector<int> peaks;
    int ringPos = 0, hopCount = 0;
    float olaScale = 1.0f;
};

//==============================================================================
/** Bloco Pitch.
      Octave    - oitava abaixo e/ou acima somadas ao som original (estilo oitavador polifonico).
      Transpose - muda a afinacao em semitons (ex.: -1 = afinacao meio tom abaixo sem mexer na guitarra).
      Detune    - dobra o som com uma copia levemente desafinada para cada lado (estereo largo).
    Engine: Low latency (no tempo, graos alinhados por correlacao, ~8-17 ms so no sinal processado) ou
    Quality (espectral, ~46 ms; nesse modo o som original tambem e atrasado para ficar alinhado).
    Nos testes com acordes graves o Low latency saiu mais limpo; o Quality fica como textura alternativa. */
class PitchModule
{
public:
    enum class Mode { octave = 0, transpose, detune };
    enum class Engine { lowLatency = 0, quality };

    void prepare (double sr, int /*maxBlock*/)
    {
        sampleRate = sr;
        for (auto& ch : grains) for (auto& g : ch) g.prepare (sr);
        for (auto& s : spectral) s.prepare (sr);
        dryDelay.assign ((size_t) juce::nextPowerOfTwo (spectral[0].getLatencySamples() + 1), 0.0f);
        dryDelayR.assign (dryDelay.size(), 0.0f);
        dryMask = (int) dryDelay.size() - 1;
        for (auto* sm : { &subSm, &upSm, &drySm, &mixSm }) sm->reset (sr, 0.03);
        reset();
    }

    void reset()
    {
        for (auto& ch : grains) for (auto& g : ch) g.reset();
        for (auto& s : spectral) s.reset();
        std::fill (dryDelay.begin(), dryDelay.end(), 0.0f);
        std::fill (dryDelayR.begin(), dryDelayR.end(), 0.0f);
        dryPos = 0;
    }

    void setParameters (int newMode, int newEngine, float semis, float cents, float subPct, float upPct, float dryPct, float mixPct)
    {
        const auto m = (Mode) juce::jlimit (0, 2, newMode);
        const auto e = (Engine) juce::jlimit (0, 1, newEngine);
        if (m != mode || e != engine) reset();  // estado antigo nao serve para o novo modo
        mode = m; engine = e;
        semitones = semis;
        detuneCents = cents;
        subSm.setTargetValue (subPct / 100.0f);
        upSm.setTargetValue (upPct / 100.0f);
        drySm.setTargetValue (dryPct / 100.0f);
        mixSm.setTargetValue (mixPct / 100.0f);
    }

    /** Atraso que o bloco acrescenta ao som (ms), para mostrar na interface. */
    float getLatencyMs() const noexcept
    {
        if (mode == Mode::detune) return 0.0f;
        if (engine == Engine::quality) return 1000.0f * (float) spectral[0].getLatencySamples() / (float) sampleRate;
        return 0.5f * windowMs (mode == Mode::octave ? 0.5f : std::exp2 (semitones / 12.0f));
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        float* L = buffer.getWritePointer (0);
        float* R = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
        // sinal mono (o comum no inicio da cadeia): processa um canal so e copia
        const bool mono = R == nullptr || std::memcmp (L, R, sizeof (float) * (size_t) n) == 0;
        const int chans = (mono || mode == Mode::detune) ? 1 : 2;

        const float transposeRatio = std::exp2 (semitones / 12.0f);
        const float dRatio = std::exp2 (detuneCents / 1200.0f);

        for (int i = 0; i < n; ++i)
        {
            const float sub = subSm.getNextValue(), up = upSm.getNextValue();
            const float dry = drySm.getNextValue(), mix = mixSm.getNextValue();

            if (mode == Mode::detune)
            {
                // L recebe +cents, R recebe -cents; o original fica no centro
                const float x = mono ? L[i] : 0.5f * (L[i] + R[i]);
                const float wL = grains[0][0].process (x, dRatio, 22.0f);
                const float wR = grains[1][0].process (x, 1.0f / dRatio, 27.0f);
                const float g = 1.0f / std::sqrt (std::sqrt ((1.0f - mix) * (1.0f - mix) + mix * mix));
                const float dL = mono ? x : L[i], dR = mono ? x : R[i];
                L[i] = ((1.0f - mix) * dL + mix * wL) * g;
                if (R != nullptr) R[i] = ((1.0f - mix) * dR + mix * wR) * g;
                continue;
            }

            float outs[2] {};
            for (int c = 0; c < chans; ++c)
            {
                const float x = c == 0 ? L[i] : R[i];
                float wet = 0.0f, d = x;
                if (engine == Engine::quality)
                {
                    // alinha o original com a saida espectral (que chega N amostras depois)
                    if (c == 0) { dryDelay[(size_t) dryPos] = x; }
                    d = c == 0 ? dryDelay[(size_t) ((dryPos - spectral[0].getLatencySamples()) & dryMask)] : delayedR (x);
                    if (mode == Mode::octave)
                    {
                        const float ratios[2] = { 0.5f, 2.0f }, gains[2] = { sub, up };
                        wet = spectral[(size_t) c].process (x, ratios, gains, 2);
                    }
                    else
                    {
                        const float ratios[1] = { transposeRatio }, gains[1] = { 1.0f };
                        wet = spectral[(size_t) c].process (x, ratios, gains, 1);
                    }
                }
                else if (mode == Mode::octave)
                {
                    wet = sub * grains[(size_t) c][0].process (x, 0.5f, windowMs (0.5f))
                        + up  * grains[(size_t) c][1].process (x, 2.0f, windowMs (2.0f));
                }
                else
                {
                    wet = grains[(size_t) c][0].process (x, transposeRatio, windowMs (transposeRatio));
                }

                outs[c] = mode == Mode::octave ? d * dry + wet : (1.0f - mix) * d + mix * wet;
            }
            if (engine == Engine::quality) dryPos = (dryPos + 1) & dryMask;

            L[i] = outs[0];
            if (R != nullptr) R[i] = chans == 2 ? outs[1] : outs[0];
        }
    }

private:
    /** Janela do grao: saltos pequenos aceitam janela curta (menos latencia); oitavas pedem mais. */
    static float windowMs (float ratio) noexcept
    {
        const float semis = std::abs (12.0f * std::log2 (std::max (ratio, 0.01f)));
        return semis <= 2.5f ? 20.0f : (semis <= 7.5f ? 26.0f : 34.0f);
    }

    // canal direito no modo Quality com entrada estereo: segundo atraso simples
    float delayedR (float x)
    {
        dryDelayR[(size_t) dryPos] = x;
        return dryDelayR[(size_t) ((dryPos - spectral[0].getLatencySamples()) & dryMask)];
    }

    double sampleRate = 48000.0;
    Mode mode = Mode::octave;
    Engine engine = Engine::lowLatency;
    float semitones = -1.0f, detuneCents = 8.0f;
    juce::SmoothedValue<float> subSm, upSm, drySm, mixSm;

    std::array<std::array<GrainShifter, 2>, 2> grains;   // [canal][voz]
    std::array<SpectralShifter, 2> spectral;              // [canal]
    std::vector<float> dryDelay, dryDelayR;
    int dryMask = 0, dryPos = 0;
};
} // namespace timbre
