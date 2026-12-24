#pragma once

#include "PedalBase.h"

namespace timbre
{
/** Pedal de overdrive (pouco ganho, para empurrar o amp ou tocar "na beira"), cinco circuitos:
    - Mid-hump: clipping so acima de ~720 Hz somado ao limpo (o grave passa limpo), corcova de medios.
    - Transparent: limpo + clipado de germanio em paralelo; o Drive troca um pelo outro (o grave fica).
    - Blues: clipping simetrico macio e resposta quase plana; Tone e um "treble" de verdade.
    - Clean boost: so ganho (ate +20 dB), satura de leve no fim; para empurrar o amp sem mudar o timbre.
    - Treble booster: transistor de germanio depois de um corte de graves; Tone = Range (quanto grave entra). */
class OverdriveModule : public PedalBase
{
public:
    enum class Type { midHump = 0, transparent, blues, cleanBoost, trebleBooster, count };

    static const juce::StringArray& typeNames()
    {
        static const juce::StringArray n { "Mid-hump", "Transparent", "Blues", "Clean boost", "Treble booster" };
        return n;
    }

    void setParameters (int newType, float drive0to10, float tone0to10, float levelDb)
    {
        const auto t = (Type) juce::jlimit (0, (int) Type::count - 1, newType);
        if (t != type) { type = t; reset(); }
        const bool toneChanged = std::abs (tone0to10 / 10.0f - tone) > 1.0e-4f;
        tone = tone0to10 / 10.0f;
        n = drive0to10 / 10.0f;

        float driveDb = 0.0f;
        switch (type)
        {
            case Type::midHump:       driveDb = 4.0f + 36.0f * n; break;
            case Type::transparent:   driveDb = 2.0f + 34.0f * n; break;
            case Type::blues:         driveDb = 2.0f + 30.0f * n; break;
            case Type::cleanBoost:    driveDb = 20.0f * n; break;
            case Type::trebleBooster: driveDb = 8.0f + 26.0f * n; break;
            default: break;
        }
        // RMS de saida - entrada (dB), medido pelo BundFxRender --calibrate-drives (DI de referencia)
        static constexpr float measured[(int) Type::count][5] = {
            { -3.8f, 2.0f, 8.2f, 12.9f, 16.0f },
            { 1.4f, 3.8f, 9.1f, 14.7f, 19.1f },
            { -2.0f, 5.2f, 11.6f, 16.6f, 19.9f },
            { 0.0f, 5.0f, 9.9f, 14.7f, 19.3f },     // (nao usado: o clean boost nao compensa)
            { 2.4f, 8.3f, 13.6f, 17.7f, 20.5f } };
        // o clean boost existe para aumentar o volume: o Drive dele e o quanto ele sobe
        setGainAndLevel (driveDb, measured[(int) type], drive0to10, levelDb, type != Type::cleanBoost);
        if (toneChanged || filtersDirty) updateFilters();
    }

    Type getType() const noexcept { return type; }

protected:
    float nonLinear (float x, float g, int c) noexcept override
    {
        switch (type)
        {
            case Type::midHump:
            {
                const float clipped = clip::asymSoft (clipHp.process (x, c) * g) * 0.45f;
                return antiFizz.process (0.5f * x + clipped, c);
            }
            case Type::transparent:
            {
                // o Drive gira os dois lados juntos: mais clipado e menos limpo
                const float clipped = clip::germanium (clipHp.process (x, c) * g) * 0.5f;
                const float clean = x * (1.0f - 0.75f * n);
                return antiFizz.process (clean + clipped * (0.35f + 0.65f * n), c);
            }
            case Type::blues:
            {
                const float y = preEmph.process (preHp.process (x, c), c);
                return antiFizz.process (std::tanh (y * g) * 0.6f, c);
            }
            case Type::cleanBoost:
            {
                // headroom de um op-amp a 18 V: limpo ate perto do teto e depois arredonda
                const float y = x * g;
                return 2.0f * std::tanh (0.5f * y);
            }
            case Type::trebleBooster:
            {
                const float hp = clipHp.process (x, c);
                const float y = clip::biased (hp * g, 0.35f) * 0.7f;
                return antiFizz.process (y + 0.12f * x, c);
            }
            default: break;
        }
        return x;
    }

    float postFilter (float x, int c) noexcept override
    {
        switch (type)
        {
            case Type::midHump:       return shelf.process (toneLp.process (x, c), c);
            case Type::transparent:   return shelf.process (x, c);
            case Type::blues:         return shelf.process (toneLp.process (x, c), c);
            case Type::cleanBoost:    return shelf.process (x, c);
            case Type::trebleBooster: return toneLp.process (x, c);
            default: break;
        }
        return x;
    }

    void updateFilters() override
    {
        filtersDirty = false;
        using T = Biquad::Type;
        antiFizz.set (T::lowPass, osRate, 11000.0f, 0.6f);
        switch (type)
        {
            case Type::midHump:
                clipHp.set (T::highPass, osRate, 720.0f, 0.6f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 900.0f, 7500.0f), 0.6f);
                shelf.set (T::highShelf, sampleRate, 3000.0f, 0.7f, (tone - 0.5f) * 4.0f);
                break;
            case Type::transparent:
                clipHp.set (T::highPass, osRate, 160.0f, 0.6f);
                shelf.set (T::highShelf, sampleRate, 1500.0f, 0.6f, (tone - 0.5f) * 14.0f);
                break;
            case Type::blues:
                preHp.set (T::highPass, osRate, 90.0f, 0.7f);
                preEmph.set (T::peak, osRate, 1000.0f, 0.6f, 2.0f);
                toneLp.set (T::lowPass, sampleRate, 7500.0f, 0.6f);
                shelf.set (T::highShelf, sampleRate, 2000.0f, 0.6f, (tone - 0.5f) * 14.0f);
                break;
            case Type::cleanBoost:
                shelf.set (T::highShelf, sampleRate, 3000.0f, 0.6f, (tone - 0.5f) * 12.0f);
                break;
            case Type::trebleBooster:
                // Range: no 10 so o agudo entra (o classico dos anos 60), no 0 quase tudo
                clipHp.set (T::highPass, osRate, expMap (tone, 220.0f, 2600.0f), 0.6f);
                toneLp.set (T::lowPass, sampleRate, 9000.0f, 0.6f);
                break;
            default: break;
        }
    }

    void resetFilters() override
    {
        clipHp.reset(); preHp.reset(); preEmph.reset(); antiFizz.reset(); toneLp.reset(); shelf.reset();
        filtersDirty = true;
    }

private:
    Type type = Type::midHump;
    float tone = 0.5f, n = 0.3f;
    bool filtersDirty = true;
    Biquad clipHp, preHp, preEmph, antiFizz, toneLp, shelf;
};
} // namespace timbre
