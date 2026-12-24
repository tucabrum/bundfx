#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>

namespace timbre
{
/** Metronomo e bateria simples, sintetizados (sem samples): bumbo, caixa, chimbal e clique.
    Padroes de um compasso em semicolcheias; o Shuffle usa swing de tercina nas colcheias.
    Andamento 40-240 BPM. Thread de audio: process() soma a bateria em outL/outR. */
class DrumMachine
{
public:
    enum class Pattern { click = 0, rock, funk, shuffle, halfTime, count };
    static juce::StringArray patternNames() { return { "Click", "Rock", "Funk", "Shuffle", "Half-time" }; }

    void prepare (double sr)
    {
        sampleRate = sr;
        for (auto& v : voices) v = {};
        hpL = hpZ = 0.0f;
    }

    void setRunning (bool r)
    {
        if (r && ! running.load()) restart = true;
        running = r;
    }
    bool isRunning() const { return running.load(); }
    void setBpm (double b) { bpm = juce::jlimit (40.0, 240.0, b); }
    double getBpm() const { return bpm.load(); }
    void setPattern (Pattern p) { pattern = (int) p; }
    Pattern getPattern() const { return (Pattern) pattern.load(); }
    /** Tempos do compasso no padrao Click (2-7); os padroes de bateria sao 4/4. */
    void setBeatsPerBar (int b) { beatsPerBar = juce::jlimit (2, 7, b); }
    int getBeatsPerBar() const { return beatsPerBar.load(); }
    void setVolumeDb (float db) { gainTarget = juce::Decibels::decibelsToGain (db, -60.0f); }
    /** Tempo atual (0-based) para piscar na tela; -1 parado. */
    int getCurrentBeat() const { return running.load() ? currentBeat.load() : -1; }

    /** Thread de audio, antes de process(): segue a musica. beatPosition = tempos desde a 1a batida
        da musica. So corrige se estiver mais de 30 ms fora (sem "tremer" a cada bloco). */
    void follow (double beatPosition)
    {
        const int pat = pattern.load();
        const int beatsBar = pat == (int) Pattern::click ? beatsPerBar.load() : 4;
        const double samplesPerBeat = sampleRate * 60.0 / bpm.load();
        double target = std::fmod (beatPosition, (double) beatsBar);
        if (target < 0.0) target += beatsBar;
        double diff = target - phaseSamples / samplesPerBeat;
        if (diff > beatsBar * 0.5) diff -= beatsBar;
        if (diff < -beatsBar * 0.5) diff += beatsBar;
        if (restart.load() || std::abs (diff) * samplesPerBeat > 0.03 * sampleRate)
        {
            restart = false;
            phaseSamples = target * samplesPerBeat;
            const double pos = phaseSamples / (samplesPerBeat / 4.0);
            // se cair bem no comeco de um passo, deixa ele tocar; senao nao repete o passo atual
            step = pos - std::floor (pos) < 0.05 ? (int) std::floor (pos) - 1 : (int) std::floor (pos);
        }
    }

    void process (float* outL, float* outR, int n)
    {
        const bool on = running.load();
        if (! on && ! anyVoiceActive()) { phaseSamples = 0.0; return; }
        if (restart.exchange (false)) { phaseSamples = 0.0; step = -1; }

        const double samplesPerStep = sampleRate * 60.0 / bpm.load() / 4.0;   // semicolcheia
        const int pat = pattern.load();
        const int stepsPerBar = pat == (int) Pattern::click ? beatsPerBar.load() * 4 : 16;
        const float vol = gainTarget.load();

        for (int i = 0; i < n; ++i)
        {
            if (on)
            {
                // posicao dentro do compasso; o swing atrasa as semicolcheias pares (Shuffle)
                const double pos = phaseSamples / samplesPerStep;
                const int s = (int) std::floor (pos);
                if (s != step)
                {
                    // Shuffle: a colcheia do contratempo cai na 3a tercina do tempo (atraso de 1/6 de tempo)
                    const bool swungStep = pat == (int) Pattern::shuffle && (s % 4) == 2;
                    const double swingDelay = swungStep ? samplesPerStep * (2.0 / 3.0) : 0.0;
                    if (! swungStep || phaseSamples >= s * samplesPerStep + swingDelay)
                    {
                        step = s;
                        trigger (pat, s % stepsPerBar, stepsPerBar);
                    }
                }
                phaseSamples += 1.0;
                if (phaseSamples >= samplesPerStep * stepsPerBar) { phaseSamples -= samplesPerStep * stepsPerBar; step = -1; }
            }

            const float x = renderSample() * vol;
            outL[i] += x;
            if (outR != nullptr) outR[i] += x;
        }
    }

private:
    enum Voice { kick = 0, snare, hat, openHat, click, numVoices };
    struct VoiceState { float env = 0.0f, decay = 0.0f, phase = 0.0f, freq = 0.0f, freqEnd = 0.0f, glide = 0.0f, level = 0.0f; };

    bool anyVoiceActive() const
    {
        for (const auto& v : voices) if (v.env > 1.0e-4f) return true;
        return false;
    }

    float decayFor (double seconds) const { return (float) std::exp (-1.0 / (seconds * sampleRate)); }

