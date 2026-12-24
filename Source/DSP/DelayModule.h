#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include "Filters.h"

namespace timbre
{
/** Delay estereo com tres modos:
    Digital (limpo), Analogico (repeticoes escurecem e saturam, com modulacao estilo BBD)
    e Ping-Pong (repeticoes alternam entre L e R). Interpolacao Hermite e tempo suavizado. */
class DelayModule
{
public:
    enum class Mode { digital = 0, analog, pingPong };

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
        updateFilters();
        reset();
    }

    void reset()
    {
        for (auto& b : lines) std::fill (b.begin(), b.end(), 0.0f);
        writePos = 0;
        lfoPhase = 0.0f;
        fbLp.reset(); fbLp2.reset(); fbHp.reset();
    }

    void setParameters (int newMode, float timeMs, float feedbackPct, float mixPct, float tone0to10, float mod0to10)
    {
        const auto m = (Mode) juce::jlimit (0, 2, newMode);
        if (m != mode) { mode = m; updateFilters(); }
        timeMsTarget = timeMs;
        timeSmoothed.setTargetValue (targetTimeSamples());
        fbSmoothed.setTargetValue (feedbackPct / 100.0f);
        mixSmoothed.setTargetValue (mixPct / 100.0f);
        tone = tone0to10 / 10.0f;
        modDepth = mod0to10 / 10.0f;
        updateFilters();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const bool stereo = buffer.getNumChannels() > 1;
        float* L = buffer.getWritePointer (0);
        float* R = stereo ? buffer.getWritePointer (1) : nullptr;

        const float lfoInc = 2.0f * kPi * (mode == Mode::analog ? 0.55f : 0.35f) / (float) sampleRate;
        const float depthSamples = modDepth * (mode == Mode::analog ? 0.0025f : 0.0012f) * (float) sampleRate;

        for (int i = 0; i < numSamples; ++i)
        {
            const float baseDelay = timeSmoothed.getNextValue();
            const float fb = fbSmoothed.getNextValue();
            const float mix = mixSmoothed.getNextValue();

            lfoPhase += lfoInc;
            if (lfoPhase > 2.0f * kPi) lfoPhase -= 2.0f * kPi;
            const float modL = depthSamples * std::sin (lfoPhase);
            const float modR = depthSamples * std::sin (lfoPhase + 1.7f);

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

            L[i] = inL + wetL * mix;
            if (stereo) R[i] = inR + wetR * mix;
        }
    }

private:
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
        return x;
    }

    void updateFilters()
    {
        if (sampleRate <= 0) return;
        using T = Biquad::Type;
        if (mode == Mode::analog)
        {
            fbLp.set (T::lowPass, sampleRate, expMap (tone, 1200.0f, 6000.0f), 0.6f);
            fbLp2.set (T::lowPass, sampleRate, expMap (tone, 2000.0f, 9000.0f), 0.7f);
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
    juce::SmoothedValue<float> timeSmoothed { 1000.0f }, mixSmoothed { 0.25f }, fbSmoothed { 0.35f };
    Biquad fbLp, fbLp2, fbHp;
};
} // namespace timbre
