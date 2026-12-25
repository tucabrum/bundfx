#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cstdint>
#include "Filters.h"
#include "PitchModule.h"

namespace timbre
{
/** Bloco Special: efeitos que mexem no envelope e no "jeito" de cada nota.
      Slow Gear    - cada palhetada zera o volume e ele sobe em Rise (swell de violino, sem o ataque).
      Defretter    - guitarra fretless: ataque amaciado, um filtro ressonante que abre depois de cada
                     nota (o "uaa" do fretless) e a nota chegando um pouco de baixo (Glide).
      Lo-fi / Tape - fita gasta: wow (afinacao oscilando devagar) e flutter (rapido), banda estreita,
                     saturacao e chiado.
      Acoustic     - captador magnetico soando como violao: ressonancia do corpo nos graves, medios
                     cavados, brilho de captador piezo e um pouco da "caixa" de madeira (combs curtos).
      Sitar        - o "jawari" da citara: a corda raspando na ponte gera um zumbido brilhante que
                     acompanha a nota (so os picos da onda, filtrados e ressoando numa linha curta).
      Freeze       - congela a nota: cada nota nova e gravada logo depois do ataque e fica soando
                     para sempre (graos sobrepostos em posicoes aleatorias), por baixo do que voce toca.
      Ring Mod     - multiplica a guitarra por um seno (a portadora): somas e diferencas de frequencia,
                     som de sino/metal. Fixed = portadora em Freq; Follow note = portadora na nota tocada
                     vezes Ratio (detector de nota do Harmonist), entao o resultado fica musical.
    Slow Gear e Defretter detectam cada nota nova (envelope rapido subindo bem acima do lento),
    entao entram antes da distorcao, como os pedais. */
class SpecialModule
{
public:
    enum class Mode { slowGear = 0, defretter, tape, acoustic, sitar, freeze, ringMod };

    static const juce::StringArray& modeNames()
    {
        static const juce::StringArray n { "Slow Gear", "Defretter", "Lo-fi / Tape", "Acoustic", "Sitar", "Freeze", "Ring Mod" };
        return n;
    }

    struct Settings
    {
        int mode = 0;
        float sens = 5.0f, riseMs = 300.0f;                       // Slow Gear (Sens tambem no Defretter)
        float attack = 5.0f, tone = 5.0f, glide = 3.0f;           // Defretter
        float wow = 4.0f, flutter = 3.0f, age = 5.0f, noise = 0.0f, mixPct = 100.0f;   // Tape
        float body = 5.0f, buzz = 6.0f;                            // Acoustic, Sitar
        float ringFreq = 330.0f, ringRatio = 1.5f;                 // Ring Mod
        bool ringFollow = false;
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
        for (int k = 0; k < 3; ++k) combs[(size_t) k].assign ((size_t) juce::nextPowerOfTwo ((int) (0.006 * sr) + 4), 0.0f);
        sitarLine.assign ((size_t) juce::nextPowerOfTwo ((int) (0.004 * sr) + 4), 0.0f);
        capLen = (int) (0.30 * sr);
        grainLen = (int) (0.12 * sr);
        for (auto& v : voices) v.buf.assign ((size_t) capLen, 0.0f);
        tracker.prepare (sr);
        grainWin.resize ((size_t) grainLen);
        for (int j = 0; j < grainLen; ++j)
        {
            const float s = std::sin (juce::MathConstants<float>::pi * (float) j / (float) grainLen);
            grainWin[(size_t) j] = s * s;
        }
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
        for (auto& c : combs) std::fill (c.begin(), c.end(), 0.0f);
        combPos = 0; combLp = {}; boxHp.reset();
        for (auto* f : { &acHp, &acBody1, &acBody2, &acScoop, &acTop, &acAir, &szHp, &szBp }) f->reset();
        std::fill (sitarLine.begin(), sitarLine.end(), 0.0f);
        sitarPos = 0; buzzEnv = 0.0f; bloomPos = 1.0f;
        for (auto& v : voices)
        {
            std::fill (v.buf.begin(), v.buf.end(), 0.0f);
            v.gain = 0.0f; v.target = 0.0f; v.ready = false;
            for (auto& ch : v.grains)
                for (size_t g = 0; g < ch.size(); ++g) { ch[g].pos = (int) g * grainLen / 4; ch[g].start = 0; }
        }
        capturing = -1; capPos = 0; capDelay = 0; nextVoice = 0;
        tracker.reset(); ringPhase = 0.0; ringHz = st.ringFreq; ringLp.reset();
    }

