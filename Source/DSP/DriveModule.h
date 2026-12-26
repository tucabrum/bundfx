#pragma once

#include "PedalBase.h"

namespace timbre
{
/** Pedal de distorcao/fuzz (o bloco "Distortion"), oito circuitos:
    - Classic: op-amp com muito ganho e diodos para o terra; Tone abre o filtro (estilo "rato").
    - Metal: dois estagios, graves e agudos fortes com os medios cavados.
    - Fuzz: dois transistores saturados, assimetrico; limpa quando se abaixa o volume da guitarra.
    - Big Muff: dois estagios de clipping em cascata (sustain enorme) e o tone que cava o medio no meio.
    - Swedish chainsaw: o pedal sueco com tudo no maximo: grave e medio-agudo ressonantes ("serra eletrica").
      O agudo e enfatizado antes do clipping (o zumbido rasgado) e o Tone abre os agudos depois dele.
    - Modern high-gain: entrada apertada (sem embolar), dois estagios e EQ de 3 bandas depois.
    - Octave fuzz: retificacao de onda completa -> oitava acima (melhor acima da 12a casa, captador do braco).
    - Gated fuzz: transistor "com bateria fraca": notas fracas cortam e engasgam (Starve controla o quanto). */
class DriveModule : public PedalBase
{
public:
    enum class Type { classic = 0, metal, fuzz, bigMuff, swedish, modern, octaveFuzz, gatedFuzz, count };

    static const juce::StringArray& typeNames()
    {
        static const juce::StringArray n { "Classic", "Metal", "Fuzz", "Big Muff", "Swedish chainsaw",
                                           "Modern high-gain", "Octave fuzz", "Gated fuzz" };
        return n;
    }

    struct Settings
    {
        int type = 0;
        float gain = 5.0f, tone = 5.0f, levelDb = 0.0f;
        float bass = 5.0f, mid = 5.0f, treble = 5.0f;   // Modern high-gain (5 = plano)
        float starve = 4.0f;                            // Gated fuzz
    };

    void setParameters (const Settings& s)
    {
        const auto t = (Type) juce::jlimit (0, (int) Type::count - 1, s.type);
        if (t != type) { type = t; reset(); }
        const bool changed = std::abs (s.tone / 10.0f - tone) > 1.0e-4f || std::abs (s.bass - bass) > 1.0e-4f
                             || std::abs (s.mid - mid) > 1.0e-4f || std::abs (s.treble - treble) > 1.0e-4f;
        tone = s.tone / 10.0f;
        bass = s.bass; mid = s.mid; treble = s.treble;
        starve = s.starve / 10.0f;
        const float n = s.gain / 10.0f;

        float driveDb = 0.0f;
        switch (type)
        {
            case Type::classic:    driveDb = 12.0f + 42.0f * n; break;
            case Type::metal:      driveDb = 16.0f + 40.0f * n; break;
            case Type::fuzz:       driveDb = 18.0f + 42.0f * n; break;
            case Type::bigMuff:    driveDb = 14.0f + 36.0f * n; break;
            case Type::swedish:    driveDb = 18.0f + 40.0f * n; break;
            case Type::modern:     driveDb = 14.0f + 42.0f * n; break;
            case Type::octaveFuzz: driveDb = 10.0f + 36.0f * n; break;
            case Type::gatedFuzz:  driveDb = 14.0f + 40.0f * n; break;
            default: break;
        }
        // RMS de saida - entrada (dB), medido pelo BundFxRender --calibrate-drives (DI de referencia)
        static constexpr float measured[(int) Type::count][5] = {
            { 8.7f, 15.5f, 19.2f, 21.1f, 22.0f },
            { 14.3f, 17.5f, 19.2f, 20.0f, 20.4f },
            { 6.2f, 11.6f, 14.5f, 16.0f, 16.7f },
            { 10.2f, 13.1f, 14.7f, 15.6f, 16.0f },
            { 21.6f, 25.3f, 27.1f, 28.0f, 28.3f },
            { 14.0f, 18.6f, 21.0f, 22.1f, 22.6f },
            { 1.7f, 6.7f, 9.1f, 9.5f, 8.6f },
            { -0.9f, 10.4f, 15.8f, 18.6f, 20.0f } };
        setGainAndLevel (driveDb, measured[(int) type], s.gain, s.levelDb);
        if (changed || filtersDirty) updateFilters();
    }

