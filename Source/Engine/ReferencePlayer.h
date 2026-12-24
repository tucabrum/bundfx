#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <memory>

namespace timbre
{
/** A/B do bloco Match: toca a referencia NO LUGAR do som da guitarra, com o mesmo volume.

    O volume da guitarra e medido enquanto voce ouve o seu som (so os trechos tocados, media de
    ~3 s) e fica parado durante a comparacao. A troca
    tem um crossfade de 30 ms. Se o DI do Reamp tem a mesma duracao da referencia (a mesma
    gravacao), a referencia segue a posicao do Reamp: a troca cai no mesmo ponto da musica. */
class ReferencePlayer
{
public:
    struct Source
    {
        juce::AudioBuffer<float> audio;   // estereo, ja na taxa do app
        double rate = 0;
        juce::File file;
        double rms = 0;                    // RMS so dos trechos tocados
        float peak = 0;
    };

    void prepare (double sr)
    {
        sampleRate = sr;
        mix.reset (sr, 0.03);
        mix.setCurrentAndTargetValue (active.load() ? 1.0f : 0.0f);
    }

    void setSource (std::shared_ptr<Source> s)
    {
        std::shared_ptr<Source> old;   // libera fora do lock
        const juce::SpinLock::ScopedLockType sl (lock);
        old = std::move (source);
        source = std::move (s);
        pos = 0;
    }

    std::shared_ptr<Source> getSource() const
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        return source;
    }

    void setActive (bool on) { active = on; }
    bool isActive() const noexcept { return active.load(); }
    /** RMS medido da guitarra (dBFS), ou -100 se ainda nao tocou. */
    float getGuitarLevelDb() const noexcept { const double ms = guitarMs.load(); return ms > 0 ? (float) (10.0 * std::log10 (ms)) : -100.0f; }

    /** A referencia tem a mesma duracao do DI do Reamp (2%): e a mesma gravacao, da para sincronizar. */
    static bool sameTake (double referenceSeconds, double reampSeconds)
    {
        return reampSeconds > 0.0 && std::abs (referenceSeconds - reampSeconds) < 0.02 * referenceSeconds;
    }

    /** Thread de audio, depois do limitador da guitarra. reampFraction: posicao do Reamp no inicio do
        bloco (0..1) e reampSeconds a duracao dele; sem Reamp (ou outra gravacao) a referencia toca
        solta, continuando de onde parou. */
    void process (float* L, float* R, int n, double reampFraction, double reampSeconds)
    {
        if (n <= 0) return;
        // o volume da guitarra so e medido enquanto ela esta sendo ouvida: comparando, o ganho
        // fica parado (senao a referencia subiria e desceria com a dinamica de quem toca)
        if (! active.load() && mix.getCurrentValue() <= 0.0f) measureGuitar (L, R, n);

        mix.setTargetValue (active.load() ? 1.0f : 0.0f);
        if (! mix.isSmoothing() && mix.getCurrentValue() <= 0.0f) return;

        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked() || source == nullptr || source->audio.getNumSamples() == 0 || std::abs (source->rate - sampleRate) > 1.0)
        {
            mix.skip (n);   // sem referencia pronta: continua a guitarra
            return;
        }

        const auto& a = source->audio;
        const juce::int64 len = a.getNumSamples();
        if (reampFraction >= 0.0 && sameTake ((double) len / source->rate, reampSeconds))
        {
            // segue o Reamp, mas so pula quando se afasta mais de 20 ms (saltinhos a cada bloco estalariam)
            const auto target = juce::jlimit ((juce::int64) 0, len - 1, (juce::int64) std::llround (reampFraction * (double) len));
            auto drift = std::abs (target - pos % len);
            drift = std::min (drift, len - drift);
            if (drift > (juce::int64) (0.02 * sampleRate)) pos = target;
        }
        pos %= len;

        // mesmo volume da guitarra; sem guitarra medida ainda, -20 dBFS (o nivel dos presets)
        const double guitarRms = guitarMs.load() > 0 ? std::sqrt (guitarMs.load()) : 0.1;
        // ...mas sem passar de -1 dBFS no pico (gravacoes muito dinamicas clipariam)
        const double maxGain = source->peak > 0 ? 0.891 / source->peak : 10.0;
        const float gain = (float) juce::jlimit (0.01, juce::jmin (10.0, maxGain), guitarRms / juce::jmax (1e-6, source->rms));

        const float* rl = a.getReadPointer (0);
        const float* rr = a.getReadPointer (juce::jmin (1, a.getNumChannels() - 1));
        for (int i = 0; i < n; ++i)
        {
            const float m = mix.getNextValue();
            L[i] = juce::jlimit (-1.0f, 1.0f, L[i] * (1.0f - m) + rl[pos] * gain * m);
            if (R != nullptr) R[i] = juce::jlimit (-1.0f, 1.0f, R[i] * (1.0f - m) + rr[pos] * gain * m);
            if (++pos >= len) pos = 0;
        }
    }

    /** RMS so dos trechos tocados (quadros de 50 ms ate 30 dB abaixo do mais forte). */
    static double playedRms (const juce::AudioBuffer<float>& a, double sr)
    {
        const int frame = juce::jmax (1, (int) (0.05 * sr));
        std::vector<double> ms;
        for (int s = 0; s + frame <= a.getNumSamples(); s += frame)
        {
            double sum = 0;
            for (int c = 0; c < a.getNumChannels(); ++c)
            {
                const float* d = a.getReadPointer (c, s);
                for (int i = 0; i < frame; ++i) sum += (double) d[i] * d[i];
            }
            ms.push_back (sum / (frame * a.getNumChannels()));
        }
        if (ms.empty()) return 0.0;
        const double loudest = *std::max_element (ms.begin(), ms.end());
        double sum = 0;
        int count = 0;
        for (double m : ms)
            if (m >= loudest * 1e-3) { sum += m; ++count; }
        return count > 0 ? std::sqrt (sum / count) : 0.0;
    }

private:
    void measureGuitar (const float* L, const float* R, int n)
    {
        double sum = 0;
        for (int i = 0; i < n; ++i)
        {
            const double l = L[i], r = R != nullptr ? R[i] : L[i];
            sum += 0.5 * (l * l + r * r);
        }
        const double blockMs = sum / n;
        if (blockMs < 1e-5) return;   // abaixo de -50 dBFS: nao esta tocando, guarda a medida
        const double prev = guitarMs.load();
        const double alpha = juce::jmin (1.0, n / (3.0 * sampleRate));
        guitarMs = prev <= 0 ? blockMs : prev + (blockMs - prev) * alpha;
    }

    mutable juce::SpinLock lock;
    std::shared_ptr<Source> source;
    juce::int64 pos = 0;
    std::atomic<bool> active { false };
    std::atomic<double> guitarMs { 0.0 };
    juce::SmoothedValue<float> mix { 0.0f };
    double sampleRate = 44100.0;
};
} // namespace timbre