    void setParameters (const Settings& s)
    {
        const bool modeChanged = s.mode != st.mode;
        st = s;
        st.mode = juce::jlimit (0, 6, s.mode);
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
            case Mode::acoustic:  processAcoustic (buffer, n, numCh); break;
            case Mode::sitar:     processSitar (buffer, n, numCh); break;
            case Mode::freeze:    processFreeze (buffer, n, numCh); break;
            case Mode::ringMod:   processRingMod (buffer, n, numCh); break;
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

    /** Frequencia atual da portadora do Ring Mod (Hz), para testes e para a tela. */
    float getRingHz() const noexcept { return ringHz; }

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

        // Acoustic: corpo (ressonancia de ar ~110 Hz e do tampo ~220 Hz), medios cavados, brilho de piezo
        const float body = juce::jlimit (0.0f, 1.0f, st.body / 10.0f), top = juce::jlimit (0.0f, 1.0f, st.tone / 10.0f);
        using T = Biquad::Type;
        acHp.set (T::highPass, sampleRate, 70.0f, 0.7f);
        acBody1.set (T::peak, sampleRate, 110.0f, 1.4f, 9.0f * body);
        acBody2.set (T::peak, sampleRate, 230.0f, 1.6f, 4.0f * body);
        acScoop.set (T::peak, sampleRate, 650.0f, 0.8f, -6.0f);
        acTop.set (T::highShelf, sampleRate, 2500.0f, 0.7f, 2.0f + 10.0f * top);
        acAir.set (T::peak, sampleRate, 7000.0f, 1.0f, 3.0f * top);
        combFb = 0.35f + 0.3f * body;
        boxHp.setLowPass (sampleRate, 250.0f);
        combMix = 0.25f * body;
        // Sitar: Buzz = quanto zumbido; Tone = onde ele soa (1,5 a 4 kHz)
        buzzAmt = juce::jlimit (0.0f, 1.0f, st.buzz / 10.0f);
        szHp.set (T::highPass, sampleRate, 700.0f, 0.7f);
        szBp.set (T::bandPass, sampleRate, expMap (top, 1500.0f, 4000.0f), 1.1f);
        bloomStep = 1.0f / (float) (0.08 * sampleRate);
        envAtt = std::exp (-1.0f / (0.001f * (float) sampleRate));
        envRel = std::exp (-1.0f / (0.15f * (float) sampleRate));
        // Freeze: Rise = tempo de troca de uma nota congelada para a outra
        fadeStep = 1.0f / (float) std::max (1.0, st.riseMs * 0.001 * sampleRate);
        // Ring Mod: Tone fecha o agudo aspero do produto; portadora desliza ~15 ms entre notas
        ringLp.set (T::lowPass, sampleRate, expMap (top, 1500.0f, 16000.0f), 0.7f);
        ringGlide = std::exp (-1.0f / (0.015f * (float) sampleRate));

        level.setTargetValue (dbToGain (st.levelDb));
        const bool usesMix = st.mode == (int) Mode::tape || st.mode == (int) Mode::acoustic || st.mode == (int) Mode::sitar
                          || st.mode == (int) Mode::freeze || st.mode == (int) Mode::ringMod;
        mix.setTargetValue (usesMix ? juce::jlimit (0.0f, 1.0f, st.mixPct / 100.0f) : 1.0f);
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

    void processAcoustic (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        // atrasos dos combs (a "caixa"): 1,7 / 2,9 / 4,3 ms
        const int d[3] = { (int) (0.0017 * sampleRate), (int) (0.0029 * sampleRate), (int) (0.0043 * sampleRate) };
        const float lpA = std::exp (-2.0f * juce::MathConstants<float>::pi * 2500.0f / (float) sampleRate);
        for (int i = 0; i < n; ++i)
        {
            const float m = mix.getNextValue(), lvl = level.getNextValue();
            // caixa de madeira: mono (o corpo e um so), somada igual nos dois lados; so acima de ~250 Hz
            // (nos graves os combs cancelariam a ressonancia do corpo)
            const float xin = boxHp.highPass (monoIn (b, numCh, i), 0);
            float box = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                auto& c = combs[(size_t) k];
                const int mask = (int) c.size() - 1;
                const float y = c[(size_t) ((combPos - d[k]) & mask)];
                combLp[(size_t) k] = y + lpA * (combLp[(size_t) k] - y);
                c[(size_t) combPos & (size_t) mask] = xin + combFb * combLp[(size_t) k];
                box += y;
            }
            combPos = (combPos + 1) & 0x7fffffff;
            for (int c = 0; c < numCh; ++c)
            {
                const float dry = b.getSample (c, i);
                float x = acHp.process (dry, c) + combMix * box;
                x = acBody1.process (x, c);
                x = acBody2.process (x, c);
                x = acScoop.process (x, c);
                x = acTop.process (x, c);
                x = acAir.process (x, c);
                b.setSample (c, i, (dry * (1.0f - m) + x * 0.62f * m) * lvl);
            }
        }
    }

