#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include "Filters.h"

namespace timbre
{
/** Modulacao com cinco modos:
    Chorus  - duas linhas de atraso curtas moduladas (L e R em quadratura): engrossa e abre o som em estereo.
    Phaser  - 4 filtros passa-tudo de 1a ordem varridos por LFO, com realimentacao: notches que "giram".
    Tremolo - variacao periodica de volume, de onda suave (valvulado) a quadrada (picotado).
    Flanger - atraso muito curto (0,3-6 ms) varrido, com realimentacao: o "jato" metalico.
    Vibrato - so o sinal com a altura oscilando (sem o seco), como um vibrato de amp/uni-vibe.

    Rotary  - caixa giratoria de orgao: corneta (agudos) e tambor (graves) girando com inercia
              (mudar o Rate acelera/freia devagar, como o slow/fast de verdade); Doppler + volume + brilho
              para dois microfones (L/R). Textura = saturacao do pre-amp valvulado.
    Uni-Vibe- 4 defasadores com frequencias diferentes, movidos por uma lampada/fotocelula (LFO
              assimetrico). Mix 50% = "chorus" do pedal; 100% = vibrato. Textura = o quanto "pulsa".
    Ensemble- tres vozes de chorus defasadas 120 graus + um tremor rapido (tri-chorus / dimension):
              largo e sem o "balanco" do chorus comum. Textura = atraso base.
    Harmonic- tremolo harmonico (amps "brownface"): graves e agudos sobem e descem em oposicao.
    Pattern - tremolo de padrao: 8 passos de semicolcheia (2 tempos); Rate = tempos por segundo
              (Tap no painel). Textura = suavidade das bordas.

    Knobs: Rate (Hz), Depth (0-10), Mix (%, so Chorus/Phaser/Flanger/Rotary/Vibe/Ensemble) e Textura (0-10), que muda conforme o modo:
    Chorus = atraso base (mais alto, mais "dobrado"); Phaser e Flanger = realimentacao;
    Tremolo = forma da onda; Vibrato = forma da onda (senoide -> triangular). */
class ModModule
{
public:
    enum class Mode { chorus = 0, phaser, tremolo, flanger, vibrato, rotary, univibe, ensemble, harmonic, pattern };
    static constexpr int kNumModes = 10, kNumPatterns = 6;

    void prepare (double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = newSampleRate;
        bufferSize = juce::nextPowerOfTwo ((int) (sampleRate * 0.06));
        mask = bufferSize - 1;
        for (auto& b : lines) b.assign ((size_t) bufferSize, 0.0f);
        for (auto* f : { &xoLp1, &xoLp2 }) f->set (Biquad::Type::lowPass, sampleRate, 800.0f, 0.7071f);
        for (auto* f : { &xoHp1, &xoHp2 }) f->set (Biquad::Type::highPass, sampleRate, 800.0f, 0.7071f);
        hornUp = coef (0.6); hornDown = coef (0.9); drumUp = coef (3.0); drumDown = coef (4.0);
        rateSm.reset (sampleRate, 0.1);
        depthSm.reset (sampleRate, 0.05);
        mixSm.reset (sampleRate, 0.05);
        textureSm.reset (sampleRate, 0.1);
        rateSm.setCurrentAndTargetValue (rateHz);
        depthSm.setCurrentAndTargetValue (depth);
        mixSm.setCurrentAndTargetValue (mix);
        textureSm.setCurrentAndTargetValue (texture);
        wetLp.set (Biquad::Type::lowPass, sampleRate, 6500.0f, 0.6f);
        reset();
    }

    void reset()
    {
        for (auto& b : lines) std::fill (b.begin(), b.end(), 0.0f);
        writePos = 0;
        lfoPhase = 0.0;
        for (auto& ch : apState) ch.fill (0.0f);
        phaserFb.fill (0.0f);
        for (auto& ch : vibeState) ch.fill (0.0f);
        flangerFb.fill (0.0f);
        wetLp.reset();
        for (auto* f : { &xoLp1, &xoLp2, &xoHp1, &xoHp2 }) f->reset();
        hornSpeed = rateHz; drumSpeed = rateHz * kDrumRatio;
        hornPhase = drumPhase = 0.0;
        hornTone.fill (0.0f);
        patternPos = 0.0; patternEnv = 1.0f;
    }

