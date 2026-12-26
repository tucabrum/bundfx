#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include "Filters.h"
#include "PitchModule.h"

namespace timbre
{
/** Reverb algoritmico FDN (Feedback Delay Network) de 8 linhas:
    pre-delay -> difusao por allpass -> 8 linhas com matriz Householder,
    amortecimento por linha (decay dependente de frequencia) e modulacao leve
    para evitar o som "metalico". Saida estereo decorrelacionada.

    Spring usa outro algoritmo: 3 "molas", cada uma um laco de atraso com uma cadeia de 60 filtros
    passa-tudo (dispersao: os graves demoram mais que os agudos, o que gera o "pingo"/chirp tipico
    de reverb de mola de amp), amortecimento e banda limitada como num tanque de verdade.

    Shimmer e o hall com a cauda passando por um pitch shift de uma oitava acima que volta para dentro
    da rede: cada volta soa uma oitava mais alta, como um coral/orgao subindo atras do som. */
class ReverbModule
{
public:
    enum class Type { room = 0, hall, plate, spring, shimmer };

    void prepare (double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = newSampleRate;
        const float srScale = (float) (sampleRate / 44100.0);

        preDelay.assign ((size_t) juce::nextPowerOfTwo ((int) (0.25 * sampleRate) + 4), 0.0f);
        preMask = (int) preDelay.size() - 1;

        for (size_t k = 0; k < kLines; ++k)
        {
            // espaco suficiente para o maior tamanho (hall, size 10) + modulacao
            const int maxLen = (int) (kBaseMs[k] * 0.001f * 1.9f * (float) sampleRate) + 64;
            lines[k].assign ((size_t) juce::nextPowerOfTwo (maxLen), 0.0f);
            lineMask[k] = (int) lines[k].size() - 1;
            lineWrap = std::max (lineWrap, (int) lines[k].size());
        }

        for (size_t a = 0; a < kDiffusers; ++a)
        {
            const int len = (int) ((float) kDiffuserSamples[a] * srScale);
            diffusers[a].assign ((size_t) len, 0.0f);
        }

        for (auto& sp : springs)
            sp.line.assign ((size_t) juce::nextPowerOfTwo ((int) (0.09 * sampleRate) + 8), 0.0f);
        springHp.set (Biquad::Type::highPass, sampleRate, 180.0f, 0.7f);
        springLp.set (Biquad::Type::lowPass, sampleRate, 4200.0f, 0.7f);

        for (auto& s : shimShift) s.prepare (sampleRate);
        shimHp.set (Biquad::Type::highPass, sampleRate, 400.0f, 0.7f);
        shimLp.set (Biquad::Type::lowPass, sampleRate, 7000.0f, 0.7f);
        mixSmoothed.reset (sampleRate, 0.05);
        inputHp.set (Biquad::Type::highPass, sampleRate, 140.0f, 0.7f);
        updateParameters();
        reset();
    }

    void reset()
    {
        std::fill (preDelay.begin(), preDelay.end(), 0.0f);
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& d : diffusers) std::fill (d.begin(), d.end(), 0.0f);
        for (auto& p : diffPos) p = 0;
        for (auto& z : damp) z = 0.0f;
        prePos = 0;
        linePos = 0;
        lfo = 0.0f;
        inputHp.reset(); outLs.reset();
        for (auto& sp : springs) { std::fill (sp.line.begin(), sp.line.end(), 0.0f); sp.ap.fill (0.0f); sp.pos = 0; sp.damp = 0.0f; }
        springHp.reset(); springLp.reset();
        for (auto& s : shimShift) s.reset();
        shimHp.reset(); shimLp.reset();
        shimPrev = 0.0f;
    }