    void processSitar (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        const int mask = (int) sitarLine.size() - 1;
        const int rd = (int) (0.0011 * sampleRate);
        for (int i = 0; i < n; ++i)
        {
            const float x = monoIn (b, numCh, i);
            const float a = std::abs (x);
            buzzEnv = a + (a > buzzEnv ? envAtt : envRel) * (buzzEnv - a);
            if (detectOnset (x)) bloomPos = 0.0f;
            bloomPos = std::min (1.0f, bloomPos + bloomStep);
            // o zumbido cresce logo depois da palhetada (a corda assenta na ponte) e segue a nota
            const float bloom = 0.35f + 0.65f * smoothstep (bloomPos);

            // so o que passa de 45% do envelope: os picos da onda raspando na ponte
            const float t = 0.45f * buzzEnv;
            float z = x - juce::jlimit (-t, t, x);
            z = szBp.process (szHp.process (z, 0), 0);
            // ressoa numa linha curta (1,1 ms): o timbre metalico da ponte
            const float fbk = sitarLine[(size_t) ((sitarPos - rd) & mask)];
            const float r = z + 0.55f * fbk;
            sitarLine[(size_t) sitarPos] = r;
            sitarPos = (sitarPos + 1) & mask;

            // normalizado pelo envelope: o zumbido tem o mesmo carater em notas fortes e fracas
            const float buzz = std::tanh (40.0f * r / (buzzEnv + 1.0e-4f)) * buzzEnv * 0.6f * buzzAmt * bloom;
            const float m = mix.getNextValue(), lvl = level.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                const float dry = b.getSample (c, i);
                const float wet = dry * (1.0f - 0.35f * buzzAmt) + buzz;
                b.setSample (c, i, (dry * (1.0f - m) + wet * m) * lvl);
            }
        }
    }

