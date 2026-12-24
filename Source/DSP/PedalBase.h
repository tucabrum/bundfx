#pragma once

#include <juce_dsp/juce_dsp.h>
#include "Filters.h"

namespace timbre
{
/** Curvas de clipping usadas pelos pedais (todas limitadas, sem descontinuidade na derivada). */
namespace clip
{
    /** Diodos de silicio em antiparalelo com leve assimetria -> harmonicos pares suaves. */
    inline float asymSoft (float x) noexcept { return x >= 0.0f ? std::tanh (x) : std::tanh (1.15f * x) / 1.15f; }

    /** Joelho mais duro (clipping de diodo para o terra, estilo distorcao). */
    inline float hardish (float x) noexcept
    {
        const float ax = std::abs (x);
        return x / std::pow (1.0f + std::pow (ax, 2.5f), 0.4f);
    }

    /** Joelho bem macio (diodos de germanio): comeca a comprimir cedo e chega devagar no teto. */
    inline float germanium (float x) noexcept { return x / std::sqrt (1.0f + x * x); }

    /** Transistor polarizado fora do centro: "quadrada" com ciclo desigual (fuzz, treble booster). */
    inline float biased (float x, float bias) noexcept { return std::tanh (x + bias) - std::tanh (bias); }
}

/** Base dos pedais de saturacao: oversampling 4x em volta do estagio nao linear (sem aliasing),
    ganho e volume suavizados, e compensacao automatica de volume medida por modelo. */
class PedalBase
{
public:
    virtual ~PedalBase() = default;

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        oversampling->initProcessing ((size_t) maxBlockSize);
        osRate = sampleRate * 4.0;
        gainSmoothed.reset (osRate, 0.03);
        levelSmoothed.reset (sampleRate, 0.03);
        dc.prepare (osRate);
        updateFilters();
        reset();
    }

    void reset()
    {
        if (oversampling) oversampling->reset();
        dc.reset();
        resetFilters();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) numSamples);
        auto os = oversampling->processSamplesUp (block);
        const int osSamples = (int) os.getNumSamples();
        for (int i = 0; i < osSamples; ++i)
        {
            const float g = gainSmoothed.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = os.getChannelPointer ((size_t) c);
                d[i] = dc.process (nonLinear (d[i], g, c), c);
            }
        }
        oversampling->processSamplesDown (block);

        for (int i = 0; i < numSamples; ++i)
        {
            const float lvl = levelSmoothed.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                d[i] = postFilter (d[i], c) * lvl;
            }
        }
    }

    /** Para medir as curvas de volume (BundFxRender --calibrate-drives): desliga a compensacao. */
    void setMakeupEnabled (bool shouldCompensate) noexcept { makeupEnabled = shouldCompensate; }

    int getLatencySamples() const { return oversampling ? (int) std::round (oversampling->getLatencyInSamples()) : 0; }

protected:
    /** Estagio nao linear, na taxa 4x. */
    virtual float nonLinear (float x, float g, int ch) noexcept = 0;
    /** Tom e EQ depois do clipping, na taxa normal. */
    virtual float postFilter (float x, int ch) noexcept = 0;
    virtual void updateFilters() = 0;
    virtual void resetFilters() = 0;

    /** driveDb: ganho antes do clipping. measured: RMS de saida - entrada (dB) medido com o DI de
        referencia nos pontos 0/2.5/5/7.5/10 do knob. Com Level em 0 dB o pedal fica perto do ganho
        unitario e sobe so ~5 dB do minimo ao maximo (como um pedal real bem regulado). */
    void setGainAndLevel (float driveDb, const float (&measured)[5], float gain0to10, float levelDb, bool compensate = true)
    {
        gainSmoothed.setTargetValue (dbToGain (driveDb));
        const float makeupDb = (compensate && makeupEnabled) ? 0.5f * gain0to10 - knobTable (measured, gain0to10) : 0.0f;
        levelSmoothed.setTargetValue (dbToGain (levelDb + makeupDb));
    }

    double sampleRate = 44100.0, osRate = 176400.0;
    bool makeupEnabled = true;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> gainSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> levelSmoothed { 1.0f };
    DCBlocker dc;
};
} // namespace timbre
