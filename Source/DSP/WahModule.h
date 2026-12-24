#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include "Filters.h"

namespace timbre
{
/** Wah: filtro passa-banda ressonante (state-variable, topologia TPT) varrendo ~350 Hz a ~2,2 kHz,
    a faixa de um wah de pedal classico.
      Envelope - a palhetada abre o filtro (filtro de envelope / "auto-wah" funk).
      LFO      - o filtro vai e volta sozinho no ritmo de Rate.
      Fixed    - filtro parado em Position ("wah meio aberto", timbre anasalado classico).
    Position = ponto de partida do pedal; Sensitivity = quanto a palhetada (ou o LFO) abre;
    Resonance = quanto o pico se destaca; Mix = mistura com o som original. */
class WahModule
{
public:
    enum class Mode { envelope = 0, lfo, fixed };

    void prepare (double sr, int /*maxBlock*/)
    {
        sampleRate = sr;
        attackCoeff = std::exp (-1.0f / (0.004f * (float) sr));
        releaseCoeff = std::exp (-1.0f / (0.14f * (float) sr));
        posCoeff = std::exp (-1.0f / (0.006f * (float) sr));   // suaviza a varredura (sem "zipper")
        mixSm.reset (sr, 0.03);
        reset();
    }

    void reset()
    {
        for (auto& s : ic1) s = 0.0f;
        for (auto& s : ic2) s = 0.0f;
        env = 0.0f; lfoPhase = 0.0; posSmoothed = position;
    }

    void setParameters (int newMode, float position0to10, float sens0to10, float rateHz, float resonance0to10, float mixPct)
    {
        mode = (Mode) juce::jlimit (0, 2, newMode);
        position = juce::jlimit (0.0f, 1.0f, position0to10 / 10.0f);
        sensitivity = juce::jlimit (0.0f, 1.0f, sens0to10 / 10.0f);
        rate = rateHz;
        q = 1.5f + 8.5f * juce::jlimit (0.0f, 1.0f, resonance0to10 / 10.0f);
        mixSm.setTargetValue (juce::jlimit (0.0f, 1.0f, mixPct / 100.0f));
    }

    /** Posicao atual do "pedal" (0..1), para a interface animar. */
    float getCurrentPosition() const noexcept { return shownPosition.load(); }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        const float k = 1.0f / q;
        // v1 tem ganho de pico = Q; k*v1 tem pico 1. O pico final cresce com a ressonancia (como num wah
        // real), mas menos que Q, para o volume nao disparar.
        const float bpGain = k * (1.6f + 0.25f * q);

        for (int i = 0; i < n; ++i)
        {
            float in = 0.0f;
            for (int c = 0; c < numCh; ++c) in = std::max (in, std::abs (buffer.getSample (c, i)));
            const float coeff = in > env ? attackCoeff : releaseCoeff;
            env = in + coeff * (env - in);

            float target = position;
            if (mode == Mode::envelope)
            {
                // -48 dBFS (nota fraca) .. -12 dBFS (ataque forte) -> 0..1
                const float lvl = juce::jlimit (0.0f, 1.0f, (gainToDb (env + 1e-9f) + 48.0f) / 36.0f);
                target = position + sensitivity * 1.3f * lvl;
            }
            else if (mode == Mode::lfo)
            {
                lfoPhase += (double) rate / sampleRate;
                if (lfoPhase >= 1.0) lfoPhase -= 1.0;
                target = position + sensitivity * 0.5f * (1.0f - std::cos (2.0f * kPi * (float) lfoPhase));
            }
            target = juce::jlimit (0.0f, 1.0f, target);
            posSmoothed = target + posCoeff * (posSmoothed - target);

            const float f = 350.0f * std::exp2 (posSmoothed * 2.65f);
            const float g = std::tan (kPi * std::min (f, (float) sampleRate * 0.45f) / (float) sampleRate);
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1, a3 = g * a2;
            const float mix = mixSm.getNextValue();

            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                const float v0 = d[i];
                const float v3 = v0 - ic2[(size_t) c];
                const float v1 = a1 * ic1[(size_t) c] + a2 * v3;
                const float v2 = ic2[(size_t) c] + a2 * ic1[(size_t) c] + a3 * v3;
                ic1[(size_t) c] = 2.0f * v1 - ic1[(size_t) c];
                ic2[(size_t) c] = 2.0f * v2 - ic2[(size_t) c];
                const float wet = v1 * bpGain + 0.15f * v2;
                d[i] = (1.0f - mix) * v0 + mix * wet;
            }
        }
        shownPosition.store (posSmoothed);
    }

private:
    double sampleRate = 48000.0, lfoPhase = 0.0;
    Mode mode = Mode::envelope;
    float position = 0.2f, sensitivity = 0.6f, rate = 1.5f, q = 6.0f;
    float env = 0.0f, attackCoeff = 0, releaseCoeff = 0, posCoeff = 0, posSmoothed = 0.2f;
    std::array<float, 2> ic1 {}, ic2 {};
    juce::SmoothedValue<float> mixSm { 1.0f };
    std::atomic<float> shownPosition { 0.2f };
};
} // namespace timbre
