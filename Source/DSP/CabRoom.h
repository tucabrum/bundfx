#pragma once

#include <juce_dsp/juce_dsp.h>
#include "Filters.h"

namespace timbre
{
/** Onde estao os microfones do gabinete e a sala em volta.
    A posicao padrao (mic dinamico a 30% do centro, 2,5 cm da tela, sem mic 2 e sem sala) e a
    referencia: com ela o IR sai identico ao gabinete original. */
struct MicSetup
{
    enum MicType { dynamic = 0, condenser, ribbon };
    enum RoomSize { small = 0, medium, large };

    float pos = 30.0f;      // 0 = centro do cone (cap), 100 = borda do cone (%)
    float distCm = 2.5f;    // distancia da tela
    int type = dynamic;
    bool mic2 = false;
    float pos2 = 70.0f, dist2Cm = 8.0f;
    int type2 = ribbon;
    float mic2Db = -3.0f;
    float room = 0.0f;      // 0..100 %: quanto do par de mics de sala entra
    int roomSize = medium;

    bool operator== (const MicSetup& o) const
    {
        return pos == o.pos && distCm == o.distCm && type == o.type && mic2 == o.mic2 && pos2 == o.pos2
            && dist2Cm == o.dist2Cm && type2 == o.type2 && mic2Db == o.mic2Db && room == o.room && roomSize == o.roomSize;
    }
    bool operator!= (const MicSetup& o) const { return ! (*this == o); }

    /** Medidas da sala (m): largura, altura, profundidade; e distancia do par de mics de sala ate o gabinete. */
    static void roomGeometry (int size, float& w, float& h, float& d, float& micDist, float& rt60)
    {
        switch (size)
        {
            case small:  w = 3.2f;  h = 2.5f; d = 3.6f;  micDist = 1.2f; rt60 = 0.30f; break;
            case large:  w = 12.0f; h = 5.5f; d = 14.0f; micDist = 4.5f; rt60 = 1.10f; break;
            default:     w = 6.0f;  h = 3.2f; d = 7.0f;  micDist = 2.5f; rt60 = 0.55f; break;
        }
    }
};

namespace cabroom
{
    constexpr float kSpeedOfSound = 343.0f;

    inline float offAxisDb (float pos)   { return -10.0f * std::pow (juce::jlimit (0.0f, 100.0f, pos) / 100.0f, 1.6f); }
    inline float capPeakDb (float pos)   { const float e = 1.0f - juce::jlimit (0.0f, 100.0f, pos) / 100.0f; return 3.5f * e * e; }
    inline float proximityDb (float cm, int type)
    {
        const float k = type == MicSetup::condenser ? 0.35f : (type == MicSetup::ribbon ? 1.4f : 1.0f);
        return k * 7.0f * std::exp (-juce::jmax (0.0f, cm) / 3.5f);
    }
    /** Nivel pela distancia (a fonte tem ~5 cm de "tamanho": nao vai a infinito colado na tela). */
    inline float distanceGain (float cm) { return std::pow ((2.5f + 5.0f) / (juce::jmax (0.0f, cm) + 5.0f), 0.6f); }

    /** Filtra um IR como se ele fosse captado por um mic em (pos, dist, tipo), relativo a referencia. */
    inline void applyMic (float* d, int len, double sr, float pos, float distCm, int type)
    {
        using T = Biquad::Type;
        std::vector<Biquad> chain;
        auto add = [&] (T t, float f, float q, float g = 0.0f) { if (t != T::peak && t != T::lowShelf && t != T::highShelf) { Biquad b; b.set (t, sr, f, q, g); chain.push_back (b); return; }
                                                                  if (std::abs (g) < 0.01f) return; Biquad b; b.set (t, sr, f, q, g); chain.push_back (b); };
        const MicSetup ref;
        add (T::highShelf, 3000.0f, 0.7f, offAxisDb (pos) - offAxisDb (ref.pos));
        add (T::peak, 4500.0f, 1.2f, capPeakDb (pos) - capPeakDb (ref.pos));
        add (T::lowShelf, 160.0f, 0.7f, proximityDb (distCm, type) - proximityDb (ref.distCm, MicSetup::dynamic));
        add (T::highShelf, 7000.0f, 0.7f, -0.12f * (distCm - ref.distCm));
        if (type == MicSetup::condenser)
        {
            add (T::highShelf, 4000.0f, 0.7f, 3.0f);   // mais aberto e estendido
            add (T::peak, 5000.0f, 1.2f, -1.0f);       // sem o "bico" de presenca do dinamico
        }
        else if (type == MicSetup::ribbon)
        {
            add (T::highShelf, 3500.0f, 0.6f, -6.5f);
            add (T::peak, 1500.0f, 0.8f, 1.0f);
        }
        for (auto& b : chain)
            for (int i = 0; i < len; ++i) d[i] = b.process (d[i], 0);
        juce::FloatVectorOperations::multiply (d, distanceGain (distCm), len);
    }

