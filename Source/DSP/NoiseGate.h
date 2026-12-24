#pragma once

#include "Filters.h"

namespace timbre
{
/** Noise gate com histerese, hold e release suave. Detector mono, aplica em ambos os canais. */
class NoiseGate
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        envAttack  = std::exp (-1.0f / (0.0005f * (float) sampleRate));
        envRelease = std::exp (-1.0f / (0.030f * (float) sampleRate));
        gainAttack = std::exp (-1.0f / (0.0008f * (float) sampleRate));
        holdSamples = (int) (0.040 * sampleRate);
        reset();
    }

    void reset()
    {
        env = 0.0f;
        gain = 1.0f;
        holdCounter = 0;
        open = true;
    }

    void setParameters (float thresholdDb, float releaseMs)
    {
        openThresh  = dbToGain (thresholdDb);
        closeThresh = dbToGain (thresholdDb - 6.0f);
        gainRelease = std::exp (-1.0f / (0.001f * std::max (releaseMs, 1.0f) * (float) sampleRate));
    }

    void process (float* const* ch, int numChannels, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
        {
            float level = 0.0f;
            for (int c = 0; c < numChannels; ++c)
                level = std::max (level, std::abs (ch[c][i]));

            const float coeff = level > env ? envAttack : envRelease;
            env = level + coeff * (env - level);

            if (env > openThresh)
            {
                open = true;
                holdCounter = holdSamples;
            }
            else if (env < closeThresh)
            {
                if (holdCounter > 0) --holdCounter;
                else open = false;
            }

            const float target = open ? 1.0f : 0.0f;
            const float g = target > gain ? gainAttack : gainRelease;
            gain = target + g * (gain - target);

            for (int c = 0; c < numChannels; ++c)
                ch[c][i] *= gain;
        }
    }

    bool isOpen() const noexcept { return open; }

private:
    double sampleRate = 44100.0;
    float env = 0, gain = 1;
    float envAttack = 0, envRelease = 0, gainAttack = 0, gainRelease = 0;
    float openThresh = 0.001f, closeThresh = 0.0005f;
    int holdSamples = 0, holdCounter = 0;
    bool open = true;
};
} // namespace timbre