    void setParameters (int newType, float decaySec, float preDelayMs, float size0to10, float tone0to10, float mixPct,
                        float shimmer0to10 = 5.0f)
    {
        type = (Type) juce::jlimit (0, 4, newType);
        shimmer = shimmer0to10 / 10.0f;
        decay = decaySec;
        preMs = preDelayMs;
        size = size0to10 / 10.0f;
        tone = tone0to10 / 10.0f;
        mixSmoothed.setTargetValue (mixPct / 100.0f);
        updateParameters();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const bool stereo = buffer.getNumChannels() > 1;
        float* L = buffer.getWritePointer (0);
        float* R = stereo ? buffer.getWritePointer (1) : nullptr;

        if (type == Type::spring) { processSpring (L, R, numSamples); return; }

        const float lfoInc = 2.0f * kPi * 0.8f / (float) sampleRate;
        const float modAmt = 0.0009f * (float) sampleRate * (type == Type::plate ? 0.6f : 1.0f);

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = L[i];
            const float inR = stereo ? R[i] : inL;
            float x = inputHp.process (0.5f * (inL + inR), 0);
            if (type == Type::shimmer)
            {
                // a cauda volta uma oitava acima (sem graves, para nao embolar), limitada por tanh
                const float up = shimShift[0].process (shimPrev, 2.0f, 34.0f);
                x += std::tanh (shimLp.process (shimHp.process (up, 0), 0) * shimGain);
            }

            // pre-delay
            preDelay[(size_t) prePos] = x;
            x = preDelay[(size_t) ((prePos - preSamples) & preMask)];
            prePos = (prePos + 1) & preMask;

            // difusao de entrada (allpass em serie)
            for (size_t a = 0; a < kDiffusers; ++a)
            {
                auto& buf = diffusers[a];
                auto& pos = diffPos[a];
                const float delayed = buf[(size_t) pos];
                const float v = x + diffusion * delayed;
                buf[(size_t) pos] = v;
                x = delayed - diffusion * v;
                if (++pos >= (int) buf.size()) pos = 0;
            }

            lfo += lfoInc;
            if (lfo > 2.0f * kPi) lfo -= 2.0f * kPi;

            // leitura das linhas
            std::array<float, kLines> out {};
            for (size_t k = 0; k < kLines; ++k)
            {
                float d = lineLen[k];
                if (k < 4) d += modAmt * std::sin (lfo + (float) k * 1.57f);
                out[k] = readLine (k, d);
            }

            // amortecimento (passa-baixa por linha) + ganho de decay
            float sum = 0.0f;
            for (size_t k = 0; k < kLines; ++k)
            {
                damp[k] = out[k] + dampCoeff * (damp[k] - out[k]);
                out[k] = damp[k] * lineGain[k];
                sum += out[k];
            }

            // matriz Householder: y = x - (2/N) * soma
            const float h = sum * (2.0f / (float) kLines);
            for (size_t k = 0; k < kLines; ++k)
            {
                const float inject = (k & 1) ? x : -x;
                lines[k][(size_t) (linePos & lineMask[k])] = out[k] - h + inject * 0.35f;
            }
            if (++linePos >= lineWrap) linePos = 0;

            float wetL = out[0] - out[2] + out[4] - out[6] + 0.5f * (out[1] - out[7]);
            float wetR = out[1] - out[3] + out[5] - out[7] + 0.5f * (out[2] - out[4]);
            shimPrev = 0.5f * (wetL + wetR);
            wetL = outLs.process (wetL, 0) * outGain;
            wetR = outLs.process (wetR, 1) * outGain;

            const float mix = mixSmoothed.getNextValue();
            L[i] = inL + wetL * mix;
            if (stereo) R[i] = inR + wetR * mix;
        }
    }

