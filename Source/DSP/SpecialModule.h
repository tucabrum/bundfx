#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cstdint>
#include "Filters.h"

namespace timbre
{
/** Bloco Special: efeitos que mexem no envelope e no "jeito" de cada nota.
      Slow Gear    - cada palhetada zera o volume e ele sobe em Rise (swell de violino, sem o ataque).
      Defretter    - guitarra fretless: ataque amaciado, um filtro ressonante que abre depois de cada
                     nota (o "uaa" do fretless) e a nota chegando um pouco de baixo (Glide).
      Lo-fi / Tape - fita gasta: wow (afinacao oscilando devagar) e flutter (rapido), banda estreita,
                     saturacao e chiado.
    Slow Gear e Defretter detectam cada nota nova (envelope rapido subindo bem acima do lento),
    entao entram antes da distorcao, como os pedais. */
class SpecialModule
{
public:
    enum class Mode { slowGear = 0, defretter, tape };

    static const juce::StringArray& modeNames()
    {
        static const juce::StringArray n { "Slow Gear", "Defretter", "Lo-fi / Tape" };
        return n;
    }

    struct Settings
    {
        int mode = 0;
        float sens = 5.0f, riseMs = 300.0f;                       // Slow Gear (Sens tambem no Defretter)
        float attack = 5.0f, tone = 5.0f, glide = 3.0f;           // Defretter
        float wow = 4.0f, flutter = 3.0f, age = 5.0f, noise = 0.0f, mixPct = 100.0f;   // Tape
        float levelDb = 0.0f;
    };

    void prepare (double sr, int /*maxBlock*/)
    {
        sampleRate = sr;
        auto coeff = [sr] (double secs) { return (float) std::exp (-1.0 / (secs * sr)); };
        fastAtt = coeff (0.0005); fastRel = coeff (0.020);
        slowAtt = coeff (0.040);  slowRel = coeff (0.300);
        gainSmooth = coeff (0.0003);
        lookahead = (int) std::ceil (0.0015 * sr);
        int len = 1;
        while (len < (int) (sr * 0.02)) len <<= 1;
        lineLen = len; lineMask = len - 1;
        for (auto& l : line) l.assign ((size_t) len, 0.0f);
        level.reset (sr, 0.03);
        mix.reset (sr, 0.03);
        tapeBase.reset (sr, 0.2);
        noiseLp.setLowPass (sr, 6000.0f);
        reset();
        applySettings();
    }

    void reset()
    {
        fast = slow = 0.0f;
        holdoff = 0;
        swellPos = 1.0f; gainOut = 1.0f;
        sweepPos = 1.0f; glidePos = 1.0f;
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        writePos = 0;
        defDelay = defBase(); oldDelay = defDelay; xfade = 0.0f;
        for (auto& s : ic1) s = 0.0f;
        for (auto& s : ic2) s = 0.0f;
        hp.reset(); lp.reset(); noiseLp.reset();
        wowPhase1 = wowPhase2 = flutPhase1 = flutPhase2 = 0.0;
        tapeBase.setCurrentAndTargetValue (tapeBaseTarget());
    }

    void setParameters (const Settings& s)
    {
        const bool modeChanged = s.mode != st.mode;
        st = s;
        st.mode = juce::jlimit (0, 2, s.mode);
        if (modeChanged) reset();
        applySettings();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        if (numCh == 0) return;
        switch ((Mode) st.mode)
        {
            case Mode::slowGear:  processSlowGear (buffer, n, numCh); break;
            case Mode::defretter: processDefretter (buffer, n, numCh); break;
            case Mode::tape:      processTape (buffer, n, numCh); break;
        }
    }

