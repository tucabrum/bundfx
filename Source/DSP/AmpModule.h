#pragma once

#include <juce_dsp/juce_dsp.h>
#include <complex>
#include "Filters.h"
#include "NamEngine.h"

namespace timbre
{
/** Tone stack passivo de 3 knobs (o circuito "FMV" de quase todo amp valvulado): funcao de
    transferencia de 3a ordem do circuito (Yeh & Smith, 2006) com os valores de cada amp,
    discretizada pela transformada bilinear. Os knobs interagem como no amp de verdade: o Mid
    de um americano nao faz o mesmo que o de um ingles. Normalizado para ~0 dB no meio da faixa
    com os knobs em 5 (o pre-amp empurra o power amp do mesmo jeito que com o EQ antigo). */
class ToneStack
{
public:
    struct Parts { double r1, r2, r3, r4, c1, c2, c3; };   // treble, bass, mid, slope; C1..C3

    void prepare (double fs) { sampleRate = fs; lastT = -1.0f; reset(); }
    void reset() { for (auto& z : state) z = { 0.0, 0.0, 0.0 }; }

    void setParts (const Parts& p)
    {
        parts = p;
        // normalizacao: media (em dB) do ganho de 100 Hz a 4 kHz com os knobs em 5
        double sum = 0.0;
        int n = 0;
        for (double hz = 100.0; hz <= 4000.0; hz *= 1.25, ++n)
            sum += std::log10 (std::max (1.0e-9, magnitude (hz, 0.5, 0.5, 0.5)));
        norm = std::pow (10.0, -sum / n);
        lastT = -1.0f;
    }

    /** Knobs 0..1. Recalcula so quando mudam. */
    void set (float treble, float mid, float bass)
    {
        if (treble == lastT && mid == lastM && bass == lastB) return;
        lastT = treble; lastM = mid; lastB = bass;
        double b[4], a[4];
        analog (treble, mid, bass, b, a);
        const double c = 2.0 * sampleRate, c2 = c * c, c3 = c2 * c;
        // s -> c (1 - z^-1) / (1 + z^-1), multiplicado por (1 + z^-1)^3
        static constexpr double k0[4] = { 1, 3, 3, 1 }, k1[4] = { 1, 1, -1, -1 }, k2[4] = { 1, -1, -1, 1 }, k3[4] = { 1, -3, 3, -1 };
        double B[4], A[4];
        for (int i = 0; i < 4; ++i)
        {
            B[i] = b[0] * k0[i] + b[1] * c * k1[i] + b[2] * c2 * k2[i] + b[3] * c3 * k3[i];
            A[i] = a[0] * k0[i] + a[1] * c * k1[i] + a[2] * c2 * k2[i] + a[3] * c3 * k3[i];
        }
        for (int i = 0; i < 4; ++i) { bz[i] = B[i] / A[0] * norm; az[i] = A[i] / A[0]; }
    }

    float process (float x, int ch) noexcept
    {
        auto& z = state[(size_t) ch];
        const double in = x;
        const double y = bz[0] * in + z[0];
        z[0] = bz[1] * in - az[1] * y + z[1];
        z[1] = bz[2] * in - az[2] * y + z[2];
        z[2] = bz[3] * in - az[3] * y;
        return (float) y;
    }

