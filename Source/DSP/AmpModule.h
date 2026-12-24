#pragma once

#include <juce_dsp/juce_dsp.h>
#include "Filters.h"
#include "NamEngine.h"

namespace timbre
{
/** Amplificador valvulado simulado:
    pre-amp com 1-3 estagios de triodo (oversampling 4x) -> tone stack (bass/mid/treble)
    -> power amp push-pull com "sag" e presence (oversampling 4x).
    Canal Capture: no lugar do pre/power amp simulados toca uma captura NAM (.nam) de um amp real;
    Gain vira o ganho de entrada da captura, Master o volume, e o tone stack continua valendo. */
class AmpModule
{
public:
    enum class Channel { clean = 0, crunch, lead, capture };

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        osRate = sampleRate * 4.0;
        using OS = juce::dsp::Oversampling<float>;
        preOs   = std::make_unique<OS> (2, 2, OS::filterHalfBandPolyphaseIIR, true, false);
        powerOs = std::make_unique<OS> (2, 2, OS::filterHalfBandPolyphaseIIR, true, false);
        preOs->initProcessing ((size_t) maxBlockSize);
        mono.assign ((size_t) maxBlockSize, 0.0f);
        preparedBlock = maxBlockSize;
        captureIn.reset (sampleRate, 0.03);
        captureOut.reset (sampleRate, 0.03);
        {
            const juce::SpinLock::ScopedLockType sl (captureLock);
            if (capture != nullptr) capture->prepare (sampleRate, maxBlockSize);
        }
        powerOs->initProcessing ((size_t) maxBlockSize);

        preGain.reset (osRate, 0.03);
        powerGain.reset (osRate, 0.03);
        makeup.reset (sampleRate, 0.05);
        sagAttack  = std::exp (-1.0f / (0.004f * (float) osRate));
        sagRelease = std::exp (-1.0f / (0.150f * (float) osRate));
        for (auto& d : stageDc) d.prepare (osRate);
        powerDc.prepare (osRate);
        updateFilters();
        reset();
    }

    void reset()
    {
        if (preOs) preOs->reset();
        if (powerOs) powerOs->reset();
        inputHp.reset(); bright.reset(); midPush.reset();
        for (auto& f : stageLp) f.reset();
        for (auto& d : stageDc) d.reset();
        bass.reset(); mid.reset(); treble.reset(); presence.reset(); resonance.reset(); outLp.reset();
        powerDc.reset();
        sagEnv = { 0.0f, 0.0f };
        const juce::SpinLock::ScopedTryLockType sl (captureLock);
        if (sl.isLocked() && capture != nullptr) capture->reset();
    }

    /** Troca a captura NAM (fora da thread de audio). Devolve a anterior, para ser destruida
        fora da thread de audio tambem. O modelo ja deve vir preparado na taxa atual. */
    std::unique_ptr<NamModel> swapCapture (std::unique_ptr<NamModel> m)
    {
        const juce::SpinLock::ScopedLockType sl (captureLock);
        std::swap (capture, m);
        hasCapture = capture != nullptr;
        if (capture != nullptr) captureNorm.store (capture->getNormalisationGain());
        return m;
    }
    bool isCaptureLoaded() const noexcept { return hasCapture.load(); }
    double getPreparedRate() const noexcept { return sampleRate; }
    int getPreparedBlock() const noexcept { return preparedBlock; }

