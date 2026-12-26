#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include "Filters.h"

namespace timbre
{
/** Delay estereo com cinco modos:
    Digital (limpo), Analogico (repeticoes escurecem e saturam, com modulacao estilo BBD),
    Ping-Pong (repeticoes alternam entre L e R), Tape (eco de fita: wow e flutter irregulares,
    banda estreita e saturacao que cresce a cada volta) e Reverse (cada trecho de Time toca de tras
    para frente, com duas cabecas cruzando em sen^2). Interpolacao Hermite e tempo suavizado.
    Ducking: enquanto voce toca as repeticoes abaixam (ate -24 dB) e voltam nas pausas - o solo fica
    limpo e o eco aparece no fim das frases. So a saida e abaixada: as repeticoes continuam la dentro. */
class DelayModule
{
public:
    enum class Mode { digital = 0, analog, pingPong, tape, reverse };

    void prepare (double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = newSampleRate;
        bufferSize = juce::nextPowerOfTwo ((int) (sampleRate * 2.6)) ;
        mask = bufferSize - 1;
        for (auto& b : lines) b.assign ((size_t) bufferSize, 0.0f);
        timeSmoothed.reset (sampleRate, 0.25);
        timeSmoothed.setCurrentAndTargetValue (targetTimeSamples());
        mixSmoothed.reset (sampleRate, 0.05);
        fbSmoothed.reset (sampleRate, 0.05);
        fbHp.set (Biquad::Type::highPass, sampleRate, 90.0f, 0.7f);
        duckAtt = std::exp (-1.0f / (0.005f * (float) sampleRate));
        duckRel = std::exp (-1.0f / (0.12f * (float) sampleRate));
        updateFilters();
        reset();
    }

    void reset()
    {
        for (auto& b : lines) std::fill (b.begin(), b.end(), 0.0f);
        writePos = 0;
        lfoPhase = 0.0f;
        tapePh = { 0.0f, 1.3f, 2.1f, 0.7f };
        revPhase = 0.0;
        duckEnv = 0.0f;
        fbLp.reset(); fbLp2.reset(); fbHp.reset();
    }

    void setParameters (int newMode, float timeMs, float feedbackPct, float mixPct, float tone0to10, float mod0to10)
    {
        const auto m = (Mode) juce::jlimit (0, 4, newMode);
        if (m != mode) { mode = m; updateFilters(); }
        timeMsTarget = timeMs;
        timeSmoothed.setTargetValue (targetTimeSamples());
        fbSmoothed.setTargetValue (feedbackPct / 100.0f);
        mixSmoothed.setTargetValue (mixPct / 100.0f);
        tone = tone0to10 / 10.0f;
        modDepth = mod0to10 / 10.0f;
        updateFilters();
    }

    /** Ducking 0-10: 0 = desligado, 10 = repeticoes caem ~24 dB enquanto voce toca. */
    void setDucking (float duck0to10) noexcept { duckAmt = juce::jlimit (0.0f, 1.0f, duck0to10 / 10.0f); }

    /** Ganho atual das repeticoes (1 = sem ducking), para testes. */
    float getDuckGain() const noexcept { return duckGainFor (duckEnv); }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const bool stereo = buffer.getNumChannels() > 1;
        float* L = buffer.getWritePointer (0);
        float* R = stereo ? buffer.getWritePointer (1) : nullptr;

        const float lfoInc = 2.0f * kPi * (mode == Mode::analog ? 0.55f : 0.35f) / (float) sampleRate;
        const float depthSamples = modDepth * (mode == Mode::analog ? 0.0025f : 0.0012f) * (float) sampleRate;

        if (mode == Mode::reverse) { processReverse (L, R, numSamples); return; }

        // fita: wow (0,6 e 1,03 Hz) e flutter (6,5 e 9,7 Hz), a mesma fita nos dois lados
        const float tapeInc[4] = { 0.6f, 1.03f, 6.5f, 9.7f };
        const float wowDepth = modDepth * 0.0035f * (float) sampleRate;
        const float flutDepth = modDepth * 0.00012f * (float) sampleRate;