    /** Soma src em dst atrasado de delaySamples (fracionario, interpolacao linear). */
    inline void addDelayed (float* dst, int dstLen, const float* src, int srcLen, double delaySamples, float gain)
    {
        const int i0 = (int) std::floor (delaySamples);
        const float frac = (float) (delaySamples - i0);
        for (int i = 0; i < srcLen; ++i)
        {
            const int j = i + i0;
            if (j >= 0 && j < dstLen) dst[j] += gain * (1.0f - frac) * src[i];
            if (j + 1 >= 0 && j + 1 < dstLen) dst[j + 1] += gain * frac * src[i];
        }
    }

    /** Convolucao linear por FFT (a e b curtos o bastante para caber em 2^19). */
    inline std::vector<float> fftConvolve (const float* a, int na, const float* b, int nb)
    {
        const int outLen = na + nb - 1;
        int order = 1;
        while ((1 << order) < outLen) ++order;
        const int size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> fa ((size_t) size * 2, 0.0f), fb ((size_t) size * 2, 0.0f);
        std::copy (a, a + na, fa.begin());
        std::copy (b, b + nb, fb.begin());
        fft.performRealOnlyForwardTransform (fa.data(), true);
        fft.performRealOnlyForwardTransform (fb.data(), true);
        for (int k = 0; k < size; ++k)
        {
            const float re = fa[(size_t) 2 * k] * fb[(size_t) 2 * k] - fa[(size_t) 2 * k + 1] * fb[(size_t) 2 * k + 1];
            const float im = fa[(size_t) 2 * k] * fb[(size_t) 2 * k + 1] + fa[(size_t) 2 * k + 1] * fb[(size_t) 2 * k];
            fa[(size_t) 2 * k] = re; fa[(size_t) 2 * k + 1] = im;
        }
        fft.performRealOnlyInverseTransform (fa.data());
        fa.resize ((size_t) outLen);
        return fa;
    }

    /** Resposta da sala para um mic de sala (fonte imagem ate 2a ordem + cauda difusa). */
    inline std::vector<float> roomResponse (double sr, int size, bool rightMic, float& directDelaySamples)
    {
        float w, h, dpt, micDist, rt60;
        MicSetup::roomGeometry (size, w, h, dpt, micDist, rt60);
        // gabinete no chao, encostado (40 cm) na parede do fundo, no meio da largura
        const float sx = w * 0.5f, sy = 0.35f, sz = 0.4f;
        const float mx = sx + (rightMic ? 0.6f : -0.6f) * (size == MicSetup::small ? 0.6f : 1.0f);
        const float my = 1.5f, mz = sz + micDist;
        const int len = (int) (sr * (rt60 * 1.1f + 0.05f));
        std::vector<float> r ((size_t) len, 0.0f);

        const float beta = 0.72f;   // reflexao das paredes
        const float direct = std::sqrt ((mx - sx) * (mx - sx) + (my - sy) * (my - sy) + (mz - sz) * (mz - sz));
        directDelaySamples = (float) (direct / kSpeedOfSound * sr);
        for (int nx = -2; nx <= 2; ++nx)
        for (int px = 0; px <= 1; ++px)
        for (int ny = -2; ny <= 2; ++ny)
        for (int py = 0; py <= 1; ++py)
        for (int nz = -2; nz <= 2; ++nz)
        for (int pz = 0; pz <= 1; ++pz)
        {
            const int order = std::abs (nx - px) + std::abs (nx) + std::abs (ny - py) + std::abs (ny) + std::abs (nz - pz) + std::abs (nz);
            if (order > 3) continue;
            const float ix = (1 - 2 * px) * sx + 2.0f * nx * w;
            const float iy = (1 - 2 * py) * sy + 2.0f * ny * h;
            const float iz = (1 - 2 * pz) * sz + 2.0f * nz * dpt;
            const float dist = std::sqrt ((ix - mx) * (ix - mx) + (iy - my) * (iy - my) + (iz - mz) * (iz - mz));
            const double delay = dist / kSpeedOfSound * sr;
            const float g = std::pow (beta, (float) order) * direct / dist;
            const float one = 1.0f;
            addDelayed (r.data(), len, &one, 1, delay, g);
        }

        // cauda difusa: ruido com decaimento de RT60, escurecendo com o tempo
        juce::Random rng (rightMic ? 77 : 33);
        const double t0 = 2.0 * std::sqrt (w * w + h * h) / kSpeedOfSound * sr * 0.5;   // ~ inicio das reflexoes tardias
        const float decay = std::log (1000.0f) / (rt60 * (float) sr);
        float lp = 0.0f;
        const float tailGain = 0.18f * (size == MicSetup::large ? 0.8f : 1.0f);
        for (int i = (int) t0; i < len; ++i)
        {
            const float t = (float) (i - t0);
            const float fadeIn = juce::jmin (1.0f, t / (0.01f * (float) sr));
            const float coeff = juce::jlimit (0.2f, 0.9f, 0.35f + t / (float) sr * 0.8f);   // mais escuro no fim
            lp += (1.0f - coeff) * ((rng.nextFloat() * 2.0f - 1.0f) - lp);
            r[(size_t) i] += tailGain * fadeIn * std::exp (-decay * t) * lp;
        }
        return r;
    }