    void setParameters (int newChannel, float gain, float bassV, float midV, float trebleV, float presenceV, float masterV)
    {
        auto ch = (Channel) juce::jlimit (0, 3, newChannel);
        // Capture sem arquivo carregado (ainda carregando, ou o arquivo sumiu): toca o Crunch interno
        if (ch == Channel::capture && ! hasCapture.load()) ch = Channel::crunch;
        if (ch != channel) { channel = ch; reset(); }

        bassDb     = (bassV - 5.0f) / 5.0f * 12.0f;
        midDb      = (midV - 5.0f) / 5.0f * 10.0f;
        trebleDb   = (trebleV - 5.0f) / 5.0f * 12.0f;
        presenceDb = presenceV / 10.0f * 9.0f - 2.0f;

        if (channel == Channel::capture)
        {
            // Gain 5 = nivel de referencia; cada ponto = 4 dB (-20..+20). Master 5 = 0 dB (+-12 dB).
            captureIn.setTargetValue (dbToGain ((gain - 5.0f) * 4.0f));
            captureOut.setTargetValue (dbToGain ((masterV - 5.0f) * 2.4f + kCaptureTrimDb) * captureNorm.load());
            updateFilters();
            return;
        }

        const float n = gain / 10.0f;
        float lo = 0, hi = 0;
        switch (channel)
        {
            case Channel::clean:  lo = -6.0f; hi = 18.0f; numStages = 1; break;
            case Channel::crunch: lo = 8.0f;  hi = 40.0f; numStages = 2; break;
            case Channel::lead:   lo = 20.0f; hi = 58.0f; numStages = 3; break;
        }
        const float totalDb = lo + (hi - lo) * n;
        preGain.setTargetValue (dbToGain (totalDb / (float) numStages + 4.0f));

        const float m = masterV / 10.0f;
        powerGain.setTargetValue (dbToGain (-14.0f + 26.0f * m));

        // Equilibrio de volume entre canais: RMS medido (dB relativo ao DI, master 5) com o
        // BundFxRender --test. O alvo deixa o Clean ~2 dB abaixo dos canais saturados, e o
        // knob Gain ainda aumenta um pouco o volume (como num amp real), sem saltos de 20 dB.
        static constexpr float measured[3][5] = { { -9.2f, -3.5f, 1.9f, 6.7f, 10.5f },
                                                  {  4.6f, 10.2f, 14.1f, 16.6f, 18.1f },
                                                  { 14.4f, 17.1f, 18.6f, 19.2f, 19.6f } };
        const float target = (channel == Channel::clean ? 9.0f : 11.0f) + 0.5f * gain;
        makeup.setTargetValue (dbToGain (target - knobTable (measured[(int) channel], gain)));

        updateFilters();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) numSamples);

        if (channel == Channel::capture)
        {
            processCapture (buffer, numCh, numSamples);
            return;
        }

        // Filtros de entrada (taxa normal)
        for (int c = 0; c < numCh; ++c)
        {
            float* d = buffer.getWritePointer (c);
            for (int i = 0; i < numSamples; ++i)
            {
                float x = inputHp.process (d[i], c);
                if (channel == Channel::clean) x = bright.process (x, c);
                d[i] = x;
            }
        }

        // --- Pre-amp (4x) ---
        {
            auto os = preOs->processSamplesUp (block);
            const int n = (int) os.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const float g = preGain.getNextValue();
                for (int c = 0; c < numCh; ++c)
                {
                    float* d = os.getChannelPointer ((size_t) c);
                    float x = d[i];
                    for (int s = 0; s < numStages; ++s)
                    {
                        x = triode (x * g);
                        x = stageDc[(size_t) s].process (x, c);
                        x = stageLp[(size_t) s].lowPass (x, c);
                        if (channel == Channel::lead && s == 0) x = midPush.process (x, c);
                    }
                    d[i] = x * 0.5f;
                }
            }
            preOs->processSamplesDown (block);
        }

        // --- Tone stack (taxa normal) ---
        for (int c = 0; c < numCh; ++c)
        {
            float* d = buffer.getWritePointer (c);
            for (int i = 0; i < numSamples; ++i)
                d[i] = treble.process (mid.process (bass.process (d[i], c), c), c);
        }

        // --- Power amp (4x) com sag ---
        {
            auto os = powerOs->processSamplesUp (block);
            const int n = (int) os.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const float g = powerGain.getNextValue();
                for (int c = 0; c < numCh; ++c)
                {
                    float* d = os.getChannelPointer ((size_t) c);
                    float x = d[i] * g;
                    const float level = std::abs (x);
                    auto& env = sagEnv[(size_t) c];
                    env = level + (level > env ? sagAttack : sagRelease) * (env - level);
                    x = x / (1.0f + 0.35f * env);           // a fonte "cede" com sinal alto
                    x = std::tanh (x + 0.08f * x * x);       // push-pull levemente assimetrico
                    d[i] = powerDc.process (x, c) * 0.8f;
                }
            }
            powerOs->processSamplesDown (block);
        }

        // Presence / ressonancia do transformador + equilibrio de volume entre canais
        for (int i = 0; i < numSamples; ++i)
        {
            const float g = makeup.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                d[i] = outLp.process (presence.process (resonance.process (d[i], c), c), c) * g;
            }
        }
    }

    /** Volume extra das capturas (dB), medido com DIs reais para ficar perto dos canais internos. */
    static constexpr float kCaptureTrimDb = -1.0f;