private:
    struct Spring
    {
        std::vector<float> line;
        std::array<float, 60> ap {};
        int pos = 0;
        float len = 1000.0f, gain = 0.5f, damp = 0.0f;
    };

    void processSpring (float* L, float* R, int numSamples)
    {
        const bool stereo = R != nullptr;
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = L[i];
            const float inR = stereo ? R[i] : inL;
            float x = 0.5f * (inL + inR);
            preDelay[(size_t) prePos] = x;
            x = preDelay[(size_t) ((prePos - preSamples) & preMask)];
            prePos = (prePos + 1) & preMask;
            x = springLp.process (springHp.process (x, 0), 0);

            float outs[3];
            for (size_t s = 0; s < springs.size(); ++s)
            {
                auto& sp = springs[s];
                const int mask = (int) sp.line.size() - 1;
                const float pos = (float) sp.pos - sp.len;
                const int i0 = (int) std::floor (pos);
                const float f = pos - (float) i0;
                float y = sp.line[(size_t) (i0 & mask)] * (1.0f - f) + sp.line[(size_t) ((i0 + 1) & mask)] * f;

                // dispersao: cadeia de passa-tudo de 1a ordem (graves atrasam mais)
                for (auto& z : sp.ap)
                {
                    const float o = springAp * y + z;
                    z = y - springAp * o;
                    y = o;
                }
                sp.damp = y + springDamp * (sp.damp - y);
                y = sp.damp;
                outs[s] = y;
                sp.line[(size_t) sp.pos] = std::tanh (x + y * sp.gain);   // tanh: o tanque satura de leve
                sp.pos = (sp.pos + 1) & mask;
            }

            const float mix = mixSmoothed.getNextValue();
            const float wetL = (outs[0] + 0.6f * outs[2]) * springOut;
            const float wetR = (outs[1] + 0.6f * outs[2]) * springOut;
            L[i] = inL + wetL * mix;
            if (stereo) R[i] = inR + wetR * mix;
        }
    }

    static constexpr size_t kLines = 8;
    static constexpr size_t kDiffusers = 4;
    static constexpr float kBaseMs[kLines] = { 31.7f, 37.3f, 41.9f, 45.1f, 53.9f, 59.3f, 67.1f, 73.7f };
    static constexpr int kDiffuserSamples[kDiffusers] = { 142, 107, 379, 277 };

    inline float readLine (size_t k, float delay) const noexcept
    {
        const auto& b = lines[k];
        const float pos = (float) linePos - delay;
        const int i0 = (int) std::floor (pos);
        const float f = pos - (float) i0;
        const float a = b[(size_t) (i0 & lineMask[k])];
        const float c = b[(size_t) ((i0 + 1) & lineMask[k])];
        return a + f * (c - a);
    }

    void updateParameters()
    {
        if (sampleRate <= 0) return;

        float typeScale = 1.0f, typeTone = 1.0f;
        switch (type)
        {
            case Type::room:  typeScale = 0.38f; typeTone = 0.8f;  diffusion = 0.62f; break;
            case Type::hall:  typeScale = 1.0f;  typeTone = 0.9f;  diffusion = 0.70f; break;
            case Type::plate: typeScale = 0.62f; typeTone = 1.25f; diffusion = 0.76f; break;
            case Type::shimmer: typeScale = 1.0f; typeTone = 1.0f; diffusion = 0.74f; break;
            case Type::spring: break;
        }
        shimGain = 0.55f * shimmer;

        // molas: comprimentos primos entre si (~29-41 ms, Size muda +-30%)
        {
            const float springMs[3] = { 29.3f, 36.7f, 41.1f };
            for (size_t s = 0; s < springs.size(); ++s)
            {
                auto& sp = springs[s];
                sp.len = juce::jlimit (8.0f, (float) sp.line.size() - 8.0f, springMs[s] * (0.7f + 0.6f * size) * 0.001f * (float) sampleRate);
                // atraso do laco = linha + atraso medio da cadeia dispersiva (~60 amostras a 48 kHz nos medios)
                const float loop = sp.len + 60.0f * (1.0f + springAp) / (1.0f - springAp) * 0.25f;
                // x1,23: o amortecimento no laco encurta a cauda; calibrado para o RT60 medido bater com Decay
                sp.gain = std::pow (10.0f, -3.0f * loop / (1.23f * std::max (decay, 0.1f) * (float) sampleRate));
            }
            springDamp = std::exp (-2.0f * kPi * expMap (tone, 2000.0f, 6500.0f) / (float) sampleRate);
        }

        const float sizeScale = (0.55f + 0.9f * size) * typeScale;
        for (size_t k = 0; k < kLines; ++k)
        {
            lineLen[k] = juce::jlimit (8.0f, (float) (lines[k].size() - 8),
                                       kBaseMs[k] * 0.001f * sizeScale * (float) sampleRate);
            // ganho para atingir -60 dB em 'decay' segundos
            // x1.22: compensa a perda extra do amortecimento (RT60 medido batia ~18% abaixo do ajustado)
            lineGain[k] = std::pow (10.0f, -3.0f * lineLen[k] / (std::max (decay, 0.1f) * 1.22f * (float) sampleRate));
        }

        const float dampHz = std::min (expMap (tone, 1500.0f, 13000.0f) * typeTone, (float) sampleRate * 0.45f);
        dampCoeff = std::exp (-2.0f * kPi * dampHz / (float) sampleRate);
        outLs.set (Biquad::Type::lowShelf, sampleRate, 250.0f, 0.7f, -3.0f);
        preSamples = juce::jlimit (0, preMask - 1, (int) (preMs * 0.001f * (float) sampleRate));
        // nivel do molhado ~ igual ao seco com mix 100% (medido: estava 14-16 dB abaixo)
        outGain = (type == Type::hall || type == Type::shimmer) ? 1.75f : 1.4f;
    }

    std::array<Spring, 3> springs;
    float springAp = 0.62f, springDamp = 0.5f, springOut = 0.9f;
    Biquad springHp, springLp;

    double sampleRate = 0.0;
    Type type = Type::hall;
    float decay = 2.2f, preMs = 20.0f, size = 0.5f, tone = 0.6f, diffusion = 0.7f;
    float dampCoeff = 0.5f, outGain = 0.35f, lfo = 0.0f;

    std::vector<float> preDelay;
    int preMask = 0, prePos = 0, preSamples = 0;

    std::array<std::vector<float>, kLines> lines;
    std::array<int, kLines> lineMask {};
    std::array<float, kLines> lineLen {}, lineGain {}, damp {};
    int linePos = 0, lineWrap = 1;

    std::array<std::vector<float>, kDiffusers> diffusers;
    std::array<int, kDiffusers> diffPos {};

    std::array<GrainShifter, 1> shimShift;
    Biquad shimHp, shimLp;
    float shimmer = 0.5f, shimGain = 0.27f, shimPrev = 0.0f;

    juce::SmoothedValue<float> mixSmoothed { 0.2f };
    Biquad inputHp, outLs;
};
} // namespace timbre