        for (int i = 0; i < numSamples; ++i)
        {
            const float baseDelay = timeSmoothed.getNextValue();
            const float fb = fbSmoothed.getNextValue();
            const float mix = mixSmoothed.getNextValue();

            lfoPhase += lfoInc;
            if (lfoPhase > 2.0f * kPi) lfoPhase -= 2.0f * kPi;
            float modL = depthSamples * std::sin (lfoPhase);
            float modR = depthSamples * std::sin (lfoPhase + 1.7f);
            if (mode == Mode::tape)
            {
                for (int k = 0; k < 4; ++k)
                {
                    tapePh[(size_t) k] += 2.0f * kPi * tapeInc[k] / (float) sampleRate;
                    if (tapePh[(size_t) k] > 2.0f * kPi) tapePh[(size_t) k] -= 2.0f * kPi;
                }
                const float w = 0.7f * std::sin (tapePh[0]) + 0.3f * std::sin (tapePh[1]);
                const float f = 0.6f * std::sin (tapePh[2]) + 0.4f * std::sin (tapePh[3]);
                // sempre positivo (a cabeca nao passa da escrita): desloca pelo pico
                modL = wowDepth * (1.0f + w) + flutDepth * (1.0f + f);
                modR = modL + 0.03f * wowDepth * std::sin (tapePh[1] + 0.9f);
            }

            const float inL = L[i];
            const float inR = stereo ? R[i] : inL;

            float wetL = read (0, baseDelay + modL);
            float wetR = read (1, baseDelay + modR);

            float fbL = shapeFeedback (wetL, 0) * fb;
            float fbR = shapeFeedback (wetR, 1) * fb;

            if (mode == Mode::pingPong)
            {
                const float monoIn = 0.5f * (inL + inR);
                write (0, monoIn + fbR);  // entrada vai pra esquerda, repeticoes cruzam
                write (1, fbL);
            }
            else
            {
                write (0, inL + fbL);
                write (1, inR + fbR);
            }
            writePos = (writePos + 1) & mask;

            const float dg = duck (inL, inR);
            L[i] = inL + wetL * mix * dg;
            if (stereo) R[i] = inR + wetR * mix * dg;
        }
    }

private:
    /** Envelope do que entra (pico, 5 ms sobe / 120 ms desce: ~0,4 s depois da nota o eco volta inteiro). */
    inline float duck (float inL, float inR) noexcept
    {
        if (duckAmt <= 0.0f) return 1.0f;
        const float a = std::max (std::abs (inL), std::abs (inR));
        duckEnv = a + (a > duckEnv ? duckAtt : duckRel) * (duckEnv - a);
        return duckGainFor (duckEnv);
    }

    /** De -45 dBFS (nada) a -20 dBFS (tudo) o ganho cai ate 1 - 0,94 x Ducking (~-24 dB no 10). */
    float duckGainFor (float env) const noexcept
    {
        if (duckAmt <= 0.0f) return 1.0f;
        const float db = 20.0f * std::log10 (env + 1.0e-6f);
        const float t = juce::jlimit (0.0f, 1.0f, (db + 45.0f) / 25.0f);
        return 1.0f - 0.94f * duckAmt * t * t * (3.0f - 2.0f * t);
    }

    float targetTimeSamples() const { return juce::jlimit (4.0f, (float) (bufferSize - 8), timeMsTarget * 0.001f * (float) sampleRate); }

    inline void write (int ch, float x) noexcept { lines[(size_t) ch][(size_t) writePos] = x; }

    inline float read (int ch, float delaySamples) const noexcept
    {
        const auto& b = lines[(size_t) ch];
        const float pos = (float) writePos - delaySamples;
        const int i1 = (int) std::floor (pos);
        const float f = pos - (float) i1;
        const float y0 = b[(size_t) ((i1 - 1) & mask)];
        const float y1 = b[(size_t) (i1 & mask)];
        const float y2 = b[(size_t) ((i1 + 1) & mask)];
        const float y3 = b[(size_t) ((i1 + 2) & mask)];
        // Hermite 4 pontos
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }

    inline float shapeFeedback (float x, int ch) noexcept
    {
        x = fbHp.process (x, ch);
        x = fbLp.process (x, ch);
        if (mode == Mode::analog)
        {
            x = fbLp2.process (x, ch);
            x = std::tanh (x * 1.2f) / 1.2f; // saturacao do BBD
        }
        else if (mode == Mode::tape)
        {
            x = fbLp2.process (x, ch);
            x = std::tanh (x * 1.8f) / 1.8f; // fita saturando a cada volta
        }
        return x;
    }

    /** Reverse: duas cabecas andam para tras a partir da escrita (o atraso cresce 2 amostras por amostra),
        cada uma toca o ultimo trecho de Time de tras para frente; sen^2 cruza uma na outra (soma = 1). */
    void processReverse (float* L, float* R, int numSamples)
    {
        const bool stereo = R != nullptr;
        const float maxT = 0.5f * (float) (bufferSize - 16);
        for (int i = 0; i < numSamples; ++i)
        {
            const float T = std::min (timeSmoothed.getNextValue(), maxT);
            const float fb = fbSmoothed.getNextValue();
            const float mix = mixSmoothed.getNextValue();

            revPhase += 1.0 / (double) T;
            if (revPhase >= 1.0) revPhase -= 1.0;
            const float p1 = (float) revPhase, p2 = (float) (revPhase >= 0.5 ? revPhase - 0.5 : revPhase + 0.5);
            const float s = std::sin (kPi * p1), g1 = s * s, g2 = 1.0f - g1;
            const float d1 = 3.0f + 2.0f * p1 * T, d2 = 3.0f + 2.0f * p2 * T;

            const float inL = L[i];
            const float inR = stereo ? R[i] : inL;
            const float wetL = g1 * read (0, d1) + g2 * read (0, d2);
            const float wetR = g1 * read (1, d1) + g2 * read (1, d2);
            write (0, inL + shapeFeedback (wetL, 0) * fb);
            write (1, inR + shapeFeedback (wetR, 1) * fb);
            writePos = (writePos + 1) & mask;

            const float dg = duck (inL, inR);
            L[i] = inL + wetL * mix * dg;
            if (stereo) R[i] = inR + wetR * mix * dg;
        }
    }

    void updateFilters()
    {
        if (sampleRate <= 0) return;
        using T = Biquad::Type;
        fbHp.set (T::highPass, sampleRate, mode == Mode::tape ? 160.0f : 90.0f, 0.7f);
        if (mode == Mode::analog)
        {
            fbLp.set (T::lowPass, sampleRate, expMap (tone, 1200.0f, 6000.0f), 0.6f);
            fbLp2.set (T::lowPass, sampleRate, expMap (tone, 2000.0f, 9000.0f), 0.7f);
        }
        else if (mode == Mode::tape)
        {
            // fita gasta: banda estreita, com um leve "bump" de cabeca nos graves-medios
            fbLp.set (T::lowPass, sampleRate, expMap (tone, 1800.0f, 7000.0f), 0.8f);
            fbLp2.set (T::peak, sampleRate, 300.0f, 0.8f, 1.0f);
        }
        else
        {
            fbLp.set (T::lowPass, sampleRate, expMap (tone, 2500.0f, 19000.0f), 0.7f);
        }
    }

    double sampleRate = 0.0;
    Mode mode = Mode::analog;
    int bufferSize = 1, mask = 0, writePos = 0;
    std::array<std::vector<float>, 2> lines;
    float timeMsTarget = 380.0f, tone = 0.6f, modDepth = 0.2f, lfoPhase = 0.0f;
    std::array<float, 4> tapePh { 0.0f, 1.3f, 2.1f, 0.7f };
    double revPhase = 0.0;
    float duckAmt = 0.0f, duckEnv = 0.0f, duckAtt = 0.99f, duckRel = 0.999f;
    juce::SmoothedValue<float> timeSmoothed { 1000.0f }, mixSmoothed { 0.25f }, fbSmoothed { 0.35f };
    Biquad fbLp, fbLp2, fbHp;
};
} // namespace timbre