    /** Ganho analogico (sem a normalizacao) numa frequencia: para testes e normalizacao. */
    double magnitude (double hz, double treble, double mid, double bass) const
    {
        double b[4], a[4];
        analog (treble, mid, bass, b, a);
        const std::complex<double> s (0.0, 2.0 * juce::MathConstants<double>::pi * hz);
        const auto num = b[0] + s * (b[1] + s * (b[2] + s * b[3]));
        const auto den = a[0] + s * (a[1] + s * (a[2] + s * a[3]));
        return std::abs (num / den);
    }
    double getNorm() const noexcept { return norm; }

private:
    void analog (double t, double m, double bassKnob, double* b, double* a) const
    {
        const double l = std::exp ((bassKnob - 1.0) * 3.4);   // pot de grave logaritmico
        const double R1 = parts.r1, R2 = parts.r2, R3 = parts.r3, R4 = parts.r4, C1 = parts.c1, C2 = parts.c2, C3 = parts.c3;
        b[0] = 0.0;
        b[1] = t*C1*R1 + m*C3*R3 + l*(C1*R2 + C2*R2) + (C1*R3 + C2*R3);
        b[2] = t*(C1*C2*R1*R4 + C1*C3*R1*R4) - m*m*(C1*C3*R3*R3 + C2*C3*R3*R3)
             + m*(C1*C3*R1*R3 + C1*C3*R3*R3 + C2*C3*R3*R3)
             + l*(C1*C2*R1*R2 + C1*C2*R2*R4 + C1*C3*R2*R4)
             + l*m*(C1*C3*R2*R3 + C2*C3*R2*R3)
             + (C1*C2*R1*R3 + C1*C2*R3*R4 + C1*C3*R3*R4);
        b[3] = l*m*(C1*C2*C3*R1*R2*R3 + C1*C2*C3*R2*R3*R4) - m*m*(C1*C2*C3*R1*R3*R3 + C1*C2*C3*R3*R3*R4)
             + m*(C1*C2*C3*R1*R3*R3 + C1*C2*C3*R3*R3*R4) + t*C1*C2*C3*R1*R3*R4 - t*m*C1*C2*C3*R1*R3*R4
             + t*l*C1*C2*C3*R1*R2*R4;
        a[0] = 1.0;
        a[1] = (C1*R1 + C1*R3 + C2*R3 + C2*R4 + C3*R4) + m*C3*R3 + l*(C1*R2 + C2*R2);
        a[2] = m*(C1*C3*R1*R3 - C2*C3*R3*R4 + C1*C3*R3*R3 + C2*C3*R3*R3) + l*m*(C1*C3*R2*R3 + C2*C3*R2*R3)
             - m*m*(C1*C3*R3*R3 + C2*C3*R3*R3) + l*(C1*C2*R2*R4 + C1*C2*R1*R2 + C1*C3*R2*R4 + C2*C3*R2*R4)
             + (C1*C2*R1*R4 + C1*C3*R1*R4 + C1*C2*R3*R4 + C1*C2*R1*R3 + C1*C3*R3*R4 + C2*C3*R3*R4);
        a[3] = l*m*(C1*C2*C3*R1*R2*R3 + C1*C2*C3*R2*R3*R4) - m*m*(C1*C2*C3*R1*R3*R3 + C1*C2*C3*R3*R3*R4)
             + m*(C1*C2*C3*R3*R3*R4 + C1*C2*C3*R1*R3*R3 - C1*C2*C3*R1*R3*R4) + l*C1*C2*C3*R1*R2*R4
             + C1*C2*C3*R1*R3*R4;
    }

    double sampleRate = 48000.0, norm = 1.0;
    Parts parts { 250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9 };
    double bz[4] {}, az[4] {};
    std::array<std::array<double, 3>, 2> state {};
    float lastT = -1.0f, lastM = -1.0f, lastB = -1.0f;
};

/** Amplificador valvulado simulado:
    pre-amp com 1-4 estagios de triodo (oversampling 4x) -> tone stack (bass/mid/treble)
    -> power amp push-pull com "sag" e presence (oversampling 4x).
    Cada modelo e uma "receita" (Voicing): estagios e faixa de ganho, brilho, filtros entre
    estagios, o tone stack do circuito, EQ fixo de voicing, valvula de potencia (assimetria,
    sag) e ressonancia. Clean/Crunch/Lead sao os canais originais do BundFx (EQ por biquads),
    mantidos iguais para os presets antigos soarem igual.
    Canal Capture: no lugar do pre/power amp simulados toca uma captura NAM (.nam) de um amp real;
    Gain vira o ganho de entrada da captura, Master o volume, e o tone stack continua valendo. */
class AmpModule
{
public:
    // a ordem e o indice salvo nos presets: novos modelos entram so no fim
    enum class Channel { clean = 0, crunch, lead, capture, tweed, usClean, jazz, topBoost, plexi,
                         brit800, fatBrit, smoothOd, markLead, modernHi };
    static constexpr int kNumChannels = 14;

    static const juce::StringArray& channelNames()
    {
        static const juce::StringArray n { "Clean", "Crunch", "Lead", "Capture (NAM)", "Tweed", "US Clean", "Jazz Solid",
                                           "Top Boost", "Plexi", "Brit 800", "Fat Brit", "Smooth OD", "Mark Lead", "Modern Hi-Gain" };
        return n;
    }