    void setParameters (int newMode, float newRateHz, float depth0to10, float mixPct, float texture0to10, int newPattern = 0)
    {
        mode = (Mode) juce::jlimit (0, kNumModes - 1, newMode);
        pattern = juce::jlimit (0, kNumPatterns - 1, newPattern);
        rateHz = newRateHz;
        depth = juce::jlimit (0.0f, 1.0f, depth0to10 / 10.0f);
        mix = juce::jlimit (0.0f, 1.0f, mixPct / 100.0f);
        texture = juce::jlimit (0.0f, 1.0f, texture0to10 / 10.0f);
        rateSm.setTargetValue (rateHz);
        depthSm.setTargetValue (depth);
        mixSm.setTargetValue (mix);
        textureSm.setTargetValue (texture);
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const bool stereo = buffer.getNumChannels() > 1;
        float* L = buffer.getWritePointer (0);
        float* R = stereo ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < n; ++i)
        {
            const float r = rateSm.getNextValue();
            const float d = depthSm.getNextValue();
            const float m = mixSm.getNextValue();
            const float t = textureSm.getNextValue();

            lfoPhase += (double) r / sampleRate;
            if (lfoPhase >= 1.0) lfoPhase -= 1.0;
            const float ph = (float) lfoPhase * 2.0f * kPi;

            const float inL = L[i];
            const float inR = stereo ? R[i] : inL;

            switch (mode)
            {
                case Mode::chorus:
                {
                    // atraso base 6-20 ms; varredura de ate +-3,5 ms
                    const float base = (6.0f + 14.0f * t) * 0.001f * (float) sampleRate;
                    const float swing = (0.15f + 3.35f * d) * 0.001f * (float) sampleRate;
                    lines[0][(size_t) writePos] = inL;
                    lines[1][(size_t) writePos] = inR;
                    float wL = read (0, base + swing * std::sin (ph));
                    float wR = read (1, base + swing * std::sin (ph + 0.5f * kPi));  // quadratura = estereo largo
                    wL = wetLp.process (wL, 0);
                    wR = wetLp.process (wR, 1);
                    writePos = (writePos + 1) & mask;
                    // chorus: o molhado e pouco correlacionado com o seco -> compensa um pouco mais
                    const float p = (1.0f - m) * (1.0f - m) + m * m;
                    const float g = std::pow (p, -0.375f);
                    L[i] = ((1.0f - m) * inL + m * wL) * g;
                    if (stereo) R[i] = ((1.0f - m) * inR + m * wR) * g;
                    break;
                }
                case Mode::phaser:
                {
                    // centro em ~650 Hz, varredura de ate +-2 oitavas (depth)
                    const float oct = 2.0f * d * std::sin (ph);
                    const float f = juce::jlimit (40.0f, (float) sampleRate * 0.45f, 650.0f * std::exp2 (oct));
                    const float tn = std::tan (kPi * f / (float) sampleRate);
                    const float a = (tn - 1.0f) / (tn + 1.0f);
                    const float fb = 0.75f * t;
                    const float g = blendGain (m);
                    const float outL = phaserChannel (0, inL, a, fb);
                    L[i] = ((1.0f - m) * inL + m * outL) * g;
                    if (stereo)
                    {
                        const float outR = phaserChannel (1, inR, a, fb);
                        R[i] = ((1.0f - m) * inR + m * outR) * g;
                    }
                    break;
                }
                case Mode::flanger:
                {
                    // 0,3 ms ate 0,3 + 6*depth ms; L e R defasados 90 graus
                    const float lo = 0.3f * 0.001f * (float) sampleRate;
                    const float span = (0.4f + 5.6f * d) * 0.001f * (float) sampleRate;
                    const float fb = 0.85f * t;
                    lines[0][(size_t) writePos] = inL + fb * flangerFb[0];
                    lines[1][(size_t) writePos] = inR + fb * flangerFb[1];
                    const float wL = read (0, lo + span * 0.5f * (1.0f - std::cos (ph)));
                    const float wR = read (1, lo + span * 0.5f * (1.0f - std::cos (ph + 0.5f * kPi)));
                    flangerFb[0] = std::tanh (wL);
                    flangerFb[1] = std::tanh (wR);
                    writePos = (writePos + 1) & mask;
                    // com realimentacao os picos do filtro pente sobem: compensa
                    const float g = blendGain (m) / (1.0f + 0.6f * fb * m);
                    L[i] = ((1.0f - m) * inL + m * wL) * g;
                    if (stereo) R[i] = ((1.0f - m) * inR + m * wR) * g;
                    break;
                }
                case Mode::vibrato:
                {
                    // desvio de ate ~ +-40 cents na frequencia de 5 Hz (depth 10); so o sinal modulado
                    const float tri = 1.0f - 4.0f * std::abs ((float) lfoPhase - 0.5f) ;   // -1..1 em fase com o seno
                    const float wave = (1.0f - t) * std::sin (ph - 0.5f * kPi) + t * (-tri);
                    const float swing = (0.05f + 0.95f * d) * 0.0012f * (float) sampleRate * std::min (1.0f, 5.0f / std::max (r, 0.1f));
                    const float base = 1.0f + swing;
                    lines[0][(size_t) writePos] = inL;
                    lines[1][(size_t) writePos] = inR;
                    L[i] = read (0, base + swing * wave);
                    if (stereo) R[i] = read (1, base + swing * wave);
                    writePos = (writePos + 1) & mask;
                    break;
                }
                case Mode::rotary:
                {
                    // inercia: a corneta leva ~1 s para acelerar, o tambor ~4 s
                    hornSpeed += (r - hornSpeed) * (r > hornSpeed ? hornUp : hornDown);
                    const float drumTarget = r * kDrumRatio;
                    drumSpeed += (drumTarget - drumSpeed) * (drumTarget > drumSpeed ? drumUp : drumDown);
                    hornPhase += hornSpeed / sampleRate; if (hornPhase >= 1.0) hornPhase -= 1.0;
                    drumPhase += drumSpeed / sampleRate; if (drumPhase >= 1.0) drumPhase -= 1.0;

                    // pre-amp valvulado (Textura) e divisor de 800 Hz (Linkwitz-Riley: soma plana)
                    const float g = 1.0f + 7.0f * t * t;
                    const float x = std::tanh (g * 0.5f * (inL + inR)) / g;
                    const float low = xoLp2.process (xoLp1.process (x, 0), 0);
                    const float high = xoHp2.process (xoHp1.process (x, 0), 0);
                    lines[2][(size_t) writePos] = high;
                    lines[3][(size_t) writePos] = low;

                    const float sr = (float) sampleRate;
                    const float hornA = (0.05f + 0.33f * d) * 0.001f * sr, drumA = (0.02f + 0.14f * d) * 0.001f * sr;
                    const float base = 1.2f * 0.001f * sr;
                    const float hTheta = (float) hornPhase * 2.0f * kPi, dTheta = (float) drumPhase * 2.0f * kPi;
                    float wet[2];
                    for (int c = 0; c < 2; ++c)
                    {
                        const float mic = c == 0 ? 0.0f : 0.8f * kPi;   // dois microfones em volta da caixa
                        const float hc = std::cos (hTheta - mic), dc = std::cos (dTheta - mic);
                        float h = read (2, base + hornA * std::sin (hTheta - mic));
                        float dr = read (3, base + drumA * std::sin (dTheta - mic));
                        // corneta virada para o mic = mais alta e mais brilhante
                        const float fc = 2500.0f + 9000.0f * 0.5f * (1.0f + hc);
                        const float w = 2.0f * kPi * fc / sr;
                        hornTone[(size_t) c] += (h - hornTone[(size_t) c]) * (w / (1.0f + w));
                        h = hornTone[(size_t) c] * (1.0f - 0.6f * d * 0.5f * (1.0f - hc));
                        dr *= 1.0f - 0.35f * d * 0.5f * (1.0f - dc);
                        wet[c] = (h + dr) * (1.0f + 0.32f * d);
                    }
                    writePos = (writePos + 1) & mask;
                    const float bg = blendGain (m);
                    L[i] = ((1.0f - m) * inL + m * wet[0]) * bg;
                    if (stereo) R[i] = ((1.0f - m) * inR + m * wet[1]) * bg;
                    break;
                }
                case Mode::univibe:
                {
                    // lampada: LFO assimetrico (acende rapido, apaga devagar); a fotocelula e logaritmica
                    const float raw = 0.5f * (1.0f + std::sin (ph));
                    const float lamp = std::pow (raw, 1.0f + 2.0f * t);
                    const float mult = std::exp2 ((0.4f + 2.4f * d) * lamp);
                    static constexpr float stageHz[] = { 55.0f, 160.0f, 470.0f, 1500.0f };
                    std::array<float, 4> a {};
                    for (int k = 0; k < 4; ++k)
                    {
                        const float f = juce::jmin ((float) sampleRate * 0.45f, stageHz[k] * mult);
                        const float tn = std::tan (kPi * f / (float) sampleRate);
                        a[(size_t) k] = (tn - 1.0f) / (tn + 1.0f);
                    }
                    const float throb = 1.0f - 0.12f * t * d * lamp;   // a lampa tambem mexe um pouco no volume
                    // no meio da mistura os notches tiram energia: repoe (no 100% e so defasagem, sem perda)
                    const float bg = blendGain (m) * throb * (1.0f + 0.3f * 4.0f * m * (1.0f - m));
                    const float outL = vibeChannel (0, inL, a);
                    L[i] = ((1.0f - m) * inL + m * outL) * bg;
                    if (stereo) { const float outR = vibeChannel (1, inR, a); R[i] = ((1.0f - m) * inR + m * outR) * bg; }
                    break;
                }
                case Mode::ensemble:
                {
                    const float sr = (float) sampleRate;
                    const float base = (5.0f + 7.0f * t) * 0.001f * sr;
                    const float swing = (0.1f + 1.5f * d) * 0.001f * sr;
                    const float shimmer = 0.12f * d * 0.001f * sr;          // tremor rapido (6,3x o Rate)
                    const float ph2 = ph * 6.3f;
                    lines[0][(size_t) writePos] = inL;
                    lines[1][(size_t) writePos] = inR;
                    auto voice = [&] (int line, float off)
                    { return read (line, base + swing * std::sin (ph + off) + shimmer * std::sin (ph2 + 1.7f * off)); };
                    const float v1 = voice (0, 0.0f);
                    const float v2 = 0.5f * (voice (0, 2.0f * kPi / 3.0f) + voice (1, 2.0f * kPi / 3.0f));
                    const float v3 = voice (1, 4.0f * kPi / 3.0f);
                    writePos = (writePos + 1) & mask;
                    float wL = wetLp.process ((v1 + 0.6f * v2 - 0.25f * v3) * 0.78f, 0);
                    float wR = wetLp.process ((v3 + 0.6f * v2 - 0.25f * v1) * 0.78f, 1);
                    const float p = (1.0f - m) * (1.0f - m) + m * m;
                    const float g = std::pow (p, -0.375f);
                    L[i] = ((1.0f - m) * inL + m * wL) * g;
                    if (stereo) R[i] = ((1.0f - m) * inR + m * wR) * g;
                    break;
                }
                case Mode::harmonic:
                {
                    const float k = 0.6f + 9.4f * t * t;
                    const float shaped = std::tanh (k * std::sin (ph)) / std::tanh (k);
                    const float gLow = 1.0f - d * 0.5f * (1.0f - shaped);
                    const float gHigh = 1.0f - d * 0.5f * (1.0f + shaped);
                    const float makeup = 1.0f / (1.0f - 0.36f * d);
                    for (int c = 0; c < (stereo ? 2 : 1); ++c)
                    {
                        const float x = c == 0 ? inL : inR;
                        const float lo = xoLp2.process (xoLp1.process (x, c), c);
                        const float hi = xoHp2.process (xoHp1.process (x, c), c);
                        (c == 0 ? L : R)[i] = (lo * gLow + hi * gHigh) * makeup;
                    }
                    break;
                }
                case Mode::pattern:
                {
                    // 8 passos de semicolcheia = 2 tempos; Rate = tempos por segundo
                    patternPos += 4.0 * (double) r / sampleRate;
                    if (patternPos >= 8.0) patternPos -= 8.0;
                    const int step = juce::jlimit (0, 7, (int) patternPos);
                    const float frac = (float) (patternPos - step);
                    const float level = kPatterns[pattern][step];
                    const float target = frac < 0.6f ? level : 0.0f;
                    const float tau = (0.0008f + 0.014f * t) * (float) sampleRate;
                    patternEnv += (target - patternEnv) / (1.0f + tau);
                    const float gain = (1.0f - d * (1.0f - patternEnv)) * patternMakeup (pattern, d);
                    L[i] = inL * gain;
                    if (stereo) R[i] = inR * gain;
                    break;
                }
                case Mode::tremolo:
                {
                    // Textura: k = 0,6 (quase senoide) ate 10 (quase quadrada)
                    const float k = 0.6f + 9.4f * t * t;
                    const float shaped = std::tanh (k * std::sin (ph)) / std::tanh (k);   // -1..1
                    const float gain = 1.0f - d * 0.5f * (1.0f - shaped);                 // 1-d .. 1
                    const float makeup = 1.0f / (1.0f - 0.3f * d);                         // repoe parte do volume medio
                    L[i] = inL * gain * makeup;
                    if (stereo) R[i] = inR * gain * makeup;
                    break;
                }
            }
        }
    }