    inline double energy (const float* d, int n) { double e = 0; for (int i = 0; i < n; ++i) e += (double) d[i] * d[i]; return e; }

    /** Monta o IR final (2 canais) a partir do IR do gabinete ja normalizado. */
    inline juce::AudioBuffer<float> build (const juce::AudioBuffer<float>& base, double sr, const MicSetup& s)
    {
        const int baseLen = base.getNumSamples();
        const float* b = base.getReadPointer (0);

        // atrasos de ida ate cada mic proximo (o mais perto fica em zero)
        const double d1 = s.distCm / 100.0 / kSpeedOfSound * sr;
        const double d2 = s.mic2 ? s.dist2Cm / 100.0 / kSpeedOfSound * sr : d1;
        const double dmin = juce::jmin (d1, d2);

        std::vector<float> m1 (b, b + baseLen);
        applyMic (m1.data(), baseLen, sr, s.pos, s.distCm, s.type);
        std::vector<float> m2;
        if (s.mic2)
        {
            m2.assign (b, b + baseLen);
            applyMic (m2.data(), baseLen, sr, s.pos2, s.dist2Cm, s.type2);
        }

        std::vector<float> roomL, roomR;
        float roomDelay = 0.0f;
        if (s.room > 0.05f)
        {
            // mics de sala: condensadores longe, entao menos agudo direto
            std::vector<float> dark (b, b + baseLen);
            Biquad lp; lp.set (Biquad::Type::lowPass, sr, 6500.0f, 0.6f);
            for (auto& x : dark) x = lp.process (x, 0);
            float dl = 0, dr = 0;
            const auto rl = roomResponse (sr, s.roomSize, false, dl);
            const auto rr = roomResponse (sr, s.roomSize, true, dr);
            roomL = fftConvolve (dark.data(), baseLen, rl.data(), (int) rl.size());
            roomR = fftConvolve (dark.data(), baseLen, rr.data(), (int) rr.size());
            roomDelay = juce::jmin (dl, dr);

            // nivel: 100% = sala com a mesma energia do mic proximo
            const double target = energy (m1.data(), baseLen) * std::pow (s.room / 100.0, 1.6);
            const double have = 0.5 * (energy (roomL.data(), (int) roomL.size()) + energy (roomR.data(), (int) roomR.size()));
            const float g = have > 1e-12 ? (float) std::sqrt (target / have) : 0.0f;
            for (auto& x : roomL) x *= g;
            for (auto& x : roomR) x *= g;
        }

        const int closeLen = baseLen + (int) std::ceil (juce::jmax (d1, d2) - dmin) + 2;
        const int roomLen = roomL.empty() ? 0 : (int) roomL.size() + (int) roomDelay + 2;
        const bool exact = ! s.mic2 && roomL.empty();
        const int len = exact ? baseLen : juce::jmax (closeLen, roomLen);

        juce::AudioBuffer<float> out (2, len);
        out.clear();
        for (int c = 0; c < 2; ++c)
        {
            float* o = out.getWritePointer (c);
            if (exact) std::copy (m1.begin(), m1.end(), o);
            else addDelayed (o, len, m1.data(), baseLen, d1 - dmin, 1.0f);
            if (s.mic2) addDelayed (o, len, m2.data(), baseLen, d2 - dmin, juce::Decibels::decibelsToGain (s.mic2Db));
            if (! roomL.empty())
            {
                const auto& rm = c == 0 ? roomL : roomR;
                // o atraso direto ate a sala ja esta dentro da resposta; tira so o atraso do mic proximo
                addDelayed (o, len, rm.data(), (int) rm.size(), -dmin, 1.0f);
            }
        }

        if (exact) return out;   // posicao de referencia: o IR original, sem mexer

        // fim suave
        const int fade = juce::jmin (len / 8, (int) (0.02 * sr));
        for (int c = 0; c < 2; ++c)
        {
            float* o = out.getWritePointer (c);
            for (int i = 0; i < fade; ++i)
                o[len - fade + i] *= 0.5f * (1.0f + std::cos (juce::MathConstants<float>::pi * (float) i / (float) fade));
        }
        return out;
    }
} // namespace cabroom
} // namespace timbre