private:
    void processCapture (juce::AudioBuffer<float>& buffer, int numCh, int numSamples)
    {
        const juce::SpinLock::ScopedTryLockType sl (captureLock);
        if (! sl.isLocked() || capture == nullptr || numSamples > preparedBlock)
        {
            buffer.clear();   // so no instante da troca de captura
            return;
        }

        // A captura e mono: soma os canais, toca o modelo e copia para os dois lados
        float* m = mono.data();
        for (int i = 0; i < numSamples; ++i)
        {
            float x = buffer.getSample (0, i);
            if (numCh > 1) x = 0.5f * (x + buffer.getSample (1, i));
            m[i] = inputHp.process (x, 0) * captureIn.getNextValue();
        }
        capture->process (m, m, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            float x = treble.process (mid.process (bass.process (m[i], 0), 0), 0);
            x = presence.process (x, 0) * captureOut.getNextValue();
            m[i] = std::isfinite (x) ? x : 0.0f;
        }
        for (int c = 0; c < numCh; ++c)
            buffer.copyFrom (c, 0, m, numSamples);
    }

    static float triode (float x) noexcept
    {
        // Lado positivo satura antes (corrente de grade), negativo corta de forma mais suave.
        return x >= 0.0f ? std::tanh (x) : std::tanh (0.75f * x) / 0.75f * 0.9f;
    }

    void updateFilters()
    {
        using T = Biquad::Type;
        const float inHz = channel == Channel::lead ? 140.0f : (channel == Channel::crunch ? 90.0f : (channel == Channel::capture ? 25.0f : 60.0f));
        inputHp.set (T::highPass, sampleRate, inHz, 0.7f);
        bright.set (T::highShelf, sampleRate, 2500.0f, 0.7f, 4.0f);
        midPush.set (T::peak, osRate, 800.0f, 0.7f, 4.0f);

        const float lpHz[3] = { 12000.0f, 9000.0f, 7000.0f };
        for (size_t s = 0; s < stageLp.size(); ++s)
            stageLp[s].setLowPass (osRate, lpHz[s]);

        bass.set (T::lowShelf, sampleRate, 120.0f, 0.7f, bassDb);
        mid.set (T::peak, sampleRate, 650.0f, 0.8f, midDb);
        treble.set (T::highShelf, sampleRate, 2800.0f, 0.7f, trebleDb);
        presence.set (T::highShelf, sampleRate, 3800.0f, 0.7f, presenceDb);
        resonance.set (T::peak, sampleRate, 105.0f, 1.0f, 2.5f);
        outLp.set (T::lowPass, sampleRate, 14000.0f, 0.7f);
    }

    double sampleRate = 44100.0, osRate = 176400.0;
    Channel channel = Channel::crunch;
    int numStages = 2;
    float bassDb = 0, midDb = 0, trebleDb = 0, presenceDb = 0;
    float sagAttack = 0, sagRelease = 0;
    std::array<float, 2> sagEnv {};

    std::unique_ptr<juce::dsp::Oversampling<float>> preOs, powerOs;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> preGain { 1.0f }, powerGain { 1.0f }, makeup { 1.0f };

    Biquad inputHp, bright, midPush;
    std::array<OnePole, 3> stageLp;
    std::array<DCBlocker, 3> stageDc;
    DCBlocker powerDc;
    Biquad bass, mid, treble, presence, resonance, outLp;

    // captura NAM
    juce::SpinLock captureLock;
    std::unique_ptr<NamModel> capture;
    std::atomic<bool> hasCapture { false };
    std::atomic<float> captureNorm { 1.0f };
    int preparedBlock = 0;
    std::vector<float> mono;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> captureIn { 1.0f }, captureOut { 1.0f };
};
} // namespace timbre