    void hit (Voice v, float level)
    {
        auto& s = voices[(size_t) v];
        s.level = level;
        s.env = 1.0f;
        s.phase = 0.0f;
        switch (v)
        {
            case kick:    s.decay = decayFor (0.11); s.freq = 160.0f; s.freqEnd = 48.0f; s.glide = decayFor (0.025); break;
            case snare:   s.decay = decayFor (0.07); s.freq = 190.0f; s.freqEnd = 175.0f; s.glide = decayFor (0.05); break;
            case hat:     s.decay = decayFor (0.018); break;
            case openHat: s.decay = decayFor (0.09); voices[hat].env = 0.0f; break;
            case click:   s.decay = decayFor (0.012); break;
            default: break;
        }
        if (v == hat) voices[openHat].env *= 0.2f;   // chimbal fechado abafa o aberto
    }

    /** Dispara as pecas do passo (0..stepsPerBar-1). */
    void trigger (int pat, int s, int stepsPerBar)
    {
        if (s % 4 == 0) currentBeat = s / 4;
        const bool beat = s % 4 == 0, eighth = s % 2 == 0;
        switch ((Pattern) pat)
        {
            case Pattern::click:
                if (beat) { voices[click].freq = s == 0 ? 1760.0f : 1320.0f; hit (click, s == 0 ? 0.8f : 0.5f); }
                break;
            case Pattern::rock:
                if (s == 0 || s == 8 || s == 10) hit (kick, 1.0f);
                if (s == 4 || s == 12) hit (snare, 0.9f);
                if (eighth) hit (s == 14 ? openHat : hat, beat ? 0.5f : 0.35f);
                break;
            case Pattern::funk:
                if (s == 0 || s == 3 || s == 10 || s == 13) hit (kick, s == 0 ? 1.0f : 0.85f);
                if (s == 4 || s == 12) hit (snare, 0.9f);
                if (s == 7 || s == 9 || s == 15) hit (snare, 0.18f);   // ghost notes
                hit (s == 6 ? openHat : hat, eighth ? 0.42f : 0.24f);
                break;
            case Pattern::shuffle:
                if (s == 0 || s == 6 || s == 8) hit (kick, s == 6 ? 0.7f : 1.0f);
                if (s == 4 || s == 12) hit (snare, 0.9f);
                if (eighth) hit (hat, beat ? 0.5f : 0.3f);
                break;
            case Pattern::halfTime:
                if (s == 0 || s == 6 || s == 10) hit (kick, s == 0 ? 1.0f : 0.75f);
                if (s == 8) hit (snare, 0.95f);
                if (eighth) hit (hat, beat ? 0.45f : 0.3f);
                break;
            default: break;
        }
        juce::ignoreUnused (stepsPerBar);
    }

    float noise() { rng = rng * 1664525u + 1013904223u; return (float) (int32_t) rng * (1.0f / 2147483648.0f); }

    float renderSample()
    {
        float out = 0.0f;
        const float twoPiOverSr = juce::MathConstants<float>::twoPi / (float) sampleRate;
        const float nz = noise();
        // ruido "agudo" para chimbal (passa-altas simples de 1a ordem)
        const float hp = nz - hpZ;
        hpZ = nz;

        auto& k = voices[kick];
        if (k.env > 1.0e-4f)
        {
            k.freq = k.freqEnd + (k.freq - k.freqEnd) * k.glide;
            k.phase += k.freq * twoPiOverSr;
            out += std::sin (k.phase) * k.env * k.level * 0.9f;
            k.env *= k.decay;
        }
        auto& sn = voices[snare];
        if (sn.env > 1.0e-4f)
        {
            sn.freq = sn.freqEnd + (sn.freq - sn.freqEnd) * sn.glide;
            sn.phase += sn.freq * twoPiOverSr;
            hpL += 0.35f * (nz - hpL);
            const float body = std::sin (sn.phase) * 0.45f;
            out += (body * sn.env + (nz - 0.4f * hpL) * 0.55f * std::sqrt (sn.env)) * sn.level * 0.6f;
            sn.env *= sn.decay;
        }
        for (auto v : { hat, openHat })
        {
            auto& h = voices[(size_t) v];
            if (h.env > 1.0e-4f) { out += hp * h.env * h.level * 0.28f; h.env *= h.decay; }
        }
        auto& c = voices[click];
        if (c.env > 1.0e-4f)
        {
            c.phase += c.freq * twoPiOverSr;
            out += std::sin (c.phase) * c.env * c.level * 0.7f;
            c.env *= c.decay;
        }
        return out;
    }

    double sampleRate = 44100.0, phaseSamples = 0.0;
    int step = -1;
    std::array<VoiceState, numVoices> voices {};
    float hpL = 0.0f, hpZ = 0.0f;
    uint32_t rng = 0x1234567u;
    std::atomic<bool> running { false }, restart { false };
    std::atomic<double> bpm { 100.0 };
    std::atomic<int> pattern { (int) Pattern::rock }, beatsPerBar { 4 }, currentBeat { 0 };
    std::atomic<float> gainTarget { 0.5f };
};
} // namespace timbre