    /** Latencia aproximada do modo (ms): so do sinal com efeito. */
    float latencyMs() const noexcept
    {
        if (st.mode == (int) Mode::slowGear) return 1.5f;
        if (st.mode == (int) Mode::defretter) return 2.0f;
        if (st.mode == (int) Mode::tape) return (float) (tapeBaseTarget() / sampleRate * 1000.0);
        return 0.0f;
    }

private:
    //--------------------------------------------------------------------------
    void applySettings()
    {
        threshold = dbToGain (-30.0f - 3.0f * juce::jlimit (0.0f, 10.0f, st.sens));   // Sens 10 = -60 dB
        riseStep = 1.0f / (float) std::max (1.0, st.riseMs * 0.001 * sampleRate);
        attackStep = 1.0f / (float) std::max (1.0, (0.005 + 0.012 * juce::jlimit (0.0f, 10.0f, st.attack)) * sampleRate);
        sweepStep = 1.0f / (float) (0.28 * sampleRate);
        glideStep = 1.0f / (float) (0.15 * sampleRate);
        glideCents = 6.0f * juce::jlimit (0.0f, 10.0f, st.glide);
        filterDepth = juce::jlimit (0.0f, 1.0f, st.tone / 10.0f);
        filterQ = 2.5f + 3.0f * filterDepth;

        const float age = juce::jlimit (0.0f, 1.0f, st.age / 10.0f);
        hp.setLowPass (sampleRate, 30.0f + 170.0f * age);
        lp.set (Biquad::Type::lowPass, sampleRate, 14000.0f * std::pow (0.2f, age), 0.6f);
        drive = dbToGain (6.0f * age);
        noiseGain = std::pow (juce::jlimit (0.0f, 1.0f, st.noise / 10.0f), 2.0f) * dbToGain (-40.0f);
        wowDepth = (float) (juce::jlimit (0.0f, 10.0f, st.wow) / 10.0f * 0.0018 * sampleRate);
        flutDepth = (float) (juce::jlimit (0.0f, 10.0f, st.flutter) / 10.0f * 0.00015 * sampleRate);
        tapeBase.setTargetValue (tapeBaseTarget());

        level.setTargetValue (dbToGain (st.levelDb));
        mix.setTargetValue (st.mode == (int) Mode::tape ? juce::jlimit (0.0f, 1.0f, st.mixPct / 100.0f) : 1.0f);
    }

    double tapeBaseTarget() const noexcept { return 0.0003 * sampleRate + wowDepth + flutDepth + 2.0; }
    float defBase() const noexcept { return (float) (0.002 * sampleRate); }

    /** Nota nova: envelope rapido acima do limiar e bem acima do lento (com 60 ms de espera). */
    bool detectOnset (float x) noexcept
    {
        const float a = std::abs (x);
        fast = a + (a > fast ? fastAtt : fastRel) * (fast - a);
        slow = a + (a > slow ? slowAtt : slowRel) * (slow - a);
        if (holdoff > 0) { --holdoff; return false; }
        if (fast > threshold && fast > 1.8f * slow + 1.0e-6f)
        {
            holdoff = (int) (0.06 * sampleRate);
            return true;
        }
        return false;
    }

    static float smoothstep (float p) noexcept { p = juce::jlimit (0.0f, 1.0f, p); return p * p * (3.0f - 2.0f * p); }

    float monoIn (const juce::AudioBuffer<float>& b, int numCh, int i) const noexcept
    {
        return numCh > 1 ? 0.5f * (b.getSample (0, i) + b.getSample (1, i)) : b.getSample (0, i);
    }

    //--------------------------------------------------------------------------
    void processSlowGear (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        // o audio sai 1,5 ms atrasado: o volume ja esta zerado quando a palhetada chega (sem "clique" de ataque)
        for (int i = 0; i < n; ++i)
        {
            const float in0 = b.getSample (0, i), in1 = numCh > 1 ? b.getSample (1, i) : in0;
            line[0][(size_t) writePos] = in0;
            line[1][(size_t) writePos] = in1;
            if (detectOnset (numCh > 1 ? 0.5f * (in0 + in1) : in0)) swellPos = 0.0f;
            else if (fast < 0.5f * threshold) swellPos = 0.0f;   // silencio: a proxima nota ja nasce calada
            swellPos = std::min (1.0f, swellPos + riseStep);
            const float target = smoothstep (swellPos);
            gainOut = target + gainSmooth * (gainOut - target);   // cai em ~0,3 ms, sobe com a rampa
            const float g = gainOut * level.getNextValue();
            const int rp = (writePos - lookahead) & lineMask;
            for (int c = 0; c < numCh; ++c) b.setSample (c, i, line[(size_t) c][(size_t) rp] * g);
            writePos = (writePos + 1) & lineMask;
        }
    }

