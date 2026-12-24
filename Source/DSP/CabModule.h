#pragma once

#include <juce_dsp/juce_dsp.h>
#include "Filters.h"
#include "CabRoom.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace timbre
{
/** Simulacao de gabinete por convolucao (latencia zero).
    Traz tres IRs sintetizados internamente e aceita IRs .wav do usuario. Por cima do IR, a "sala"
    (CabRoom.h) muda a posicao/distancia/tipo do microfone, soma um segundo mic e um par de mics de sala. */
class CabModule
{
public:
    static constexpr int kUserModel = 3;

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        convolution.prepare ({ sampleRate, (juce::uint32) maxBlockSize, 2 });
        dry.setSize (2, maxBlockSize);
        mixSmoothed.reset (sampleRate, 0.05);
        levelSmoothed.reset (sampleRate, 0.05);
        loadedModel = -1;
        loadedPath.clear();
        baseIr.setSize (0, 0);
        updateFilters();
        reset();
    }

    void reset()
    {
        convolution.reset();
        lowCut.reset(); highCut.reset(); lowCut2.reset(); highCut2.reset();
    }

    /** Chamado pela thread de mensagens: refaz o IR se o modelo/arquivo ou os mics mudaram. */
    void updateImpulse (int model, const juce::String& userPath, const MicSetup& mics = {})
    {
        if (sampleRate <= 0) return;

        if (model == kUserModel && ! (userPath.isNotEmpty() && juce::File (userPath).existsAsFile()))
            model = 2; // sem arquivo valido: usa o 4x12 interno

        const bool baseChanged = model != loadedModel || (model == kUserModel && loadedPath != userPath) || baseIr.getNumSamples() == 0;
        if (baseChanged)
        {
            auto base = model == kUserModel ? readUserIr (juce::File (userPath), sampleRate) : generateImpulse (model, sampleRate);
            if (base.getNumSamples() == 0) base = generateImpulse (2, sampleRate);
            normalise (base);
            baseIr = std::move (base);
            loadedModel = model;
            loadedPath = model == kUserModel ? userPath : juce::String();
        }
        else if (mics == loadedMics)
        {
            return;
        }

        loadedMics = mics;
        auto ir = cabroom::build (baseIr, sampleRate, mics);
        convolution.loadImpulseResponse (std::move (ir), sampleRate, juce::dsp::Convolution::Stereo::yes,
                                         juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }

    /** IR atual do gabinete (com mics e sala), para os testes. */
    juce::AudioBuffer<float> getCurrentImpulse() const { return cabroom::build (baseIr, sampleRate, loadedMics); }

    void setParameters (float lowCutHz, float highCutHz, float mixPct, float levelDb)
    {
        lowHz = lowCutHz;
        highHz = highCutHz;
        mixSmoothed.setTargetValue (mixPct / 100.0f);
        levelSmoothed.setTargetValue (dbToGain (levelDb) * kMakeup);
        updateFilters();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());

        for (int c = 0; c < numCh; ++c)
            dry.copyFrom (c, 0, buffer, c, 0, numSamples);

        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) numSamples);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));

        for (int i = 0; i < numSamples; ++i)
        {
            const float mix = mixSmoothed.getNextValue();
            const float lvl = levelSmoothed.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                float wet = highCut2.process (highCut.process (lowCut2.process (lowCut.process (d[i], c), c), c), c);
                // o sinal "sem gabinete" e atenuado para casar com o nivel do convolvido
                d[i] = (wet * mix + dry.getSample (c, i) * 0.25f * (1.0f - mix)) * lvl;
            }
        }
    }

    /** Gera um IR de gabinete de forma procedural: impulso + corpo ressonante, moldado por
        filtros que imitam a resposta de cada falante/caixa. */
    static juce::AudioBuffer<float> generateImpulse (int model, double sr)
    {
        const int len = (int) (0.12 * sr);
        juce::AudioBuffer<float> ir (1, len);
        ir.clear();
        float* d = ir.getWritePointer (0);

        juce::Random rng (1234 + model);
        const float bodyDecay = model == 0 ? 0.0025f : (model == 1 ? 0.0035f : 0.0045f);
        const float bodyAmp   = model == 0 ? 0.05f : 0.08f;
        d[0] = 1.0f;
        for (int i = 1; i < len; ++i)
        {
            const float t = (float) i / (float) sr;
            d[i] += bodyAmp * (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-t / bodyDecay);
        }

        // reflexao interna da caixa fechada
        if (model == 2)
        {
            const int r1 = (int) (0.0011 * sr), r2 = (int) (0.0023 * sr);
            d[r1] += -0.12f; d[r2] += 0.06f;
        }
        else if (model == 0)
        {
            const int r1 = (int) (0.0016 * sr); // caixa aberta: reflexao traseira, invertida
            d[r1] += -0.18f;
        }

        using T = Biquad::Type;
        std::vector<Biquad> chain;
        auto add = [&] (T type, float f, float q, float g = 0.0f) { Biquad b; b.set (type, sr, f, q, g); chain.push_back (b); };

        switch (model)
        {
            case 0: // 1x12 aberto (referencia: combo 1x12 tipo Deluxe): medio escavado, presenca 2-3 kHz
                add (T::highPass, 70.0f, 1.0f);
                add (T::peak, 110.0f, 1.0f, 2.0f);
                add (T::peak, 500.0f, 1.0f, -3.0f);
                add (T::peak, 2900.0f, 0.8f, 7.5f);
                add (T::lowPass, 5800.0f, 0.8f);
                add (T::lowPass, 6500.0f, 0.7f);
                add (T::lowPass, 7500.0f, 0.6f);
                break;
            case 1: // 2x12 vintage: medios cheios, agudo macio
                add (T::highPass, 85.0f, 1.2f);
                add (T::peak, 120.0f, 1.2f, 2.5f);
                add (T::peak, 900.0f, 0.9f, 2.0f);
                add (T::peak, 1900.0f, 1.4f, 4.0f);
                add (T::peak, 3400.0f, 2.5f, -4.5f);
                add (T::lowPass, 5200.0f, 0.8f);
                add (T::lowPass, 6200.0f, 0.7f);
                add (T::lowPass, 7000.0f, 0.6f);
                break;
            default: // 4x12 fechado: grave "socado", medios levemente escavados, presenca
                add (T::highPass, 75.0f, 1.1f);
                add (T::peak, 115.0f, 1.0f, 2.5f);
                add (T::peak, 450.0f, 1.0f, -2.5f);
                add (T::peak, 3300.0f, 1.2f, 3.5f);  // referencia: 4x12 tipo Mesa, presenca em 3-4 kHz
                add (T::peak, 6500.0f, 2.0f, -5.0f);
                add (T::lowPass, 5200.0f, 0.8f);
                add (T::lowPass, 6200.0f, 0.7f);
                add (T::lowPass, 6800.0f, 0.6f);
                break;
        }

        for (auto& b : chain)
            for (int i = 0; i < len; ++i)
                d[i] = b.process (d[i], 0);

        // fade-out no final para evitar corte abrupto
        const int fade = len / 5;
        for (int i = 0; i < fade; ++i)
            d[len - fade + i] *= 0.5f * (1.0f + std::cos (kPi * (float) i / (float) fade));

        return ir;
    }

