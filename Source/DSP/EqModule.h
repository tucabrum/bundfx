#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include "Filters.h"

namespace timbre
{
/** EQ de 5 bandas com frequencias escolhidas para guitarra, mais corte de graves/agudos e volume.

      Low      shelf  100 Hz   (peso / "chug")
      Low-mid  peak   250 Hz   (embolado / corpo)
      Mid      peak   800 Hz   (presenca na banda, "nasal")
      High-mid peak   2,2 kHz  (ataque, definicao)
      High     shelf  5 kHz    (brilho / chiado)

    Cada banda vai de -12 a +12 dB. Low cut e High cut sao filtros de 2a ordem (12 dB/oit.);
    nos extremos (20 Hz / 20 kHz) ficam praticamente desligados. Com tudo em 0 o EQ e neutro. */
class EqModule
{
public:
    struct Settings
    {
        float low = 0, lowMid = 0, mid = 0, highMid = 0, high = 0;  // dB
        float lowCut = 20.0f, highCut = 20000.0f;                     // Hz
        float levelDb = 0;
    };

    static constexpr float kFreqs[5] = { 100.0f, 250.0f, 800.0f, 2200.0f, 5000.0f };

    void prepare (double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = newSampleRate;
        levelSm.reset (sampleRate, 0.05);
        levelSm.setCurrentAndTargetValue (dbToGain (current.levelDb));
        design (filters, current, sampleRate);
        reset();
    }

    void reset() { for (auto& f : filters) f.reset(); }

    void setParameters (const Settings& s)
    {
        levelSm.setTargetValue (dbToGain (s.levelDb));
        if (! sameFilters (s, current) && sampleRate > 0)
            design (filters, s, sampleRate);
        current = s;
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        const bool lowCutOn = current.lowCut > 21.0f, highCutOn = current.highCut < 19900.0f;

        for (int i = 0; i < n; ++i)
        {
            const float g = levelSm.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                float x = d[i];
                for (int b = 0; b < 5; ++b) x = filters[(size_t) b].process (x, c);
                if (lowCutOn)  x = filters[5].process (x, c);
                if (highCutOn) x = filters[6].process (x, c);
                d[i] = x * g;
            }
        }
    }

    /** Resposta total (dB) para desenhar a curva na interface. */
    static double responseDb (const Settings& s, double freq, double sr = 48000.0)
    {
        std::array<Biquad, 7> f;
        design (f, s, sr);
        double db = s.levelDb;
        for (int b = 0; b < 5; ++b) db += f[(size_t) b].magnitudeDb (freq, sr);
        if (s.lowCut > 21.0f)     db += f[5].magnitudeDb (freq, sr);
        if (s.highCut < 19900.0f) db += f[6].magnitudeDb (freq, sr);
        return db;
    }

private:
    static void design (std::array<Biquad, 7>& f, const Settings& s, double sr)
    {
        using T = Biquad::Type;
        f[0].set (T::lowShelf,  sr, kFreqs[0], 0.7f, s.low);
        f[1].set (T::peak,      sr, kFreqs[1], 1.0f, s.lowMid);
        f[2].set (T::peak,      sr, kFreqs[2], 1.0f, s.mid);
        f[3].set (T::peak,      sr, kFreqs[3], 1.0f, s.highMid);
        f[4].set (T::highShelf, sr, kFreqs[4], 0.7f, s.high);
        f[5].set (T::highPass,  sr, s.lowCut, 0.707f);
        f[6].set (T::lowPass,   sr, s.highCut, 0.707f);
    }

    static bool sameFilters (const Settings& a, const Settings& b)
    {
        return a.low == b.low && a.lowMid == b.lowMid && a.mid == b.mid && a.highMid == b.highMid
            && a.high == b.high && a.lowCut == b.lowCut && a.highCut == b.highCut;
    }

    double sampleRate = 0.0;
    Settings current;
    std::array<Biquad, 7> filters;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> levelSm { 1.0f };
};
} // namespace timbre
