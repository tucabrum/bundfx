#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include "Filters.h"

namespace timbre
{
/** Compressor de guitarra (feed-forward, detector de pico linear, joelho suave).

    Sustain (0-10) controla junto limiar e razao, como nos pedais classicos:
      0  -> limiar -18 dBFS, razao 2:1  (so segura os picos)
      10 -> limiar -42 dBFS, razao 12:1 (esmaga: sustain longo, "squish" country/funk)
    Attack (ms): tempo para comecar a comprimir; ataques mais lentos deixam passar o "click" da palheta.
    Release e dependente do programa: 120 ms, e mais lento (ate 400 ms) quando a compressao e funda.
    Blend (%): mistura com o sinal sem compressao (compressao paralela).
    Level (dB): volume de saida. Ha um ganho de compensacao automatico para que ligar o
    compressor nao mude muito o volume medio; Level ajusta a partir dai. */
class CompModule
{
public:
    void prepare (double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = newSampleRate;
        blendSm.reset (sampleRate, 0.05);
        levelSm.reset (sampleRate, 0.05);
        blendSm.setCurrentAndTargetValue (blend);
        levelSm.setCurrentAndTargetValue (outGain());
        updateTimes();
        reset();
    }

    void reset()
    {
        env = 0.0f;
        grSmoothed = 0.0f;
        gainReductionDb.store (0.0f);
    }

    void setParameters (float sustain0to10, float attackMs, float blendPct, float levelDb)
    {
        sustain = juce::jlimit (0.0f, 1.0f, sustain0to10 / 10.0f);
        thresholdDb = -18.0f - 24.0f * sustain;
        ratio = 2.0f + 10.0f * sustain * sustain;
        attack = juce::jlimit (0.2f, 100.0f, attackMs);
        blend = juce::jlimit (0.0f, 1.0f, blendPct / 100.0f);
        level = levelDb;
        blendSm.setTargetValue (blend);
        levelSm.setTargetValue (outGain());
        updateTimes();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const bool stereo = buffer.getNumChannels() > 1;
        float* L = buffer.getWritePointer (0);
        float* R = stereo ? buffer.getWritePointer (1) : nullptr;
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i];
            const float inR = stereo ? R[i] : inL;
            const float peak = std::max (std::abs (inL), std::abs (inR));  // detector ligado em L/R
            // envelope linear: no dominio de dB ele cairia ~8 dB entre os ciclos de uma nota grave
            const float coeff = peak > env ? attackCoeff : releaseCoeff;
            env = peak + coeff * (env - peak);

            const float gr = computeReduction (gainToDb (env + 1.0e-9f));  // dB >= 0
            // release dependente do programa: quanto mais fundo, mais lento volta
            grSmoothed = gr > grSmoothed ? gr : gr + slowCoeff * (grSmoothed - gr);
            maxGr = std::max (maxGr, grSmoothed);

            const float g = dbToGain (-grSmoothed);
            const float b = blendSm.getNextValue();
            const float out = levelSm.getNextValue();
            L[i] = ((1.0f - b) * inL + b * inL * g) * out;
            if (stereo) R[i] = ((1.0f - b) * inR + b * inR * g) * out;
        }
        gainReductionDb.store (maxGr);
    }

    /** Reducao de ganho mais funda do ultimo bloco (dB, positivo), para o medidor da interface. */
    float getGainReductionDb() const noexcept { return gainReductionDb.load(); }

    /** Curva estatica (para testes): reducao em dB para um nivel de entrada constante. */
    float staticReduction (float inputDb) const noexcept { return computeReduction (inputDb); }

private:
    float computeReduction (float xDb) const noexcept
    {
        constexpr float knee = 8.0f;
        const float over = xDb - thresholdDb;
        const float slope = 1.0f - 1.0f / ratio;
        if (over <= -knee * 0.5f) return 0.0f;
        if (over >= knee * 0.5f)  return slope * over;
        const float t = over + knee * 0.5f;
        return slope * t * t / (2.0f * knee);
    }

    /** Compensacao automatica: devolve ~60% da reducao que um sinal tipico de guitarra
        (picos por volta de -14 dBFS) sofreria, mais o knob Level. */
    float outGain() const noexcept
    {
        const float makeup = 0.6f * computeReduction (-14.0f) * blend;
        return dbToGain (makeup + level);
    }

    void updateTimes()
    {
        if (sampleRate <= 0) return;
        attackCoeff  = std::exp (-1.0f / (0.001f * attack * (float) sampleRate));
        releaseCoeff = std::exp (-1.0f / (0.120f * (float) sampleRate));
        slowCoeff    = std::exp (-1.0f / ((0.06f + 0.34f * sustain) * (float) sampleRate));
    }

    double sampleRate = 0.0;
    float sustain = 0.5f, thresholdDb = -27.0f, ratio = 4.5f, attack = 10.0f, blend = 1.0f, level = 0.0f;
    float attackCoeff = 0, releaseCoeff = 0, slowCoeff = 0;
    float env = 0.0f, grSmoothed = 0.0f;
    juce::SmoothedValue<float> blendSm { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> levelSm { 1.0f };
    std::atomic<float> gainReductionDb { 0.0f };
};
} // namespace timbre