    Type getType() const noexcept { return type; }

protected:
    float nonLinear (float x, float g, int c) noexcept override
    {
        switch (type)
        {
            case Type::classic:
            {
                float y = preEmph.process (preHp.process (x, c), c);
                y = clip::hardish (std::tanh (y * g * 0.6f) * 2.2f) * 0.55f;
                return antiFizz.process (y, c);
            }
            case Type::metal:
            {
                float y = preEmph.process (preHp.process (x, c), c);
                y = std::tanh (y * g);
                y = stageHp.process (y, c);
                y = clip::hardish (y * 3.0f) * 0.5f;
                return antiFizz.process (y, c);
            }
            case Type::fuzz:
            {
                float y = preHp.process (x, c) * g;
                y = clip::biased (y, 0.3f);
                y = clip::hardish (y * 1.6f) * 0.5f;
                return antiFizz.process (y, c);
            }
            case Type::bigMuff:
            {
                float y = preHp.process (x, c);
                y = std::tanh (y * g);
                y = stageHp.process (y, c);          // acoplamento entre os estagios: tira grave
                y = std::tanh (y * 5.0f) * 0.6f;
                return antiFizz.process (y, c);
            }
            case Type::swedish:
            {
                float y = preEmph.process (preHp.process (x, c), c);
                y = clip::hardish (std::tanh (y * g * 0.8f) * 2.5f) * 0.55f;
                return antiFizz.process (y, c);
            }
            case Type::modern:
            {
                float y = preEmph.process (preHp.process (x, c), c);
                y = clip::asymSoft (y * g);
                y = stageHp.process (y, c);
                y = clip::hardish (y * 2.5f) * 0.5f;
                return antiFizz.process (y, c);
            }
            case Type::octaveFuzz:
            {
                const float a = preHp.process (x, c) * g;
                // onda completa: a frequencia fundamental vira o dobro (+ um pouco da original)
                float y = std::tanh (1.2f * std::abs (a) + 0.25f * a);
                y = clip::hardish (y * 1.4f) * 0.55f;
                return antiFizz.process (y, c);
            }
            case Type::gatedFuzz:
            {
                // zona morta antes do transistor: o que fica abaixo do limiar some (o "engasgo")
                const float a = preHp.process (x, c) * g * 0.25f;
                const float th = 0.01f + 0.35f * starve * starve;
                const float d = a > th ? a - th : (a < -th ? a + th : 0.0f);
                float y = clip::biased (d * 4.0f, 0.3f + 0.4f * starve);
                y = clip::hardish (y * 1.8f) * 0.5f;
                return antiFizz.process (y, c);
            }
            default: break;
        }
        return x;
    }

    float postFilter (float x, int c) noexcept override
    {
        switch (type)
        {
            case Type::classic:
            case Type::fuzz:
                return post1.process (toneLp2.process (toneLp.process (x, c), c), c);
            case Type::metal:
                return post3.process (post2.process (post1.process (toneLp.process (x, c), c), c), c);
            case Type::bigMuff:
            {
                // o tone do Muff: mistura um passa-baixa e um passa-alta; no meio, os medios somem
                const float lo = toneLp.process (x, c), hi = toneHp.process (x, c);
                return post1.process ((1.0f - tone) * lo + tone * hi * 1.3f, c);
            }
            case Type::swedish:
                return toneLp2.process (post3.process (post2.process (post1.process (toneLp.process (x, c), c), c), c), c);
            case Type::modern:
                return toneLp.process (post3.process (post2.process (post1.process (x, c), c), c), c);
            case Type::octaveFuzz:
            case Type::gatedFuzz:
                return toneLp2.process (toneLp.process (x, c), c);
            default: break;
        }
        return x;
    }