    /** Grupos da lista (na ordem exibida). */
    struct Group { const char* name; std::vector<Channel> models; };
    static const std::vector<Group>& groups()
    {
        using C = Channel;
        static const std::vector<Group> g {
            { "Clean",     { C::clean, C::usClean, C::jazz } },
            { "Crunch",    { C::crunch, C::tweed, C::topBoost, C::plexi, C::smoothOd } },
            { "High gain", { C::lead, C::brit800, C::fatBrit, C::markLead, C::modernHi } },
            { "Capture",   { C::capture } } };
        return g;
    }

    static juce::String channelDescription (int ch)
    {
        switch ((Channel) ch)
        {
            case Channel::clean:    return "BundFx clean: neutral, with lots of headroom.";
            case Channel::crunch:   return "BundFx crunch: two gain stages, a general rock crunch.";
            case Channel::lead:     return "BundFx lead: three gain stages with a mid push for solos.";
            case Channel::tweed:    return "1950s American tweed combo: loose, touch-sensitive breakup and no master, so Gain also pushes the power tubes. Blues, roots rock.";
            case Channel::usClean:  return "1960s American clean: sparkling highs, scooped mids, huge headroom. Country, funk, a great pedal platform.";
            case Channel::jazz:     return "1980s solid-state clean: dry, even and quiet; it never breaks up like tubes. Jazz, chorus cleans.";
            case Channel::topBoost: return "British class A combo (EL84): chime and jangle, breaks up early and compresses. 60s British pop, Brian May, The Edge.";
            case Channel::plexi:    return "Late-60s British 100 W head (EL34): open, bright crunch that cleans up with the guitar volume. Classic rock, Hendrix, AC/DC.";
            case Channel::brit800:  return "1980s British master-volume head: tight, aggressive midrange crunch. Hard rock, Slash.";
            case Channel::fatBrit:  return "Thick British midrange with loose, fat lows. Stoner, doom, fuzz-friendly.";
            case Channel::smoothOd: return "Boutique overdrive amp: smooth, vocal sustain with a mid push. Blues and fusion leads.";
            case Channel::markLead: return "Californian cascaded lead: thick, focused mids and singing sustain. For a scooped rhythm, lower Mid. Leads, thrash, prog.";
            case Channel::modernHi: return "1990s rectified high gain: very tight lows, scooped mids, saggy power. Modern metal, drop tunings.";
            default: break;
        }
        return {};
    }

    /** Receita de cada modelo. */
    struct Voicing
    {
        int stages = 2; float gainLo = 8.0f, gainHi = 40.0f;           // dB total do pre-amp (Gain 0..10)
        float inHpHz = 90.0f, brightDb = 0.0f;                          // corte de graves na entrada, brilho (shelf 2,5 kHz)
        std::array<float, 4> stageLpHz { 12000.0f, 9000.0f, 7000.0f, 6000.0f };
        float pushHz = 800.0f, pushDb = 0.0f;                           // realce de medios depois do 1o estagio
        int stack = -1;                                                 // -1 = EQ do BundFx (biquads); senao tone stack
        ToneStack::Parts parts {};
        float post1Hz = 0.0f, post1Db = 0.0f, post1Q = 0.7f;            // EQ fixo de voicing depois do tone stack
        float post2Hz = 0.0f, post2Db = 0.0f, post2Q = 0.7f;
        float powerDrive = 0.0f, gainToPower = 0.0f;                    // dB a mais no power amp (e por ponto de Gain)
        float sag = 0.35f, asym = 0.08f; bool solidState = false;
        float resHz = 105.0f, resDb = 2.5f, outLpHz = 14000.0f;
        float target = 11.0f;                                           // volume alvo (dB do DI) com Gain 0
        std::array<float, 5> measured {};                               // RMS medido (Gain 0, 2.5, 5, 7.5, 10)
    };