    float getHornSpeed() const noexcept { return hornSpeed; }   // para os testes (inercia do rotary)

    static const char* patternName (int p)
    {
        static const char* names[] = { "16ths", "8ths", "Gallop", "Reverse gallop", "3-3-2", "Accents" };
        return names[juce::jlimit (0, kNumPatterns - 1, p)];
    }

private:
    static constexpr float kDrumRatio = 0.87f;
    static constexpr float kPatterns[kNumPatterns][8] = {
        { 1, 1, 1, 1, 1, 1, 1, 1 },
        { 1, 0, 1, 0, 1, 0, 1, 0 },
        { 1, 0, 1, 1, 1, 0, 1, 1 },
        { 1, 1, 0, 1, 1, 1, 0, 1 },
        { 1, 0, 0, 1, 0, 0, 1, 0 },
        { 1, 0.35f, 0.7f, 0.35f, 1, 0.35f, 0.7f, 0.35f } };

    /** Repoe o volume medio que o picotado tira (potencia media dos passos, nao 100% para nao exagerar). */
    static float patternMakeup (int p, float d) noexcept
    {
        float power = 0;
        for (const float lv : kPatterns[p])
        {
            const float on = 1.0f - d * (1.0f - lv), off = 1.0f - d;
            power += 0.6f * on * on + 0.4f * off * off;
        }
        power /= 8.0f;
        return juce::jmin (2.5f, std::pow (juce::jmax (power, 1e-4f), -0.4f));
    }