    void updateFilters() override
    {
        filtersDirty = false;
        using T = Biquad::Type;
        antiFizz.set (T::lowPass, osRate, 11000.0f, 0.6f);
        auto knobDb = [] (float k) { return (k - 5.0f) * 2.4f; };            // 0..10 -> -12..+12 dB

        switch (type)
        {
            case Type::classic:
                preHp.set (T::highPass, osRate, 110.0f, 0.7f);
                preEmph.set (T::peak, osRate, 950.0f, 0.8f, 5.0f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 1400.0f, 9000.0f), 0.7f);
                toneLp2.set (T::lowPass, sampleRate, expMap (tone, 2500.0f, 14000.0f), 0.7f);
                post1.set (T::peak, sampleRate, 550.0f, 0.9f, -3.0f * tone);
                break;
            case Type::metal:
                preHp.set (T::highPass, osRate, 100.0f, 0.7f);
                preEmph.set (T::peak, osRate, 800.0f, 0.7f, 6.0f);
                stageHp.set (T::highPass, osRate, 60.0f, 0.7f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 3000.0f, 12000.0f), 0.7f);
                post1.set (T::lowShelf, sampleRate, 120.0f, 0.7f, 5.0f);
                post2.set (T::peak, sampleRate, 650.0f, 0.8f, -8.0f);
                post3.set (T::highShelf, sampleRate, 3500.0f, 0.7f, 4.0f);
                break;
            case Type::fuzz:
                preHp.set (T::highPass, osRate, 45.0f, 0.7f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 650.0f, 6000.0f), 0.7f);
                toneLp2.set (T::lowPass, sampleRate, expMap (tone, 1500.0f, 12000.0f), 0.7f);
                post1.set (T::peak, sampleRate, 700.0f, 0.7f, -6.0f * (1.0f - std::abs (tone - 0.5f) * 2.0f));
                break;
            case Type::bigMuff:
                preHp.set (T::highPass, osRate, 80.0f, 0.7f);
                stageHp.set (T::highPass, osRate, 110.0f, 0.7f);
                toneLp.set (T::lowPass, sampleRate, 650.0f, 0.5f);
                toneHp.set (T::highPass, sampleRate, 1100.0f, 0.5f);
                post1.set (T::lowPass, sampleRate, 9000.0f, 0.6f);
                break;
            case Type::swedish:
                preHp.set (T::highPass, osRate, 100.0f, 0.7f);
                preEmph.set (T::peak, osRate, 1500.0f, 0.8f, 5.0f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 6000.0f, 11000.0f), 0.6f);
                toneLp2.set (T::highShelf, sampleRate, 3000.0f, 0.7f, -3.0f + 9.0f * tone);  // Tone abre os agudos
                post1.set (T::peak, sampleRate, 100.0f, 0.9f, 7.0f);
                post2.set (T::peak, sampleRate, 1350.0f, 1.1f, 6.0f + 7.0f * tone);   // Tone = o quanto "serra"
                post3.set (T::peak, sampleRate, 420.0f, 0.9f, -4.0f);
                break;
            case Type::modern:
                preHp.set (T::highPass, osRate, 140.0f, 0.7f);
                preEmph.set (T::peak, osRate, 1000.0f, 0.7f, 4.0f);
                stageHp.set (T::highPass, osRate, 80.0f, 0.7f);
                post1.set (T::lowShelf, sampleRate, 110.0f, 0.7f, knobDb (bass));
                post2.set (T::peak, sampleRate, 750.0f, 0.9f, knobDb (mid));
                post3.set (T::highShelf, sampleRate, 3000.0f, 0.7f, knobDb (treble));
                toneLp.set (T::lowPass, sampleRate, 9500.0f, 0.6f);
                break;
            case Type::octaveFuzz:
                preHp.set (T::highPass, osRate, 120.0f, 0.7f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 1200.0f, 9000.0f), 0.7f);
                toneLp2.set (T::lowPass, sampleRate, expMap (tone, 2500.0f, 14000.0f), 0.7f);
                break;
            case Type::gatedFuzz:
                preHp.set (T::highPass, osRate, 60.0f, 0.7f);
                toneLp.set (T::lowPass, sampleRate, expMap (tone, 900.0f, 7000.0f), 0.7f);
                toneLp2.set (T::lowPass, sampleRate, expMap (tone, 2000.0f, 12000.0f), 0.7f);
                break;
            default: break;
        }
    }

    void resetFilters() override
    {
        preHp.reset(); preEmph.reset(); stageHp.reset(); antiFizz.reset();
        toneLp.reset(); toneLp2.reset(); toneHp.reset(); post1.reset(); post2.reset(); post3.reset();
        filtersDirty = true;
    }

private:
    Type type = Type::classic;
    float tone = 0.5f, bass = 5.0f, mid = 5.0f, treble = 5.0f, starve = 0.4f;
    bool filtersDirty = true;
    Biquad preHp, preEmph, stageHp, antiFizz, toneLp, toneLp2, toneHp, post1, post2, post3;
};
} // namespace timbre