    void processDefretter (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        const float fLo = 350.0f, ratio = 3200.0f / fLo;
        for (int i = 0; i < n; ++i)
        {
            const float in0 = b.getSample (0, i), in1 = numCh > 1 ? b.getSample (1, i) : in0;
            line[0][(size_t) writePos] = in0;
            line[1][(size_t) writePos] = in1;

            if (detectOnset (numCh > 1 ? 0.5f * (in0 + in1) : in0))
            {
                swellPos = 0.0f; sweepPos = 0.0f; glidePos = 0.0f;
                // volta a leitura para o atraso base: cruza 4 ms da leitura antiga (parada) para a nova
                oldDelay = defDelay; defDelay = defBase(); xfade = 1.0f;
            }
            swellPos = std::min (1.0f, swellPos + attackStep);
            sweepPos = std::min (1.0f, sweepPos + sweepStep);
            // deslize de afinacao: a nota comeca glideCents abaixo e chega em 150 ms
            if (glidePos < 1.0f)
            {
                glidePos = std::min (1.0f, glidePos + glideStep);
                const float cents = glideCents * (1.0f - glidePos) * (1.0f - glidePos);
                defDelay += 1.0f - std::exp2 (-cents / 1200.0f);   // leitura mais lenta = nota mais grave
                defDelay = std::min (defDelay, (float) (lineLen - 8));
            }
            const float target = 0.15f + 0.85f * smoothstep (swellPos);
            gainOut = target + gainSmooth * (gainOut - target);

            // filtro ressonante que abre depois da nota (TPT state-variable)
            const float sw = 1.0f - (1.0f - sweepPos) * (1.0f - sweepPos);
            const float fc = fLo * std::pow (ratio, sw);
            const float g = std::tan (juce::MathConstants<float>::pi * std::min (fc, (float) sampleRate * 0.45f) / (float) sampleRate);
            const float k = 1.0f / filterQ;
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float bloom = filterDepth * 1.6f * (0.4f + 0.6f * (1.0f - sweepPos * 0.5f));

            const float xf = xfade;
            if (xfade > 0.0f) xfade = std::max (0.0f, xfade - 1.0f / (float) (0.004 * sampleRate));
            const float lvl = level.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float x = readLine (c, defDelay);
                if (xf > 0.0f) x = x * (1.0f - xf) + readLine (c, oldDelay) * xf;
                x *= gainOut;
                const float v3 = x - ic2[(size_t) c];
                const float v1 = a1 * ic1[(size_t) c] + a2 * v3;
                const float v2 = ic2[(size_t) c] + a2 * ic1[(size_t) c] + a3 * v3;
                ic1[(size_t) c] = 2.0f * v1 - ic1[(size_t) c];
                ic2[(size_t) c] = 2.0f * v2 - ic2[(size_t) c];
                const float bp = k * v1;   // pico = 1
                b.setSample (c, i, (x * (1.0f - 0.3f * filterDepth) + bloom * bp) * lvl);
            }
            writePos = (writePos + 1) & lineMask;
        }
    }