private:
    /** Mesma normalizacao de energia que o juce::dsp::Convolution usa (os presets continuam iguais). */
    static void normalise (juce::AudioBuffer<float>& b)
    {
        double e = 0;
        for (int i = 0; i < b.getNumSamples(); ++i) e += (double) b.getSample (0, i) * b.getSample (0, i);
        if (e >= 1e-8) b.applyGain ((float) (0.125 / std::sqrt (e)));
    }

    /** Le o IR do usuario: primeiro canal, sem o silencio do comeco/fim, na taxa da placa. */
    static juce::AudioBuffer<float> readUserIr (const juce::File& f, double sr)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->lengthInSamples <= 0) return {};
        const int n = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 3.0));
        juce::AudioBuffer<float> raw (1, n);
        reader->read (&raw, 0, n, 0, true, false);

        const float thr = juce::Decibels::decibelsToGain (-80.0f);
        const float* d = raw.getReadPointer (0);
        int first = 0, last = n - 1;
        while (first < n && std::abs (d[first]) < thr) ++first;
        while (last > first && std::abs (d[last]) < thr) --last;
        if (first >= n) return {};
        const int len = last - first + 1;

        if (std::abs (reader->sampleRate - sr) < 1.0)
        {
            juce::AudioBuffer<float> out (1, len);
            out.copyFrom (0, 0, raw, 0, first, len);
            return out;
        }
        const double ratio = reader->sampleRate / sr;
        const int outLen = (int) std::ceil (len / ratio);
        std::vector<float> padded ((size_t) len + 64, 0.0f);
        std::copy (d + first, d + first + len, padded.begin());
        juce::AudioBuffer<float> out (1, outLen);
        juce::WindowedSincInterpolator interp;
        interp.process (ratio, padded.data(), out.getWritePointer (0), outLen);
        return out;
    }

    void updateFilters()
    {
        using T = Biquad::Type;
        lowCut.set (T::highPass, sampleRate, lowHz, 0.54f);
        lowCut2.set (T::highPass, sampleRate, lowHz, 1.31f);
        highCut.set (T::lowPass, sampleRate, highHz, 0.54f);
        highCut2.set (T::lowPass, sampleRate, highHz, 1.31f);
    }

    static constexpr float kMakeup = 3.5f; // compensa a normalizacao de energia do JUCE

    double sampleRate = 0.0;
    float lowHz = 70.0f, highHz = 9000.0f;
    juce::dsp::Convolution convolution;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> mixSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> levelSmoothed { 1.0f };
    Biquad lowCut, lowCut2, highCut, highCut2;
    int loadedModel = -1;
    juce::String loadedPath;
    juce::AudioBuffer<float> baseIr;
    MicSetup loadedMics;
};
} // namespace timbre