    static const Voicing& voicing (Channel ch)
    {
        static const std::array<Voicing, kNumChannels> table = makeVoicings();
        return table[(size_t) juce::jlimit (0, kNumChannels - 1, (int) ch)];
    }

    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate;
        osRate = sampleRate * 4.0;
        using OS = juce::dsp::Oversampling<float>;
        preOs   = std::make_unique<OS> (2, 2, OS::filterHalfBandPolyphaseIIR, true, false);
        powerOs = std::make_unique<OS> (2, 2, OS::filterHalfBandPolyphaseIIR, true, false);
        preOs->initProcessing ((size_t) maxBlockSize);
        mono.assign ((size_t) maxBlockSize, 0.0f);
        preparedBlock = maxBlockSize;
        captureIn.reset (sampleRate, 0.03);
        captureOut.reset (sampleRate, 0.03);
        {
            const juce::SpinLock::ScopedLockType sl (captureLock);
            if (capture != nullptr) capture->prepare (sampleRate, maxBlockSize);
        }
        powerOs->initProcessing ((size_t) maxBlockSize);

        preGain.reset (osRate, 0.03);
        powerGain.reset (osRate, 0.03);
        makeup.reset (sampleRate, 0.05);
        sagAttack  = std::exp (-1.0f / (0.004f * (float) osRate));
        sagRelease = std::exp (-1.0f / (0.150f * (float) osRate));
        for (auto& d : stageDc) d.prepare (osRate);
        powerDc.prepare (osRate);
        toneStack.prepare (sampleRate);
        if (voicing (channel).stack >= 0) toneStack.setParts (voicing (channel).parts);
        updateFilters();
        reset();
    }

    void reset()
    {
        if (preOs) preOs->reset();
        if (powerOs) powerOs->reset();
        inputHp.reset(); bright.reset(); midPush.reset();
        for (auto& f : stageLp) f.reset();
        for (auto& d : stageDc) d.reset();
        bass.reset(); mid.reset(); treble.reset(); presence.reset(); resonance.reset(); outLp.reset();
        post1.reset(); post2.reset(); toneStack.reset();
        powerDc.reset();
        sagEnv = { 0.0f, 0.0f };
        const juce::SpinLock::ScopedTryLockType sl (captureLock);
        if (sl.isLocked() && capture != nullptr) capture->reset();
    }

    /** Troca a captura NAM (fora da thread de audio). Devolve a anterior, para ser destruida
        fora da thread de audio tambem. O modelo ja deve vir preparado na taxa atual. */
    std::unique_ptr<NamModel> swapCapture (std::unique_ptr<NamModel> m)
    {
        const juce::SpinLock::ScopedLockType sl (captureLock);
        std::swap (capture, m);
        hasCapture = capture != nullptr;
        if (capture != nullptr) captureNorm.store (capture->getNormalisationGain());
        return m;
    }
    bool isCaptureLoaded() const noexcept { return hasCapture.load(); }
    double getPreparedRate() const noexcept { return sampleRate; }
    int getPreparedBlock() const noexcept { return preparedBlock; }