    float coef (double seconds) const { return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    inline float vibeChannel (int ch, float x, const std::array<float, 4>& a) noexcept
    {
        auto& s = vibeState[(size_t) ch];
        float y = x;
        for (int k = 0; k < 4; ++k)
        {
            const float out = a[(size_t) k] * y + s[(size_t) k];
            s[(size_t) k] = y - a[(size_t) k] * out;
            y = out;
        }
        return y;
    }

    /** Compensa a queda de volume da mistura dry/wet (sinais parcialmente descorrelacionados). */
    static float blendGain (float m) noexcept
    {
        const float p = (1.0f - m) * (1.0f - m) + m * m;
        return 1.0f / std::sqrt (std::sqrt (p));
    }

    inline float phaserChannel (int ch, float x, float a, float fb) noexcept
    {
        auto& s = apState[(size_t) ch];
        float y = x + fb * phaserFb[(size_t) ch];
        for (int k = 0; k < 4; ++k)
        {
            // passa-tudo de 1a ordem (forma transposta): y = a*x + s; s = x - a*y
            const float out = a * y + s[(size_t) k];
            s[(size_t) k] = y - a * out;
            y = out;
        }
        phaserFb[(size_t) ch] = std::tanh (y);  // satura levemente a realimentacao (estabilidade)
        return y;
    }

    inline float read (int ch, float delaySamples) const noexcept
    {
        const auto& b = lines[(size_t) ch];
        const float pos = (float) writePos - delaySamples;
        const int i1 = (int) std::floor (pos);
        const float f = pos - (float) i1;
        const float y0 = b[(size_t) ((i1 - 1) & mask)];
        const float y1 = b[(size_t) (i1 & mask)];
        const float y2 = b[(size_t) ((i1 + 1) & mask)];
        const float y3 = b[(size_t) ((i1 + 2) & mask)];
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    double sampleRate = 44100.0, lfoPhase = 0.0;
    Mode mode = Mode::chorus;
    float rateHz = 0.8f, depth = 0.5f, mix = 0.5f, texture = 0.4f;
    juce::SmoothedValue<float> rateSm, depthSm, mixSm, textureSm;

    int bufferSize = 1, mask = 0, writePos = 0;
    std::array<std::vector<float>, 4> lines;   // 0/1 = L/R; 2/3 = corneta/tambor do rotary
    std::array<std::array<float, 4>, 2> apState {}, vibeState {};
    int pattern = 0;
    Biquad xoLp1, xoLp2, xoHp1, xoHp2;
    float hornSpeed = 0.8f, drumSpeed = 0.7f, hornUp = 0, hornDown = 0, drumUp = 0, drumDown = 0;
    double hornPhase = 0, drumPhase = 0, patternPos = 0;
    std::array<float, 2> hornTone {};
    float patternEnv = 1.0f;
    std::array<float, 2> phaserFb {}, flangerFb {};
    Biquad wetLp;
};
} // namespace timbre
