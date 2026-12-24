#pragma once

#include <cmath>
#include <array>
#include <algorithm>

namespace timbre
{
constexpr float kPi = 3.14159265358979323846f;

//==============================================================================
/** Biquad RBJ (Audio EQ Cookbook) em forma transposta direta II, ate 2 canais. */
class Biquad
{
public:
    enum class Type { lowPass, highPass, bandPass, peak, lowShelf, highShelf, notch };

    void set (Type type, double sampleRate, float freq, float q, float gainDb = 0.0f) noexcept
    {
        freq = std::clamp (freq, 10.0f, (float) (sampleRate * 0.49));
        const double w0 = 2.0 * 3.14159265358979323846 * freq / sampleRate;
        const double cw = std::cos (w0), sw = std::sin (w0);
        const double alpha = sw / (2.0 * q);
        const double A = std::pow (10.0, gainDb / 40.0);

        double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;

        switch (type)
        {
            case Type::lowPass:
                b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2;
                a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
            case Type::highPass:
                b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
                a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
            case Type::bandPass:
                b0 = alpha; b1 = 0; b2 = -alpha;
                a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
            case Type::notch:
                b0 = 1; b1 = -2 * cw; b2 = 1;
                a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
            case Type::peak:
                b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
                a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A; break;
            case Type::lowShelf:
            {
                const double sq = 2 * std::sqrt (A) * alpha;
                b0 = A * ((A + 1) - (A - 1) * cw + sq);
                b1 = 2 * A * ((A - 1) - (A + 1) * cw);
                b2 = A * ((A + 1) - (A - 1) * cw - sq);
                a0 = (A + 1) + (A - 1) * cw + sq;
                a1 = -2 * ((A - 1) + (A + 1) * cw);
                a2 = (A + 1) + (A - 1) * cw - sq;
                break;
            }
            case Type::highShelf:
            {
                const double sq = 2 * std::sqrt (A) * alpha;
                b0 = A * ((A + 1) + (A - 1) * cw + sq);
                b1 = -2 * A * ((A - 1) + (A + 1) * cw);
                b2 = A * ((A + 1) + (A - 1) * cw - sq);
                a0 = (A + 1) - (A - 1) * cw + sq;
                a1 = 2 * ((A - 1) - (A + 1) * cw);
                a2 = (A + 1) - (A - 1) * cw - sq;
                break;
            }
        }

        c0 = (float) (b0 / a0); c1 = (float) (b1 / a0); c2 = (float) (b2 / a0);
        d1 = (float) (a1 / a0); d2 = (float) (a2 / a0);
    }

    inline float process (float x, int ch) noexcept
    {
        auto& s = state[(size_t) ch];
        const float y = c0 * x + s[0];
        s[0] = c1 * x - d1 * y + s[1];
        s[1] = c2 * x - d2 * y;
        return y;
    }

    void reset() noexcept { for (auto& s : state) s = { 0.0f, 0.0f }; }

    /** Ganho (dB) do filtro na frequencia dada: usado para desenhar curvas de EQ. */
    double magnitudeDb (double freq, double sampleRate) const noexcept
    {
        const double w = 2.0 * 3.14159265358979323846 * freq / sampleRate;
        const double cr = std::cos (w), ci = -std::sin (w), c2r = std::cos (2 * w), c2i = -std::sin (2 * w);
        const double nr = c0 + c1 * cr + c2 * c2r, ni = c1 * ci + c2 * c2i;
        const double dr = 1.0 + d1 * cr + d2 * c2r, di = d1 * ci + d2 * c2i;
        return 10.0 * std::log10 ((nr * nr + ni * ni) / (dr * dr + di * di) + 1e-30);
    }

private:
    float c0 = 1, c1 = 0, c2 = 0, d1 = 0, d2 = 0;
    std::array<std::array<float, 2>, 2> state {};
};

//==============================================================================
/** Filtro de um polo (passa-baixa / passa-alta), ate 2 canais. */
class OnePole
{
public:
    void setLowPass (double sampleRate, float freq) noexcept
    {
        a = std::exp (-2.0f * kPi * std::clamp (freq, 1.0f, (float) (sampleRate * 0.49)) / (float) sampleRate);
    }

    inline float lowPass (float x, int ch) noexcept
    {
        auto& z = state[(size_t) ch];
        z = x + a * (z - x);
        return z;
    }

    inline float highPass (float x, int ch) noexcept { return x - lowPass (x, ch); }

    void reset() noexcept { state = { 0.0f, 0.0f }; }

private:
    float a = 0.0f;
    std::array<float, 2> state {};
};

//==============================================================================
/** Remove offset DC gerado pela saturacao assimetrica. */
class DCBlocker
{
public:
    void prepare (double sampleRate) noexcept { r = 1.0f - (2.0f * kPi * 12.0f / (float) sampleRate); }

    inline float process (float x, int ch) noexcept
    {
        const float y = x - xm[(size_t) ch] + r * ym[(size_t) ch];
        xm[(size_t) ch] = x;
        ym[(size_t) ch] = y;
        return y;
    }

    void reset() noexcept { xm = { 0, 0 }; ym = { 0, 0 }; }

private:
    float r = 0.999f;
    std::array<float, 2> xm {}, ym {};
};

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept  { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

/** Interpola uma tabela medida nos pontos 0, 2.5, 5, 7.5 e 10 de um knob. */
inline float knobTable (const float (&t)[5], float knob0to10) noexcept
{
    const float pos = std::clamp (knob0to10, 0.0f, 10.0f) / 2.5f;
    const int i = std::min (3, (int) pos);
    const float f = pos - (float) i;
    return t[i] + f * (t[i + 1] - t[i]);
}
inline float knobTable (const std::array<float, 5>& t, float knob0to10) noexcept
{
    const float pos = std::clamp (knob0to10, 0.0f, 10.0f) / 2.5f;
    const int i = std::min (3, (int) pos);
    const float f = pos - (float) i;
    return t[(size_t) i] + f * (t[(size_t) i + 1] - t[(size_t) i]);
}

/** Mapeia 0..1 exponencialmente entre lo e hi (bom para frequencias). */
inline float expMap (float norm, float lo, float hi) noexcept { return lo * std::pow (hi / lo, std::clamp (norm, 0.0f, 1.0f)); }

} // namespace timbre