    void processTape (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        const double tau = juce::MathConstants<double>::twoPi / sampleRate;
        for (int i = 0; i < n; ++i)
        {
            const float in0 = b.getSample (0, i), in1 = numCh > 1 ? b.getSample (1, i) : in0;
            line[0][(size_t) writePos] = in0;
            line[1][(size_t) writePos] = in1;

            // wow: duas ondas lentas fora de fase (soa irregular); flutter: duas rapidas
            wowPhase1 += 0.55 * tau; wowPhase2 += 0.93 * tau; flutPhase1 += 7.3 * tau; flutPhase2 += 11.1 * tau;
            if (wowPhase1 > juce::MathConstants<double>::twoPi) wowPhase1 -= juce::MathConstants<double>::twoPi;
            if (wowPhase2 > juce::MathConstants<double>::twoPi) wowPhase2 -= juce::MathConstants<double>::twoPi;
            if (flutPhase1 > juce::MathConstants<double>::twoPi) flutPhase1 -= juce::MathConstants<double>::twoPi;
            if (flutPhase2 > juce::MathConstants<double>::twoPi) flutPhase2 -= juce::MathConstants<double>::twoPi;
            const float w = 0.7f * (float) std::sin (wowPhase1) + 0.3f * (float) std::sin (wowPhase2 + 1.3);
            const float f = 0.7f * (float) std::sin (flutPhase1) + 0.3f * (float) std::sin (flutPhase2 + 0.4);
            const float d = (float) tapeBase.getNextValue() + wowDepth * w + flutDepth * f;

            const float hiss = noiseGain > 0.0f ? noiseLp.lowPass (white(), 0) * noiseGain * 3.0f : 0.0f;
            const float m = mix.getNextValue(), lvl = level.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float x = readLine (c, d);
                x = hp.highPass (x, c);
                x = lp.process (x, c);
                x = std::tanh (x * drive) / drive;
                x += hiss;
                const float dry = c == 0 ? in0 : in1;
                b.setSample (c, i, (dry * (1.0f - m) + x * m) * lvl);
            }
            writePos = (writePos + 1) & lineMask;
        }
    }

    /** Leitura com interpolacao cubica (Hermite), delay em amostras (>= 2). */
    float readLine (int ch, float delay) const noexcept
    {
        float rp = (float) writePos - delay;
        while (rp < 0.0f) rp += (float) lineLen;
        const int i1 = (int) rp;
        const float t = rp - (float) i1;
        const auto& l = line[(size_t) ch];
        const float y0 = l[(size_t) ((i1 - 1) & lineMask)], y1 = l[(size_t) (i1 & lineMask)];
        const float y2 = l[(size_t) ((i1 + 1) & lineMask)], y3 = l[(size_t) ((i1 + 2) & lineMask)];
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    float white() noexcept
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng & 0xffffff) / (float) 0x800000 - 1.0f;
    }

    Settings st;
    double sampleRate = 48000.0;

    // deteccao de nota
    float fast = 0, slow = 0, fastAtt = 0, fastRel = 0, slowAtt = 0, slowRel = 0, threshold = 0.001f;
    int holdoff = 0, lookahead = 72;

    // Slow Gear / Defretter
    float swellPos = 1, gainOut = 1, gainSmooth = 0, riseStep = 0, attackStep = 0;
    float sweepPos = 1, sweepStep = 0, glidePos = 1, glideStep = 0, glideCents = 0, filterDepth = 0, filterQ = 3;
    float defDelay = 0, oldDelay = 0, xfade = 0;
    std::array<float, 2> ic1 {}, ic2 {};

    // linha de atraso (Defretter e Tape)
    std::array<std::vector<float>, 2> line;
    int lineLen = 1, lineMask = 0, writePos = 0;

    // Tape
    OnePole hp, noiseLp;
    Biquad lp;
    float drive = 1, noiseGain = 0, wowDepth = 0, flutDepth = 0;
    double wowPhase1 = 0, wowPhase2 = 0, flutPhase1 = 0, flutPhase2 = 0;
    uint32_t rng = 0x9e3779b9u;
    juce::SmoothedValue<double> tapeBase { 0.0 };

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> level { 1.0f };
    juce::SmoothedValue<float> mix { 1.0f };
};
} // namespace timbre