    void setParameters (int newChannel, float gain, float bassV, float midV, float trebleV, float presenceV, float masterV)
    {
        auto ch = (Channel) juce::jlimit (0, kNumChannels - 1, newChannel);
        // Capture sem arquivo carregado (ainda carregando, ou o arquivo sumiu): toca o Crunch interno
        if (ch == Channel::capture && ! hasCapture.load()) ch = Channel::crunch;
        if (ch != channel)
        {
            channel = ch;
            if (voicing (ch).stack >= 0) toneStack.setParts (voicing (ch).parts);
            reset();
        }
        const auto& v = voicing (channel);
        knobBass = bassV / 10.0f; knobMid = midV / 10.0f; knobTreble = trebleV / 10.0f;

        bassDb     = (bassV - 5.0f) / 5.0f * 12.0f;
        midDb      = (midV - 5.0f) / 5.0f * 10.0f;
        trebleDb   = (trebleV - 5.0f) / 5.0f * 12.0f;
        presenceDb = presenceV / 10.0f * 9.0f - 2.0f;

        if (channel == Channel::capture)
        {
            // Gain 5 = nivel de referencia; cada ponto = 4 dB (-20..+20). Master 5 = 0 dB (+-12 dB).
            captureIn.setTargetValue (dbToGain ((gain - 5.0f) * 4.0f));
            captureOut.setTargetValue (dbToGain ((masterV - 5.0f) * 2.4f + kCaptureTrimDb) * captureNorm.load());
            updateFilters();
            return;
        }

        const float n = gain / 10.0f;
        numStages = v.stages;
        const float totalDb = v.gainLo + (v.gainHi - v.gainLo) * n;
        preGain.setTargetValue (dbToGain (totalDb / (float) numStages + 4.0f));

        const float m = masterV / 10.0f;
        powerGain.setTargetValue (dbToGain (-14.0f + 26.0f * m + v.powerDrive + v.gainToPower * gain));

        // Equilibrio de volume entre modelos: RMS medido (dB relativo ao DI, master 5) com o
        // BundFxRender --calibrate-amps. O alvo deixa os cleans ~2 dB abaixo dos saturados, e o
        // knob Gain ainda aumenta um pouco o volume (como num amp real), sem saltos de 20 dB.
        const float target = v.target + 0.5f * gain;
        makeup.setTargetValue (calibrating ? 1.0f : dbToGain (target - knobTable (v.measured, gain)));

        updateFilters();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numSamples = buffer.getNumSamples();
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) numSamples);

        if (channel == Channel::capture)
        {
            processCapture (buffer, numCh, numSamples);
            return;
        }

        const auto& v = voicing (channel);
        const bool useBright = v.brightDb != 0.0f, usePush = v.pushDb != 0.0f, ss = v.solidState;

        // Filtros de entrada (taxa normal)
        for (int c = 0; c < numCh; ++c)
        {
            float* d = buffer.getWritePointer (c);
            for (int i = 0; i < numSamples; ++i)
            {
                float x = inputHp.process (d[i], c);
                if (useBright) x = bright.process (x, c);
                d[i] = x;
            }
        }

        // --- Pre-amp (4x) ---
        {
            auto os = preOs->processSamplesUp (block);
            const int n = (int) os.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const float g = preGain.getNextValue();
                for (int c = 0; c < numCh; ++c)
                {
                    float* d = os.getChannelPointer ((size_t) c);
                    float x = d[i];
                    for (int s = 0; s < numStages; ++s)
                    {
                        x = ss ? std::tanh (x * g) : triode (x * g);
                        x = stageDc[(size_t) s].process (x, c);
                        x = stageLp[(size_t) s].lowPass (x, c);
                        if (usePush && s == 0) x = midPush.process (x, c);
                    }
                    d[i] = x * 0.5f;
                }
            }
            preOs->processSamplesDown (block);
        }

        // --- Tone stack (taxa normal) ---
        if (v.stack < 0)
        {
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                for (int i = 0; i < numSamples; ++i)
                    d[i] = treble.process (mid.process (bass.process (d[i], c), c), c);
            }
        }
        else
        {
            toneStack.set (knobTreble, knobMid, knobBass);
            const bool p1 = v.post1Db != 0.0f, p2 = v.post2Db != 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                for (int i = 0; i < numSamples; ++i)
                {
                    float x = toneStack.process (d[i], c);
                    if (p1) x = post1.process (x, c);
                    if (p2) x = post2.process (x, c);
                    d[i] = x;
                }
            }
        }

        // --- Power amp (4x) com sag ---
        {
            auto os = powerOs->processSamplesUp (block);
            const int n = (int) os.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const float g = powerGain.getNextValue();
                for (int c = 0; c < numCh; ++c)
                {
                    float* d = os.getChannelPointer ((size_t) c);
                    float x = d[i] * g;
                    const float level = std::abs (x);
                    auto& env = sagEnv[(size_t) c];
                    env = level + (level > env ? sagAttack : sagRelease) * (env - level);
                    x = x / (1.0f + v.sag * env);            // a fonte "cede" com sinal alto
                    x = std::tanh (x + v.asym * x * x);      // push-pull levemente assimetrico
                    d[i] = powerDc.process (x, c) * 0.8f;
                }
            }
            powerOs->processSamplesDown (block);
        }

        // Presence / ressonancia do transformador + equilibrio de volume entre canais
        for (int i = 0; i < numSamples; ++i)
        {
            const float g = makeup.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                d[i] = outLp.process (presence.process (resonance.process (d[i], c), c), c) * g;
            }
        }
    }

    /** Volume extra das capturas (dB), medido com DIs reais para ficar perto dos canais internos. */
    static constexpr float kCaptureTrimDb = -1.0f;

    /** Sem o equilibrio de volume: para medir as tabelas (BundFxRender --calibrate-amps). */
    void setCalibrating (bool c) noexcept { calibrating = c; }