    void processFreeze (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        const float norm = 1.0f / std::sqrt (1.5f);   // 4 graos sen^2 sobrepostos e descorrelacionados
        for (int i = 0; i < n; ++i)
        {
            const float x = monoIn (b, numCh, i);
            if (detectOnset (x) && capturing < 0)
            {
                capturing = nextVoice; capPos = 0;
                capDelay = (int) (0.05 * sampleRate);   // pula o ataque: congela a parte que soa
            }
            if (capturing >= 0)
            {
                if (capDelay > 0) --capDelay;
                else
                {
                    voices[(size_t) capturing].buf[(size_t) capPos] = x;
                    if (++capPos >= capLen)
                    {
                        // nota gravada: ela entra e a anterior sai em Rise
                        for (size_t v = 0; v < voices.size(); ++v) voices[v].target = (int) v == capturing ? 1.0f : 0.0f;
                        voices[(size_t) capturing].ready = true;
                        for (auto& ch : voices[(size_t) capturing].grains)
                            for (auto& g : ch) g.start = randomStart();
                        nextVoice = 1 - capturing;
                        capturing = -1;
                    }
                }
            }

            float out[2] {};
            for (auto& v : voices)
            {
                if (! v.ready) continue;
                if (v.gain < v.target) v.gain = std::min (v.target, v.gain + fadeStep);
                else if (v.gain > v.target) v.gain = std::max (v.target, v.gain - fadeStep);
                if (v.gain <= 0.0f && v.target <= 0.0f) { v.ready = false; continue; }
                for (int c = 0; c < 2; ++c)
                {
                    float s = 0.0f;
                    for (auto& g : v.grains[(size_t) c])
                    {
                        s += v.buf[(size_t) (g.start + g.pos)] * grainWin[(size_t) g.pos];
                        if (++g.pos >= grainLen) { g.pos = 0; g.start = randomStart(); }
                    }
                    out[c] += s * norm * v.gain;
                }
            }
            const float m = mix.getNextValue(), lvl = level.getNextValue();
            for (int c = 0; c < numCh; ++c)
                b.setSample (c, i, (b.getSample (c, i) + m * out[numCh > 1 ? c : 0]) * lvl);
        }
    }

    void processRingMod (juce::AudioBuffer<float>& b, int n, int numCh)
    {
        const double twoPi = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < n; ++i)
        {
            float target = st.ringFreq;
            if (st.ringFollow)
            {
                tracker.push (monoIn (b, numCh, i));
                const float m = tracker.getMidi();
                // sem nota clara (pausa, acorde): segura a ultima portadora
                if (m > 0.0f) lastNoteHz = 440.0f * std::exp2 ((m - 69.0f) / 12.0f);
                target = juce::jlimit (20.0f, 8000.0f, lastNoteHz * st.ringRatio);
            }
            ringHz = target + ringGlide * (ringHz - target);
            ringPhase += twoPi * (double) ringHz / sampleRate;
            if (ringPhase > twoPi) ringPhase -= twoPi;
            // o produto tem metade da potencia do original: x1,41 deixa o volume parecido
            const float car = 1.41f * (float) std::sin (ringPhase);
            const float m = mix.getNextValue(), lvl = level.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                const float dry = b.getSample (c, i);
                const float wet = ringLp.process (dry * car, c);
                b.setSample (c, i, (dry * (1.0f - m) + wet * m) * lvl);
            }
        }
    }

    int randomStart() noexcept { return (int) ((rng = rng * 1664525u + 1013904223u) >> 8) % std::max (1, capLen - grainLen); }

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

    // Acoustic
    Biquad acHp, acBody1, acBody2, acScoop, acTop, acAir;
    std::array<std::vector<float>, 3> combs;
    std::array<float, 3> combLp {};
    int combPos = 0;
    OnePole boxHp;
    float combFb = 0.5f, combMix = 0.1f;

    // Sitar
    Biquad szHp, szBp;
    std::vector<float> sitarLine;
    int sitarPos = 0;
    float buzzAmt = 0.6f, buzzEnv = 0.0f, bloomPos = 1.0f, bloomStep = 0.0f, envAtt = 0.0f, envRel = 0.0f;

    // Freeze
    struct Grain { int pos = 0, start = 0; };
    struct Voice
    {
        std::vector<float> buf;
        std::array<std::array<Grain, 4>, 2> grains;
        float gain = 0.0f, target = 0.0f;
        bool ready = false;
    };
    std::array<Voice, 2> voices;
    std::vector<float> grainWin;
    int capLen = 1, grainLen = 1, capturing = -1, capPos = 0, capDelay = 0, nextVoice = 0;
    float fadeStep = 0.001f;

    // Ring Mod
    PitchTracker tracker;
    Biquad ringLp;
    double ringPhase = 0.0;
    float ringHz = 330.0f, ringGlide = 0.99f, lastNoteHz = 220.0f;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> level { 1.0f };
    juce::SmoothedValue<float> mix { 1.0f };
};
} // namespace timbre