private:
    void processCapture (juce::AudioBuffer<float>& buffer, int numCh, int numSamples)
    {
        const juce::SpinLock::ScopedTryLockType sl (captureLock);
        if (! sl.isLocked() || capture == nullptr || numSamples > preparedBlock)
        {
            buffer.clear();   // so no instante da troca de captura
            return;
        }

        // A captura e mono: soma os canais, toca o modelo e copia para os dois lados
        float* m = mono.data();
        for (int i = 0; i < numSamples; ++i)
        {
            float x = buffer.getSample (0, i);
            if (numCh > 1) x = 0.5f * (x + buffer.getSample (1, i));
            m[i] = inputHp.process (x, 0) * captureIn.getNextValue();
        }
        capture->process (m, m, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            float x = treble.process (mid.process (bass.process (m[i], 0), 0), 0);
            x = presence.process (x, 0) * captureOut.getNextValue();
            m[i] = std::isfinite (x) ? x : 0.0f;
        }
        for (int c = 0; c < numCh; ++c)
            buffer.copyFrom (c, 0, m, numSamples);
    }

    static float triode (float x) noexcept
    {
        // Lado positivo satura antes (corrente de grade), negativo corta de forma mais suave.
        return x >= 0.0f ? std::tanh (x) : std::tanh (0.75f * x) / 0.75f * 0.9f;
    }

    void updateFilters()
    {
        using T = Biquad::Type;
        const auto& v = voicing (channel);
        inputHp.set (T::highPass, sampleRate, v.inHpHz, 0.7f);
        bright.set (T::highShelf, sampleRate, 2500.0f, 0.7f, v.brightDb);
        midPush.set (T::peak, osRate, v.pushHz, 0.7f, v.pushDb);

        for (size_t s = 0; s < stageLp.size(); ++s)
            stageLp[s].setLowPass (osRate, v.stageLpHz[s]);

        bass.set (T::lowShelf, sampleRate, 120.0f, 0.7f, bassDb);
        mid.set (T::peak, sampleRate, 650.0f, 0.8f, midDb);
        treble.set (T::highShelf, sampleRate, 2800.0f, 0.7f, trebleDb);
        if (v.post1Db != 0.0f) post1.set (T::peak, sampleRate, v.post1Hz, v.post1Q, v.post1Db);
        if (v.post2Db != 0.0f) post2.set (T::peak, sampleRate, v.post2Hz, v.post2Q, v.post2Db);
        presence.set (T::highShelf, sampleRate, 3800.0f, 0.7f, presenceDb);
        resonance.set (T::peak, sampleRate, v.resHz, 1.0f, v.resDb);
        outLp.set (T::lowPass, sampleRate, v.outLpHz, 0.7f);
    }

    static std::array<Voicing, kNumChannels> makeVoicings()
    {
        std::array<Voicing, kNumChannels> t {};
        auto at = [&t] (Channel c) -> Voicing& { return t[(size_t) c]; };
        constexpr double k = 1.0e3, M = 1.0e6, n = 1.0e-9, p = 1.0e-12;

        // --- canais originais (iguais as versoes anteriores) ---
        { auto& v = at (Channel::clean);  v.stages = 1; v.gainLo = -6;  v.gainHi = 18; v.inHpHz = 60;  v.brightDb = 4; v.target = 9;
          v.measured = { -9.2f, -3.5f, 1.9f, 6.7f, 10.5f }; }
        { auto& v = at (Channel::crunch); v.stages = 2; v.gainLo = 8;   v.gainHi = 40; v.inHpHz = 90;
          v.measured = { 4.6f, 10.2f, 14.1f, 16.6f, 18.1f }; }
        { auto& v = at (Channel::lead);   v.stages = 3; v.gainLo = 20;  v.gainHi = 58; v.inHpHz = 140; v.pushDb = 4;
          v.measured = { 14.4f, 17.1f, 18.6f, 19.2f, 19.6f }; }
        { auto& v = at (Channel::capture); v.inHpHz = 25; }

        // --- modelos com o tone stack do circuito ---
        { auto& v = at (Channel::tweed); v.measured = { -0.8f, 7.8f, 14.2f, 18.4f, 21.0f };
             // 5F6-A: sem master, o Gain tambem empurra a potencia; sag grande
          v.stages = 2; v.gainLo = 0; v.gainHi = 34; v.inHpHz = 40; v.stageLpHz = { 8000, 6500, 6000, 6000 };
          v.stack = 0; v.parts = { 250*k, 1*M, 25*k, 56*k, 250*p, 20*n, 20*n };
          v.powerDrive = 2; v.gainToPower = 0.8f; v.sag = 0.6f; v.asym = 0.06f; v.resHz = 100; v.resDb = 2; v.outLpHz = 9000; }
        { auto& v = at (Channel::usClean); v.measured = { -8.8f, -3.1f, 2.5f, 7.5f, 11.5f };
           // AB763: muito headroom, medios cavados, brilho
          v.stages = 1; v.gainLo = -10; v.gainHi = 14; v.inHpHz = 50; v.brightDb = 5; v.stageLpHz = { 14000, 12000, 9000, 6000 };
          v.stack = 1; v.parts = { 250*k, 250*k, 10*k, 100*k, 250*p, 100*n, 47*n };
          v.powerDrive = -3; v.sag = 0.2f; v.asym = 0.04f; v.resHz = 100; v.resDb = 2; v.outLpHz = 15000; v.target = 9; }
        { auto& v = at (Channel::jazz); v.measured = { -15.5f, -10.1f, -4.8f, 0.2f, 4.5f };
              // transistor: simetrico, sem sag, plano
          v.stages = 1; v.gainLo = -8; v.gainHi = 14; v.inHpHz = 40; v.brightDb = 2; v.stageLpHz = { 16000, 12000, 9000, 6000 };
          // EQ ativo (como nos amps transistorizados): Bass/Mid/Treble de +-12 dB, plano no meio
          v.stack = -1;
          v.powerDrive = -4; v.sag = 0.0f; v.asym = 0.0f; v.solidState = true; v.resDb = 0; v.outLpHz = 16000; v.target = 9; }
        { auto& v = at (Channel::topBoost); v.measured = { 6.6f, 11.7f, 15.2f, 17.4f, 18.9f };
          // classe A com EL84: chime, quebra cedo e comprime
          v.stages = 2; v.gainLo = 0; v.gainHi = 30; v.inHpHz = 80; v.brightDb = 5; v.stageLpHz = { 12000, 10000, 7000, 6000 };
          v.stack = 3; v.parts = { 1*M, 1*M, 10*k, 100*k, 50*p, 22*n, 22*n };
          v.powerDrive = 4; v.sag = 0.5f; v.asym = 0.15f; v.resHz = 120; v.resDb = 1.5f; v.outLpHz = 12000; }
        { auto& v = at (Channel::plexi); v.measured = { 6.5f, 12.1f, 15.9f, 18.2f, 19.5f };
             // 1959: canais em ponte, EL34, aberto e brilhante
          v.stages = 2; v.gainLo = 6; v.gainHi = 40; v.inHpHz = 70; v.brightDb = 3; v.stageLpHz = { 10000, 8000, 7000, 6000 };
          v.stack = 4; v.parts = { 250*k, 1*M, 25*k, 33*k, 270*p, 22*n, 22*n };
          v.powerDrive = 3; v.sag = 0.4f; v.asym = 0.1f; v.outLpHz = 13000; }
        { auto& v = at (Channel::brit800); v.measured = { 12.3f, 15.4f, 17.2f, 18.2f, 18.8f };
           // pre em cascata com master: medios agressivos, grave firme
          v.stages = 3; v.gainLo = 16; v.gainHi = 50; v.inHpHz = 110; v.brightDb = 2; v.stageLpHz = { 10000, 8000, 6500, 6000 };
          v.pushHz = 1000; v.pushDb = 2; v.stack = 5; v.parts = { 220*k, 1*M, 22*k, 33*k, 470*p, 22*n, 22*n };
          v.sag = 0.3f; v.asym = 0.1f; v.outLpHz = 12000; }
        { auto& v = at (Channel::fatBrit); v.measured = { 13.8f, 17.0f, 18.9f, 20.0f, 20.6f };
           // medios gordos, grave solto
          v.stages = 3; v.gainLo = 14; v.gainHi = 46; v.inHpHz = 70; v.stageLpHz = { 8000, 7000, 6000, 6000 };
          v.pushHz = 500; v.pushDb = 4; v.stack = 6; v.parts = { 250*k, 1*M, 25*k, 47*k, 500*p, 22*n, 47*n };
          v.post1Hz = 500; v.post1Db = 2;
          v.powerDrive = 2; v.sag = 0.45f; v.asym = 0.1f; v.outLpHz = 10000; }
        { auto& v = at (Channel::smoothOd); v.measured = { 13.5f, 16.6f, 18.4f, 19.3f, 19.8f };
          // overdrive boutique: realce de medios, agudos macios
          v.stages = 3; v.gainLo = 14; v.gainHi = 48; v.inHpHz = 90; v.brightDb = 1; v.stageLpHz = { 9000, 7000, 5500, 6000 };
          v.pushHz = 1000; v.pushDb = 5; v.stack = 7; v.parts = { 250*k, 250*k, 25*k, 100*k, 470*p, 22*n, 22*n };
          v.sag = 0.3f; v.asym = 0.05f; v.outLpHz = 11000; }
        { auto& v = at (Channel::markLead); v.measured = { 15.2f, 17.1f, 18.0f, 18.4f, 18.6f };
          // lead em cascata focado nos medios (sem o EQ grafico em V, que no amp e opcional): agudos
          // macios entre os estagios, realce em 750 Hz e o fizz acima de 3,5 kHz domado
          v.stages = 4; v.gainLo = 22; v.gainHi = 58; v.inHpHz = 120; v.brightDb = 1; v.stageLpHz = { 9500, 7500, 6000, 5500 };
          v.pushHz = 750; v.pushDb = 6; v.stack = 8; v.parts = { 220*k, 1*M, 22*k, 33*k, 470*p, 22*n, 22*n };
          v.post1Hz = 3800; v.post1Db = -2; v.post1Q = 0.7f;
          v.sag = 0.2f; v.asym = 0.05f; v.outLpHz = 11000; }
        { auto& v = at (Channel::modernHi); v.measured = { 15.4f, 16.8f, 17.5f, 17.9f, 18.1f };
          // retificado: grave muito firme, medios cavados, potencia com sag
          v.stages = 4; v.gainLo = 26; v.gainHi = 62; v.inHpHz = 150; v.brightDb = 2; v.stageLpHz = { 11000, 9000, 7000, 6000 };
          v.stack = 9; v.parts = { 250*k, 1*M, 25*k, 47*k, 500*p, 22*n, 22*n };
          v.post1Hz = 600; v.post1Db = -5; v.post1Q = 0.6f; v.post2Hz = 100; v.post2Db = 3; v.post2Q = 0.8f;
          v.powerDrive = 1; v.sag = 0.5f; v.asym = 0.06f; v.resHz = 90; v.resDb = 3; v.outLpHz = 12000; }
        return t;
    }

    double sampleRate = 44100.0, osRate = 176400.0;
    Channel channel = Channel::crunch;
    int numStages = 2;
    float bassDb = 0, midDb = 0, trebleDb = 0, presenceDb = 0;
    float knobBass = 0.5f, knobMid = 0.5f, knobTreble = 0.5f;
    bool calibrating = false;
    float sagAttack = 0, sagRelease = 0;
    std::array<float, 2> sagEnv {};

    std::unique_ptr<juce::dsp::Oversampling<float>> preOs, powerOs;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> preGain { 1.0f }, powerGain { 1.0f }, makeup { 1.0f };

    Biquad inputHp, bright, midPush;
    std::array<OnePole, 4> stageLp;
    std::array<DCBlocker, 4> stageDc;
    DCBlocker powerDc;
    Biquad bass, mid, treble, presence, resonance, outLp, post1, post2;
    ToneStack toneStack;

    // captura NAM
    juce::SpinLock captureLock;
    std::unique_ptr<NamModel> capture;
    std::atomic<bool> hasCapture { false };
    std::atomic<float> captureNorm { 1.0f };
    int preparedBlock = 0;
    std::vector<float> mono;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> captureIn { 1.0f }, captureOut { 1.0f };
};
} // namespace timbre
