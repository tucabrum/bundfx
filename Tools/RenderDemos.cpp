// BundFxRender: passa uma guitarra (sintetizada ou um WAV de DI seu) por cada preset do BundFx,
// exporta um WAV por preset e mede niveis, clipping, ruido e desempenho.
//
// Uso:  BundFxRender.exe [--di arquivo_di.wav [--raw]] [--ir arquivo_ir.wav] [--out pasta] [--test]

#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include "Engine/GuitarProcessor.h"
#include "UI/MainComponent.h"
#include "Engine/RecordingExport.h"

using namespace timbre;

//==============================================================================
/** Corda dedilhada por modelo fisico (Karplus-Strong estendido) com captador magnetico. */
class GuitarSynth
{
public:
    explicit GuitarSynth (double sr) : sampleRate (sr) {}

    struct Note { double start; int midi; double duration; float velocity; bool palmMute; };

    juce::AudioBuffer<float> render (const std::vector<Note>& notes, double totalSeconds)
    {
        const int total = (int) (totalSeconds * sampleRate);
        juce::AudioBuffer<float> out (1, total);
        out.clear();
        juce::Random rng (42);

        for (const auto& n : notes)
            renderNote (n, out.getWritePointer (0), total, rng);

        // resposta de um captador single/humbucker: ressonancia ~3,4 kHz e queda acima
        Biquad res, lp, hp;
        res.set (Biquad::Type::peak, sampleRate, 3400.0f, 2.2f, 5.0f);
        lp.set (Biquad::Type::lowPass, sampleRate, 5200.0f, 0.75f);
        hp.set (Biquad::Type::highPass, sampleRate, 60.0f, 0.7f);
        float* d = out.getWritePointer (0);
        for (int i = 0; i < total; ++i)
            d[i] = hp.process (lp.process (res.process (d[i], 0), 0), 0);

        // nivel tipico de DI numa interface com ganho bem ajustado: pico em -8 dBFS
        const float peak = out.getMagnitude (0, total);
        if (peak > 0.0f) out.applyGain (dbToGain (-8.0f) / peak);
        return out;
    }

private:
    void renderNote (const Note& n, float* dest, int total, juce::Random& rng)
    {
        const double f = 440.0 * std::pow (2.0, (n.midi - 69) / 12.0);
        const double period = sampleRate / f;
        const int N = (int) std::floor (period - 0.5);
        const double frac = period - 0.5 - N;
        const float apC = (float) ((1.0 - frac) / (1.0 + frac));  // allpass de afinacao fina

        const float t60 = n.palmMute ? 0.12f : juce::jmap ((float) n.midi, 40.0f, 76.0f, 7.0f, 2.5f);
        const float loopGain = std::pow (10.0f, -3.0f / ((float) f * t60));
        const float bright = n.palmMute ? 0.25f : 0.55f + 0.35f * n.velocity;

        // excitacao: ruido filtrado + posicao da palheta (filtro pente)
        std::vector<float> line ((size_t) N + 2, 0.0f);
        float lpState = 0.0f;
        std::vector<float> exc ((size_t) N);
        for (int i = 0; i < N; ++i)
        {
            const float w = rng.nextFloat() * 2.0f - 1.0f;
            lpState += bright * (w - lpState);
            exc[(size_t) i] = lpState;
        }
        const int pickOffset = juce::jmax (1, (int) (0.13 * N));
        for (int i = 0; i < N; ++i)
            line[(size_t) i] = exc[(size_t) i] - (i >= pickOffset ? exc[(size_t) (i - pickOffset)] : 0.0f);

        const int start = (int) (n.start * sampleRate);
        const int noteLen = (int) (n.duration * sampleRate);
        const int releaseLen = (int) (0.04 * sampleRate);
        int pos = 0;
        float prev = 0.0f, apX1 = 0.0f, apY1 = 0.0f;
        const float amp = 0.6f * n.velocity;

        for (int i = 0; i < noteLen + releaseLen && start + i < total; ++i)
        {
            const float y = line[(size_t) pos];
            // filtro de perda (media de dois pontos) + ganho de decaimento
            float s = loopGain * (0.5f * (y + prev));
            prev = y;
            if (i > noteLen) s *= 0.995f;  // dedo abafando a corda
            // allpass fracionario
            const float ap = apC * s + apX1 - apC * apY1;
            apX1 = s; apY1 = ap;
            line[(size_t) pos] = ap;
            pos = (pos + 1) % N;

            float env = 1.0f;
            if (i > noteLen) env = 1.0f - (float) (i - noteLen) / (float) releaseLen;
            dest[start + i] += y * amp * env;
        }
    }

    double sampleRate;
};

static std::vector<GuitarSynth::Note> demoSong()
{
    std::vector<GuitarSynth::Note> notes;
    auto strum = [&] (double t, std::initializer_list<int> midis, double dur, float vel, bool mute = false, double spread = 0.012)
    {
        int k = 0;
        for (int m : midis) notes.push_back ({ t + spread * k++, m, dur, vel, mute });
    };

    // 1) acordes abertos: Mi maior e La maior
    strum (0.0, { 40, 47, 52, 56, 59, 64 }, 2.2, 0.8f);
    strum (2.4, { 45, 52, 57, 61, 64 }, 2.0, 0.75f);

    // 2) riff com palm mute + power chords (140 bpm)
    const double e = 60.0 / 140.0 / 2.0;
    double t = 4.7;
    for (int rep = 0; rep < 2; ++rep)
    {
        for (int i = 0; i < 4; ++i) { notes.push_back ({ t, 40, e * 0.8, 0.85f, true }); t += e; }
        strum (t, { 40, 47, 52 }, e * 1.8, 0.95f, false, 0.006); t += e * 2;
        strum (t, { 43, 50, 55 }, e * 1.8, 0.95f, false, 0.006); t += e * 2;
        strum (t, { 45, 52, 57 }, e * 3.6, 0.95f, false, 0.006); t += e * 4;
    }

    // 3) frase solo (pentatonica de La menor, casa 12-17)
    t += 0.3;
    const int line[] = { 69, 72, 74, 76, 79, 76, 74, 72 };
    for (int m : line) { notes.push_back ({ t, m, 0.26, 0.9f, false }); t += 0.28; }
    notes.push_back ({ t, 69, 1.6, 0.95f, false });
    return notes;
}

//==============================================================================
struct Stats { float peakDb, rmsDb, tailRmsDb; int clipped; bool finite; double renderSecs; };

static juce::File outFolder (const juce::StringArray& args)
{
    const int i = args.indexOf ("--out");
    if (i >= 0 && i + 1 < args.size()) return juce::File::getCurrentWorkingDirectory().getChildFile (args[i + 1]);
    return GuitarProcessor::getAppFolder().getChildFile ("Demos");
}

static bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buf, double sr)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    if (stream == nullptr) return false;
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                   .withSampleRate (sr)
                                                   .withNumChannels (buf.getNumChannels())
                                                   .withBitsPerSample (24));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
}

static Stats analyse (const juce::AudioBuffer<float>& b, double sr, double renderSecs)
{
    Stats s {};
    s.finite = true;
    double sumSq = 0, tailSq = 0;
    float peak = 0;
    const int n = b.getNumSamples();
    const int tailStart = n - (int) (0.4 * sr);
    for (int c = 0; c < b.getNumChannels(); ++c)
    {
        const float* d = b.getReadPointer (c);
        for (int i = 0; i < n; ++i)
        {
            const float x = d[i];
            if (! std::isfinite (x)) { s.finite = false; continue; }
            peak = std::max (peak, std::abs (x));
            sumSq += (double) x * x;
            if (i >= tailStart) tailSq += (double) x * x;
            if (std::abs (x) >= 0.999f) ++s.clipped;
        }
    }
    const double count = (double) n * b.getNumChannels();
    s.peakDb = gainToDb (peak);
    s.rmsDb = gainToDb ((float) std::sqrt (sumSq / count));
    s.tailRmsDb = gainToDb ((float) std::sqrt (tailSq / ((double) (n - tailStart) * b.getNumChannels())));
    s.renderSecs = renderSecs;
    return s;
}

static juce::AudioBuffer<float> runThrough (GuitarProcessor& proc, const juce::AudioBuffer<float>& di, double sr, double& seconds)
{
    constexpr int block = 128;
    juce::AudioBuffer<float> io (2, block);
    juce::MidiBuffer midi;

    // aquecimento: deixa o IR do gabinete ser carregado e zera as caudas
    proc.prepareToPlay (sr, block);
    proc.updateCabImpulseNow();
    juce::Thread::sleep (400);
    for (int i = 0; i < (int) (sr / block); ++i) { io.clear(); proc.processBlock (io, midi); }

    juce::AudioBuffer<float> out (2, di.getNumSamples());
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int pos = 0; pos < di.getNumSamples(); pos += block)
    {
        const int n = juce::jmin (block, di.getNumSamples() - pos);
        juce::AudioBuffer<float> view (io.getArrayOfWritePointers(), 2, n);
        view.copyFrom (0, 0, di, 0, pos, n);
        view.copyFrom (1, 0, di, 0, pos, n);
        proc.processBlock (view, midi);
        out.copyFrom (0, pos, view, 0, 0, n);
        out.copyFrom (1, pos, view, 1, 0, n);
    }
    seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    return out;
}

//==============================================================================
// Testes de modulo isolado: medem o que cada efeito realmente faz.
static float rmsOf (const juce::AudioBuffer<float>& b, int start, int len)
{
    double s = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = start; i < start + len; ++i) s += (double) b.getSample (c, i) * b.getSample (c, i);
    return (float) std::sqrt (s / ((double) len * b.getNumChannels()));
}

template <typename Module>
static void processInBlocks (Module& m, juce::AudioBuffer<float>& buf, int block = 128)
{
    for (int pos = 0; pos < buf.getNumSamples(); pos += block)
    {
        const int n = juce::jmin (block, buf.getNumSamples() - pos);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), buf.getNumChannels(), pos, n);
        m.process (view);
    }
}

static float toneLevel (const float* x, int n, double sr, double hz);
static float bandDb (const juce::AudioBuffer<float>& ir, int ch, double sr, double lo, double hi);

static int runModuleTests (const juce::StringArray& args)
{
    constexpr double sr = 44100.0;
    const int sec = (int) sr;
    int failures = 0;
    auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << "  " << (ok ? "ok    " : "FALHOU") << "  " << what << "\n";
        if (! ok) ++failures;
    };

    // ---------------- Reverb: RT60 (integracao de Schroeder) e nivel do sinal molhado ----------------
    std::cout << "== Reverb (decay ajustado = 2.0 s) ==\n";
    const char* types[] = { "Room", "Hall", "Plate", "Spring" };
    for (int t = 0; t < 4; ++t)
    {
        ReverbModule rev;
        rev.prepare (sr, 128);
        rev.setParameters (t, 2.0f, 0.0f, 5.0f, 6.0f, 100.0f);
        rev.reset();

        juce::AudioBuffer<float> b (2, 6 * sec);
        b.clear();
        b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f);
        processInBlocks (rev, b);
        b.setSample (0, 0, 0.0f); b.setSample (1, 0, 0.0f);  // remove o seco

        std::vector<double> e ((size_t) b.getNumSamples());
        for (int i = 0; i < b.getNumSamples(); ++i)
            e[(size_t) i] = (double) b.getSample (0, i) * b.getSample (0, i) + (double) b.getSample (1, i) * b.getSample (1, i);
        std::vector<double> sch (e.size());
        double acc = 0;
        for (int i = (int) e.size() - 1; i >= 0; --i) { acc += e[(size_t) i]; sch[(size_t) i] = acc; }
        auto timeAt = [&] (double dbDown)
        {
            for (size_t i = 0; i < sch.size(); ++i)
                if (10.0 * std::log10 (sch[i] / sch[0] + 1e-30) <= -dbDown) return (double) i / sr;
            return -1.0;
        };
        const double t5 = timeAt (5), t25 = timeAt (25);
        const double rt60 = (t25 - t5) * 3.0;

        // nivel: ruido de entrada a mix 100% -> quanto do molhado sai em relacao ao seco
        ReverbModule rev2;
        rev2.prepare (sr, 128);
        rev2.setParameters (t, 2.0f, 0.0f, 5.0f, 6.0f, 100.0f);
        rev2.reset();
        juce::AudioBuffer<float> n (2, 4 * sec), dry (2, 4 * sec);
        juce::Random rng (7);
        for (int i = 0; i < n.getNumSamples(); ++i) { const float v = (rng.nextFloat() * 2 - 1) * 0.1f; n.setSample (0, i, v); n.setSample (1, i, v); }
        dry.makeCopyOf (n);
        processInBlocks (rev2, n);
        for (int c = 0; c < 2; ++c) n.addFrom (c, 0, dry, c, 0, n.getNumSamples(), -1.0f);
        const float wetDb = gainToDb (rmsOf (n, 2 * sec, sec) / rmsOf (dry, 2 * sec, sec));

        std::cout << "  " << juce::String (types[t]).paddedRight (' ', 6) << " RT60 medido = " << juce::String (rt60, 2)
                  << " s   molhado/seco (mix 100%) = " << juce::String (wetDb, 1) << " dB\n";
    }

    // ---------------- Delay: posicao e nivel dos ecos ----------------
    std::cout << "\n== Delay (300 ms, feedback 50%, mix 100%) ==\n";
    const char* dmodes[] = { "Digital", "Analogico", "Ping-Pong" };
    for (int m = 0; m < 3; ++m)
    {
        DelayModule d;
        d.prepare (sr, 128);
        d.setParameters (m, 300.0f, 50.0f, 100.0f, 10.0f, 0.0f);
        d.reset();
        d.setParameters (m, 300.0f, 50.0f, 100.0f, 10.0f, 0.0f);
        juce::AudioBuffer<float> b (2, 2 * sec);
        b.clear();
        // um "click" curto de banda media (evita o HPF/LPF do feedback distorcer a medida)
        for (int i = 0; i < 64; ++i) { const float v = std::sin (2.0f * kPi * 1000.0f * (float) i / (float) sr) * 0.5f; b.setSample (0, i, v); b.setSample (1, i, v); }
        processInBlocks (d, b);
        std::cout << "  " << juce::String (dmodes[m]).paddedRight (' ', 10);
        for (int echo = 1; echo <= 3; ++echo)
        {
            const int centre = (int) (0.3 * echo * sr);
            float pL = 0, pR = 0;
            for (int i = centre - 400; i < centre + 800; ++i) { pL = std::max (pL, std::abs (b.getSample (0, i))); pR = std::max (pR, std::abs (b.getSample (1, i))); }
            std::cout << "  eco" << echo << " L " << juce::String (gainToDb (pL / 0.5f), 1) << " / R " << juce::String (gainToDb (pR / 0.5f), 1) << " dB";
        }
        std::cout << "\n";
    }

    // ---------------- Amp e Drive: volume de saida por canal/ganho (com a guitarra sintetizada) ----------------
    GuitarSynth synth (sr);
    auto di = synth.render (demoSong(), 14.0);
    juce::AudioBuffer<float> di2 (2, di.getNumSamples());
    di2.copyFrom (0, 0, di, 0, 0, di.getNumSamples());
    di2.copyFrom (1, 0, di, 0, 0, di.getNumSamples());
    const float diRms = rmsOf (di2, 0, di2.getNumSamples());
    std::cout << "\n== Amp: RMS de saida (dB relativo ao DI) | bass/mid/treble/presence/master = 5 ==\n"
              << "                   gain:   0      2.5     5      7.5     10   | sem equilibrio (tabela measured)\n";
    {
        juce::String table;
        auto measureAmp = [&] (int ch, float g, bool raw)
        {
            AmpModule amp;
            amp.setCalibrating (raw);
            amp.prepare (sr, 128);
            amp.setParameters (ch, g, 5, 5, 5, 5, 5);
            amp.reset();
            juce::AudioBuffer<float> b; b.makeCopyOf (di2);
            processInBlocks (amp, b);
            return gainToDb (rmsOf (b, 0, b.getNumSamples()) / diRms);
        };
        float legacyWorst = 0.0f, balanceWorst = 0.0f;
        juce::String balanceWho;
        for (int ch = 0; ch < AmpModule::kNumChannels; ++ch)
        {
            if (ch == (int) AmpModule::Channel::capture) continue;
            const auto& v = AmpModule::voicing ((AmpModule::Channel) ch);
            juce::String line = "  " + AmpModule::channelNames()[ch].paddedRight (' ', 20);
            juce::String rawLine;
            table << "  " << AmpModule::channelNames()[ch] << ": v.measured = { ";
            int k = 0;
            for (float g : { 0.0f, 2.5f, 5.0f, 7.5f, 10.0f })
            {
                const float with = measureAmp (ch, g, false), raw = measureAmp (ch, g, true);
                line << juce::String (with, 1).paddedLeft (' ', 7);
                rawLine << juce::String (raw, 1).paddedLeft (' ', 6);
                table << juce::String (raw, 1) << "f" << (k < 4 ? ", " : " };\n");
                if (ch <= 2) legacyWorst = std::max (legacyWorst, std::abs (raw - v.measured[(size_t) k]));
                const float dev = std::abs (with - (v.target + 0.5f * g));
                if (dev > balanceWorst) { balanceWorst = dev; balanceWho = AmpModule::channelNames()[ch] + " gain " + juce::String (g, 1); }
                ++k;
            }
            std::cout << line << "   |" << rawLine << "\n";
        }
        if (args.contains ("--calibrate-amps"))
        {
            std::cout << "\nTabelas para o AmpModule (measured):\n" << table;
            // corpo de cada modelo (Gain 6, knobs em 5): energia 400-1200 Hz contra 2-5 kHz, e centroide
            std::cout << "\nCorpo (dB medios - agudos) e centroide espectral (Hz), Gain 6:\n";
            for (int ch = 0; ch < AmpModule::kNumChannels; ++ch)
            {
                if (ch == (int) AmpModule::Channel::capture) continue;
                AmpModule amp;
                amp.prepare (sr, 128);
                amp.setParameters (ch, 6, 5, 5, 5, 5, 5);
                amp.reset();
                juce::AudioBuffer<float> b; b.makeCopyOf (di2);
                processInBlocks (amp, b);
                constexpr int order = 13, size = 1 << order;
                juce::dsp::FFT fft (order);
                std::vector<double> power (size / 2, 0.0);
                std::vector<float> frame (size * 2);
                for (int pos = 0; pos + size < b.getNumSamples(); pos += size / 2)
                {
                    for (int i = 0; i < size; ++i)
                        frame[(size_t) i] = b.getSample (0, pos + i) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));
                    std::fill (frame.begin() + size, frame.end(), 0.0f);
                    fft.performFrequencyOnlyForwardTransform (frame.data());
                    for (int k = 0; k < size / 2; ++k) power[(size_t) k] += (double) frame[(size_t) k] * frame[(size_t) k];
                }
                double mids = 0, highs = 0, num = 0, den = 0;
                for (int k = 1; k < size / 2; ++k)
                {
                    const double hz = k * sr / size;
                    if (hz >= 400 && hz <= 1200) mids += power[(size_t) k];
                    if (hz >= 2000 && hz <= 5000) highs += power[(size_t) k];
                    if (hz >= 80 && hz <= 8000) { num += hz * power[(size_t) k]; den += power[(size_t) k]; }
                }
                std::cout << "  " << AmpModule::channelNames()[ch].paddedRight (' ', 18) << juce::String (10.0 * std::log10 (mids / highs), 1).paddedLeft (' ', 7)
                          << juce::String (juce::roundToInt (num / den)).paddedLeft (' ', 8) << "\n";
            }
        }
        check (legacyWorst < 0.3f, "Amp: Clean/Crunch/Lead soam como antes (diferenca maxima " + juce::String (legacyWorst, 2) + " dB das tabelas originais)");
        check (balanceWorst < 1.5f, "Amp: volume equilibrado entre os " + juce::String (AmpModule::kNumChannels - 1)
                                    + " modelos (desvio maximo " + juce::String (balanceWorst, 1) + " dB, " + balanceWho + ")");

        // tone stack de cada modelo: cada knob mexe na sua faixa; knobs em 5 ~ 0 dB no meio da faixa
        bool knobsOk = true;
        juce::String knobDetail;
        for (int ch = 0; ch < AmpModule::kNumChannels; ++ch)
        {
            const auto& v = AmpModule::voicing ((AmpModule::Channel) ch);
            if (v.stack < 0) continue;
            ToneStack ts;
            ts.prepare (sr);
            ts.setParts (v.parts);
            auto db = [&] (double hz, double t, double m, double l) { return 20.0 * std::log10 (ts.magnitude (hz, t, m, l) * ts.getNorm()); };
            const double bassRange = db (80, .5, .5, 1) - db (80, .5, .5, 0);
            const double trebRange = db (5000, 1, .5, .5) - db (5000, 0, .5, .5);
            const double midRange  = db (600, .5, 1, .5) - db (600, .5, 0, .5);
            const double noon      = db (1000, .5, .5, .5);
            const bool ok = bassRange > 3.0 && trebRange > 4.0 && midRange > 2.0 && std::abs (noon) < 9.0;
            knobsOk = knobsOk && ok;
            knobDetail << AmpModule::channelNames()[ch] << " " << juce::roundToInt (bassRange) << "/" << juce::roundToInt (midRange)
                       << "/" << juce::roundToInt (trebRange) << (ok ? "" : " (!)") << "; ";
        }
        check (knobsOk, "Amp: tone stack de cada modelo, faixa em dB de Bass/Mid/Treble: " + knobDetail);

        // carater: quanto cada modelo distorce um acorde tocado com forca (energia fora das notas)
        auto distortion = [&] (int ch, float gain)
        {
            AmpModule amp;
            amp.setCalibrating (true);
            amp.prepare (sr, 128);
            amp.setParameters (ch, gain, 5, 5, 5, 5, 5);
            amp.reset();
            const int len = (int) sr;
            juce::AudioBuffer<float> b (2, len);
            for (int i = 0; i < len; ++i)
            {
                const float x = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr);
                b.setSample (0, i, x); b.setSample (1, i, x);
            }
            processInBlocks (amp, b);
            // THD aproximado: energia total menos a da fundamental (correlacao com seno/cosseno de 220 Hz)
            double sc = 0, cc = 0, tot = 0;
            for (int i = len / 2; i < len; ++i)
            {
                const double y = b.getSample (0, i), ph = 2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr;
                sc += y * std::sin (ph); cc += y * std::cos (ph); tot += y * y;
            }
            const double n = len / 2, fund = 2.0 * (sc * sc + cc * cc) / n;
            return std::sqrt (std::max (0.0, tot - fund) / std::max (1.0e-12, fund)) * 100.0;
        };
        using C = AmpModule::Channel;
        const double usClean = distortion ((int) C::usClean, 3), jazz = distortion ((int) C::jazz, 3),
                     plexi = distortion ((int) C::plexi, 6), modern = distortion ((int) C::modernHi, 6), mark = distortion ((int) C::markLead, 6);
        check (usClean < 8 && jazz < 8 && plexi > usClean * 2 && modern > plexi && mark > plexi,
               "Amp: carater (THD de uma nota forte): US Clean " + juce::String (usClean, 1) + "%, Jazz Solid " + juce::String (jazz, 1)
               + "%, Plexi " + juce::String (plexi, 1) + "%, Mark Lead " + juce::String (mark, 1) + "%, Modern Hi-Gain " + juce::String (modern, 1) + "%");
    }

    // ---------------- Special: Slow Gear, Defretter, Lo-fi / Tape ----------------
    std::cout << "\n== Special ==\n";
    {
        constexpr double twoPi = juce::MathConstants<double>::twoPi;
        // duas notas palhetadas (decaindo), em 0,1 s e 1,2 s
        auto plucks = [&] (double hz)
        {
            const int len = (int) (2.4 * sr);
            juce::AudioBuffer<float> b (2, len);
            b.clear();
            for (const double t0 : { 0.1, 1.2 })
                for (int i = (int) (t0 * sr); i < len; ++i)
                {
                    const double t = i / sr - t0;
                    const float v = 0.3f * (float) (std::exp (-t / 0.8) * std::sin (twoPi * hz * t));
                    b.setSample (0, i, v); b.setSample (1, i, v);   // a 2a nota substitui a 1a
                }
            return b;
        };
        auto run = [&] (SpecialModule::Settings s, juce::AudioBuffer<float> b)
        {
            SpecialModule m;
            m.prepare (sr, 128);
            m.setParameters (s);
            m.reset();
            processInBlocks (m, b);
            return b;
        };
        auto win = [&] (const juce::AudioBuffer<float>& b, double from, double to)
        {
            return gainToDb (rmsOf (b, (int) (from * sr), (int) ((to - from) * sr)));
        };
        // frequencia media por cruzamentos de zero (subindo) numa janela
        auto freqAt = [&] (const juce::AudioBuffer<float>& b, double from, double to)
        {
            const int a = (int) (from * sr), z = (int) (to * sr);
            double first = -1, last = -1; int count = 0;
            for (int i = a + 1; i < z; ++i)
            {
                const float y0 = b.getSample (0, i - 1), y1 = b.getSample (0, i);
                if (y0 < 0.0f && y1 >= 0.0f)
                {
                    const double pos = (i - 1) + y0 / (y0 - y1);
                    if (first < 0) first = pos; else ++count;
                    last = pos;
                }
            }
            return count > 0 ? count * sr / (last - first) : 0.0;
        };
        auto cents = [] (double f, double ref) { return 1200.0 * std::log2 (f / ref); };

        const auto in = plucks (220.0);
        {
            SpecialModule::Settings s; s.mode = 0; s.riseMs = 300.0f;
            const auto out = run (s, in);
            bool ok = true;
            juce::String detail;
            for (const double t0 : { 0.1, 1.2 })
            {
                const float early = win (out, t0, t0 + 0.015) - win (in, t0, t0 + 0.015);
                const float later = win (out, t0 + 0.4, t0 + 0.5) - win (in, t0 + 0.4, t0 + 0.5);
                ok = ok && early < -20.0f && std::abs (later) < 3.0f;
                detail << juce::String (early, 1) << " / " << juce::String (later, 1) << " dB; ";
            }
            check (ok, "Slow Gear: cada nota comeca calada e sobe em 300 ms (inicio / depois de 0,4 s, contra a entrada): " + detail);
        }
        {
            SpecialModule::Settings s; s.mode = 1; s.attack = 5.0f; s.tone = 5.0f; s.glide = 10.0f;
            const auto out = run (s, plucks (220.0));
            const float attack = win (out, 0.1, 0.105) - win (in, 0.1, 0.105);
            const float body = win (out, 0.5, 0.7) - win (in, 0.5, 0.7);
            const double early = cents (freqAt (out, 0.11, 0.15), 220.0), late = cents (freqAt (out, 0.4, 0.8), 220.0);
            check (attack < -8.0f && std::abs (body) < 5.0f && early < -12.0 && std::abs (late) < 3.0,
                   "Defretter: ataque amaciado (" + juce::String (attack, 1) + " dB), corpo no volume (" + juce::String (body, 1)
                   + " dB), a nota chega de baixo (" + juce::String (early, 0) + " cents no inicio, " + juce::String (late, 1) + " depois)");
        }
        {
            auto sine = [&] (double hz, float amp)
            {
                juce::AudioBuffer<float> b (2, (int) (3.0 * sr));
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float v = amp * (float) std::sin (twoPi * hz * i / sr);
                    b.setSample (0, i, v); b.setSample (1, i, v);
                }
                return b;
            };
            auto spread = [&] (const juce::AudioBuffer<float>& b)   // maior variacao de afinacao em janelas de 50 ms
            {
                double lo = 1e9, hi = -1e9;
                for (double t = 0.5; t < 2.9; t += 0.05)
                {
                    const double c = cents (freqAt (b, t, t + 0.05), 440.0);
                    lo = std::min (lo, c); hi = std::max (hi, c);
                }
                return hi - lo;
            };
            SpecialModule::Settings s; s.mode = 2; s.age = 0.0f; s.noise = 0.0f;
            s.wow = 10.0f; s.flutter = 0.0f;
            const double wobbly = spread (run (s, sine (440.0, 0.2f)));
            s.wow = 0.0f;
            const double steady = spread (run (s, sine (440.0, 0.2f)));
            check (wobbly > 10.0 && steady < 2.0, "Lo-fi / Tape: Wow oscila a afinacao (" + juce::String (wobbly, 1) + " cents de variacao; sem wow "
                                                  + juce::String (steady, 1) + ")");
            auto highLoss = [&] (float age)
            {
                SpecialModule::Settings a; a.mode = 2; a.wow = 0; a.flutter = 0; a.age = age; a.noise = 0;
                const auto lo = run (a, sine (1000.0, 0.05f)), hi = run (a, sine (8000.0, 0.05f));
                return win (lo, 1.0, 2.0) - win (hi, 1.0, 2.0);
            };
            const float young = highLoss (0.0f), old = highLoss (10.0f);
            check (young < 3.0f && old > 12.0f, "Lo-fi / Tape: Age fecha os agudos (8 kHz contra 1 kHz: Age 0 = -" + juce::String (young, 1)
                                                + " dB, Age 10 = -" + juce::String (old, 1) + " dB)");
            juce::AudioBuffer<float> silence (2, (int) sr);
            silence.clear();
            SpecialModule::Settings q; q.mode = 2; q.noise = 0.0f;
            const float quiet = win (run (q, silence), 0.2, 1.0);
            q.noise = 10.0f;
            const float hiss = win (run (q, silence), 0.2, 1.0);
            check (quiet < -100.0f && hiss > -65.0f && hiss < -35.0f, "Lo-fi / Tape: Noise 0 = silencio (" + juce::String (quiet, 0) + " dB), Noise 10 = chiado de fita ("
                                                                      + juce::String (hiss, 1) + " dB)");
        }
        // ---------- Acoustic, Sitar, Freeze ----------
        {
            auto tone = [&] (double hz, float amp, double secs)
            {
                juce::AudioBuffer<float> b (2, (int) (secs * sr));
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float v = amp * (float) std::sin (twoPi * hz * i / sr);
                    b.setSample (0, i, v); b.setSample (1, i, v);
                }
                return b;
            };
            auto bodyTilt = [&] (float body)   // 110 Hz contra 650 Hz
            {
                SpecialModule::Settings s; s.mode = 3; s.body = body;
                return win (run (s, tone (110.0, 0.1f, 1.0)), 0.5, 1.0) - win (run (s, tone (650.0, 0.1f, 1.0)), 0.5, 1.0);
            };
            const float thin = bodyTilt (0.0f), full = bodyTilt (10.0f);
            SpecialModule::Settings a; a.mode = 3;
            juce::AudioBuffer<float> d; d.makeCopyOf (di2);
            const float lvl = gainToDb (rmsOf (run (a, d), 0, d.getNumSamples()) / diRms);
            check (full - thin > 6.0f && full > 6.0f && std::abs (lvl) < 4.0f,
                   "Acoustic: Body enche os graves (110 Hz contra 650 Hz: Body 0 = " + juce::String (thin, 1) + " dB, Body 10 = "
                   + juce::String (full, 1) + " dB) e o volume fica perto do original (" + juce::String (lvl, 1) + " dB)");

            auto buzzLevel = [&] (float buzz)   // energia acima de 1,5 kHz numa nota de 220 Hz (sem harmonicos)
            {
                SpecialModule::Settings s; s.mode = 4; s.buzz = buzz;
                auto out = run (s, plucks (220.0));
                Biquad hp; hp.set (Biquad::Type::highPass, sr, 1500.0f, 0.7f);
                Biquad hp2; hp2.set (Biquad::Type::highPass, sr, 1500.0f, 0.7f);
                juce::AudioBuffer<float> h; h.makeCopyOf (out);
                for (int i = 0; i < h.getNumSamples(); ++i)
                {
                    const float y = hp2.process (hp.process (h.getSample (0, i), 0), 0);
                    h.setSample (0, i, y); h.setSample (1, i, y);
                }
                return win (h, 0.3, 0.9) - win (out, 0.3, 0.9);
            };
            const float clean = buzzLevel (0.0f), buzzy = buzzLevel (10.0f);
            check (clean < -40.0f && buzzy > -22.0f, "Sitar: Buzz cria o zumbido agudo (acima de 1,5 kHz, contra o total: Buzz 0 = "
                                                       + juce::String (clean, 1) + " dB, Buzz 10 = " + juce::String (buzzy, 1) + " dB)");

            // Freeze: uma nota de 0,6 s (220 Hz), silencio, outra nota (330 Hz) em 3 s
            juce::AudioBuffer<float> fin (2, (int) (5.5 * sr));
            fin.clear();
            auto note = [&] (double t0, double hz)
            {
                for (int i = 0; i < (int) (0.6 * sr); ++i)
                {
                    const double t = i / sr;
                    const float env = (float) std::min ({ 1.0, t / 0.003, (0.6 - t) / 0.005 });
                    const float v = 0.25f * env * (float) std::sin (twoPi * hz * t);
                    fin.setSample (0, (int) (t0 * sr) + i, v); fin.setSample (1, (int) (t0 * sr) + i, v);
                }
            };
            note (0.1, 220.0); note (3.0, 330.0);
            SpecialModule::Settings f; f.mode = 5; f.riseMs = 200.0f; f.mixPct = 100.0f;
            const auto frozen = run (f, fin);
            const float held = win (frozen, 1.5, 2.8) - win (fin, 0.2, 0.6);
            const double p1 = cents (freqAt (frozen, 1.5, 2.8), 220.0), p2 = cents (freqAt (frozen, 4.3, 5.4), 330.0);
            check (std::abs (held) < 6.0f && std::abs (p1) < 15.0 && std::abs (p2) < 15.0,
                   "Freeze: a nota continua depois de parar (" + juce::String (held, 1) + " dB contra a nota, " + juce::String (p1, 1)
                   + " cents) e a nota nova substitui (" + juce::String (p2, 1) + " cents de 330 Hz)");
        }
    }

    // ---------------- Delay Tape / Reverse, Reverb Shimmer, Pitch Harmonist ----------------
    std::cout << "\n== Delay Tape / Reverse, Shimmer, Harmonist ==\n";
    {
        constexpr double twoPi = juce::MathConstants<double>::twoPi;
        auto freqAt = [&] (const juce::AudioBuffer<float>& b, int ch, double from, double to)
        {
            const int a = (int) (from * sr), z = (int) (to * sr);
            double first = -1, last = -1; int count = 0;
            for (int i = a + 1; i < z; ++i)
            {
                const float y0 = b.getSample (ch, i - 1), y1 = b.getSample (ch, i);
                if (y0 < 0.0f && y1 >= 0.0f)
                {
                    const double pos = (i - 1) + y0 / (y0 - y1);
                    if (first < 0) first = pos; else ++count;
                    last = pos;
                }
            }
            return count > 0 ? count * sr / (last - first) : 0.0;
        };
        auto cents = [] (double f, double ref) { return 1200.0 * std::log2 (f / ref); };
        auto wetOf = [] (const juce::AudioBuffer<float>& out, const juce::AudioBuffer<float>& in)
        {
            juce::AudioBuffer<float> w; w.makeCopyOf (out);
            for (int c = 0; c < w.getNumChannels(); ++c) w.addFrom (c, 0, in, c, 0, w.getNumSamples(), -1.0f);
            return w;
        };
        auto runDelay = [&] (int mode, float timeMs, float fb, float mod, const juce::AudioBuffer<float>& in)
        {
            DelayModule d;
            d.setParameters (mode, timeMs, fb, 100.0f, 6.0f, mod);   // antes do prepare: o tempo ja comeca certo
            d.prepare (sr, 128);
            d.setParameters (mode, timeMs, fb, 100.0f, 6.0f, mod);
            juce::AudioBuffer<float> b; b.makeCopyOf (in);
            processInBlocks (d, b);
            return wetOf (b, in);
        };
        // Tape: o eco oscila de afinacao (Modulation 10 contra 0)
        {
            juce::AudioBuffer<float> s (2, (int) (4.0 * sr));
            for (int i = 0; i < s.getNumSamples(); ++i) { const float v = 0.2f * (float) std::sin (twoPi * 440.0 * i / sr); s.setSample (0, i, v); s.setSample (1, i, v); }
            auto spread = [&] (const juce::AudioBuffer<float>& b)
            {
                double lo = 1e9, hi = -1e9;
                for (double t = 1.0; t < 3.9; t += 0.05)
                {
                    const double c = cents (freqAt (b, 0, t, t + 0.05), 440.0);
                    lo = std::min (lo, c); hi = std::max (hi, c);
                }
                return hi - lo;
            };
            const double wob = spread (runDelay (3, 300.0f, 0.0f, 10.0f, s)), flat = spread (runDelay (3, 300.0f, 0.0f, 0.0f, s));
            check (wob > 8.0 && flat < 1.5, "Delay Tape: o eco oscila de afinacao (Modulation 10 = " + juce::String (wob, 1)
                                            + " cents de variacao, 0 = " + juce::String (flat, 1) + ")");
        }
        // Reverse: numa varredura que sobe, o eco desce dentro de cada trecho (no Digital, sobe)
        {
            juce::AudioBuffer<float> sw (2, (int) (3.5 * sr));
            double ph = 0.0;
            for (int i = 0; i < sw.getNumSamples(); ++i)
            {
                ph += twoPi * 200.0 * std::pow (5.0, (i / sr) / 3.5) / sr;
                const float v = 0.2f * (float) std::sin (ph);
                sw.setSample (0, i, v); sw.setSample (1, i, v);
            }
            const double T = 0.5;
            auto trend = [&] (const juce::AudioBuffer<float>& w, bool chunks)
            {
                double sum = 0.0; int n = 0;
                for (int k = 2; k <= 5; ++k)
                {
                    const double t0 = chunks ? k * T : 0.6 + 0.5 * k;
                    sum += cents (freqAt (w, 0, t0 + 0.55 * T, t0 + 0.65 * T), freqAt (w, 0, t0 + 0.35 * T, t0 + 0.45 * T));
                    ++n;
                }
                return sum / n;
            };
            const double rev = trend (runDelay (4, 500.0f, 0.0f, 0.0f, sw), true), fwd = trend (runDelay (0, 500.0f, 0.0f, 0.0f, sw), false);
            check (rev < -40.0 && fwd > 40.0, "Delay Reverse: o eco toca de tras para frente (varredura que sobe: Reverse "
                                              + juce::String (rev, 0) + " cents em 50 ms, Digital +" + juce::String (fwd, 0) + ")");
            juce::AudioBuffer<float> sil (2, (int) (3.0 * sr)); sil.clear();
            for (int i = 0; i < (int) (0.3 * sr); ++i) { const float v = 0.3f * (float) std::sin (twoPi * 330.0 * i / sr); sil.setSample (0, i, v); sil.setSample (1, i, v); }
            const auto fbw = runDelay (4, 400.0f, 60.0f, 0.0f, sil);
            const float tail = gainToDb (rmsOf (fbw, (int) (2.5 * sr), (int) (0.5 * sr)));
            check (std::isfinite (tail) && tail < -15.0f, "Delay Reverse com Feedback 60%: as repeticoes morrem (" + juce::String (tail, 1) + " dB em 2,5 s)");
        }
        // Shimmer: a cauda sobe de oitava e nao dispara
        {
            juce::AudioBuffer<float> burst (2, (int) (13.0 * sr)); burst.clear();
            for (int i = 0; i < (int) (0.3 * sr); ++i) { const float v = 0.3f * (float) std::sin (twoPi * 220.0 * i / sr); burst.setSample (0, i, v); burst.setSample (1, i, v); }
            auto runRev = [&] (int type, float shimmer, float decay)
            {
                ReverbModule r;
                r.prepare (sr, 128);
                r.setParameters (type, decay, 10.0f, 5.0f, 6.0f, 100.0f, shimmer);
                r.reset();
                juce::AudioBuffer<float> b; b.makeCopyOf (burst);
                processInBlocks (r, b);
                return wetOf (b, burst);
            };
            auto band = [&] (const juce::AudioBuffer<float>& w, float hz, double from, double to)
            {
                Biquad a, c; a.set (Biquad::Type::bandPass, sr, hz, 3.0f); c.set (Biquad::Type::bandPass, sr, hz, 3.0f);
                juce::AudioBuffer<float> f (1, w.getNumSamples());
                for (int i = 0; i < w.getNumSamples(); ++i) f.setSample (0, i, c.process (a.process (w.getSample (0, i), 0), 0));
                return gainToDb (rmsOf (f, (int) (from * sr), (int) ((to - from) * sr)));
            };
            auto octaves = [&] (const juce::AudioBuffer<float>& w) { return band (w, 880.0f, 1.0f, 3.0f) - band (w, 220.0f, 1.0f, 3.0f); };
            const float hall = octaves (runRev (1, 0.0f, 4.0f)), shim = octaves (runRev (4, 10.0f, 4.0f));
            const auto longTail = runRev (4, 10.0f, 12.0f);
            const float early = gainToDb (rmsOf (longTail, (int) (1.0 * sr), (int) sr)), late = gainToDb (rmsOf (longTail, (int) (11.0 * sr), (int) sr));
            check (shim - hall > 6.0f, "Shimmer: a cauda sobe de oitava (880 Hz contra 220 Hz na cauda: Hall " + juce::String (hall, 1)
                                       + " dB, Shimmer 10 " + juce::String (shim, 1) + " dB)");
            check (std::isfinite (late) && late < early - 6.0f, "Shimmer 10 com Decay 12 s nao dispara (cauda em 1 s: " + juce::String (early, 1)
                                                                + " dB, em 11 s: " + juce::String (late, 1) + " dB)");
        }
        // Harmonist: terca diatonica em La menor e em Do maior
        {
            auto harm = [&] (double hz, int key, bool minor, int interval, double& detected)
            {
                juce::AudioBuffer<float> s (2, (int) (1.0 * sr));
                for (int i = 0; i < s.getNumSamples(); ++i)
                {
                    // nota com harmonicos, como uma corda
                    const double t = i / sr;
                    const float v = 0.2f * (float) (std::sin (twoPi * hz * t) + 0.5 * std::sin (twoPi * 2 * hz * t) + 0.3 * std::sin (twoPi * 3 * hz * t));
                    s.setSample (0, i, v); s.setSample (1, i, v);
                }
                PitchModule p;
                p.prepare (sr, 128);
                p.setParameters (3, 0, 0.0f, 8.0f, 0.0f, 0.0f, 100.0f, 100.0f);
                p.setHarmony (key, minor, interval);
                p.reset();
                juce::AudioBuffer<float> b; b.makeCopyOf (s);
                processInBlocks (p, b);
                detected = p.getDetectedMidi();
                // a segunda voz: saida * raiz(2) - original
                juce::AudioBuffer<float> w; w.makeCopyOf (b);
                w.applyGain (std::sqrt (2.0f));
                for (int c = 0; c < 2; ++c) w.addFrom (c, 0, s, c, 0, w.getNumSamples(), -1.0f);
                return std::make_pair (p.getHarmonySemis(), cents (freqAt (w, 0, 0.5, 0.95), hz));
            };
            juce::String detail;
            bool ok = true;
            struct Case { double hz; int key; bool minor; int interval; float expect; const char* name; };
            const Case cases[] = { { 440.0, 9, true, 0, 3.0f, "A4 em La menor, 3a acima = C" },
                                   { 523.25, 9, true, 0, 4.0f, "C5 em La menor, 3a acima = E" },
                                   { 329.63, 0, false, 0, 3.0f, "E4 em Do maior, 3a acima = G" },
                                   { 110.0, 9, true, 2, 7.0f, "A2 em La menor, 5a acima = E" },
                                   { 196.0, 0, false, 5, -3.0f, "G3 em Do maior, 3a abaixo = E" },
                                   // intervalos fixos: iguais em qualquer tom, mesmo com a nota fora da escala
                                   { 277.18, 0, false, 8, 7.0f, "C#4 (fora de Do maior), 5a fixa = G#" },
                                   { 185.0, 0, false, 9, 5.0f, "F#3 (fora de Do maior), 4a fixa acima = B" },
                                   { 311.13, 9, true, 10, -5.0f, "Eb4 (fora de La menor), 4a fixa abaixo = Bb" },
                                   { 220.0, 0, false, 11, -12.0f, "A3, oitava abaixo = A2" } };
            for (const auto& c : cases)
            {
                double midi = 0.0;
                const auto [semis, measured] = harm (c.hz, c.key, c.minor, c.interval, midi);
                const double expectMidi = 69.0 + 12.0 * std::log2 (c.hz / 440.0);
                const bool good = std::abs (semis - c.expect) < 0.05f && std::abs (midi - expectMidi) < 0.3 && std::abs (measured - 100.0 * c.expect) < 25.0;
                ok = ok && good;
                detail << c.name << ": " << juce::String (semis, 2) << " st, ouvido " << juce::String (measured / 100.0, 2) << (good ? "; " : " (ERRADO); ");
            }
            check (ok, "Harmonist: " + detail);
        }
    }

    // ---------------- Whammy, Ring Mod, Ducking (0.15.0) ----------------
    std::cout << "\n== Whammy, Ring Mod, Ducking ==\n";
    {
        constexpr double twoPi = juce::MathConstants<double>::twoPi;
        auto sine = [&] (double hz, double secs, float amp, double onFor = 1.0e9)
        {
            juce::AudioBuffer<float> s (2, (int) (secs * sr));
            for (int i = 0; i < s.getNumSamples(); ++i)
            {
                const float v = (double) i < onFor * sr ? amp * (float) std::sin (twoPi * hz * i / sr) : 0.0f;
                s.setSample (0, i, v); s.setSample (1, i, v);
            }
            return s;
        };
        auto freqAt = [&] (const juce::AudioBuffer<float>& b, double from, double to)
        {
            const int a = (int) (from * sr), z = (int) (to * sr);
            double first = -1, last = -1; int count = 0;
            for (int i = a + 1; i < z; ++i)
            {
                const float y0 = b.getSample (0, i - 1), y1 = b.getSample (0, i);
                if (y0 < 0.0f && y1 >= 0.0f)
                {
                    const double pos = (i - 1) + y0 / (y0 - y1);
                    if (first < 0) first = pos; else ++count;
                    last = pos;
                }
            }
            return count > 0 ? count * sr / (last - first) : 0.0;
        };
        auto band = [&] (const juce::AudioBuffer<float>& w, float hz, double from, double to)
        {
            Biquad a, c; a.set (Biquad::Type::bandPass, sr, hz, 8.0f); c.set (Biquad::Type::bandPass, sr, hz, 8.0f);
            juce::AudioBuffer<float> f (1, w.getNumSamples());
            for (int i = 0; i < w.getNumSamples(); ++i) f.setSample (0, i, c.process (a.process (w.getSample (0, i), 0), 0));
            return gainToDb (rmsOf (f, (int) (from * sr), (int) ((to - from) * sr)));
        };

        // Whammy: o pedal leva a nota ate Bend to (220 Hz -> 440 Hz no pedal todo, 311 Hz na metade)
        {
            auto whammy = [&] (float pedal, float bendTo)
            {
                PitchModule p;
                p.prepare (sr, 128);
                p.setParameters (4, 0, 0.0f, 8.0f, 0.0f, 0.0f, 100.0f, 100.0f);
                p.setWhammy (pedal, bendTo);
                p.reset();
                auto b = sine (220.0, 1.0, 0.3f);
                processInBlocks (p, b);
                return 1200.0 * std::log2 (freqAt (b, 0.5, 0.95) / 220.0);
            };
            const double full = whammy (100.0f, 12.0f), half = whammy (50.0f, 12.0f), heel = whammy (0.0f, 12.0f), down = whammy (100.0f, -24.0f);
            check (std::abs (full - 1200.0) < 25.0 && std::abs (half - 600.0) < 25.0 && std::abs (heel) < 10.0 && std::abs (down + 2400.0) < 40.0,
                   "Whammy: pedal 100% +12 = " + juce::String (full / 100.0, 2) + " st, 50% = " + juce::String (half / 100.0, 2)
                   + " st, 0% = " + juce::String (heel / 100.0, 2) + " st, 100% -24 = " + juce::String (down / 100.0, 2) + " st");

            // o pedal anda em degraus (MIDI): a afinacao desliza (nao pula) e chega ao alvo
            PitchModule p;
            p.prepare (sr, 128);
            p.setParameters (4, 0, 0.0f, 8.0f, 0.0f, 0.0f, 100.0f, 100.0f);
            p.setWhammy (0.0f, 12.0f);
            p.reset();
            auto b = sine (220.0, 0.2, 0.3f);
            processInBlocks (p, b);
            p.setWhammy (100.0f, 12.0f);
            juce::AudioBuffer<float> blk (2, (int) (0.01 * sr));
            blk.clear();
            p.process (blk);
            const float after10ms = p.getBendSemis();
            for (int k = 0; k < 20; ++k) { blk.clear(); p.process (blk); }
            const float after200ms = p.getBendSemis();
            check (after10ms > 1.0f && after10ms < 9.0f && after200ms > 11.9f,
                   "Whammy: pedal de 0 a 100% desliza (10 ms depois: " + juce::String (after10ms, 1) + " st, 200 ms: " + juce::String (after200ms, 2) + " st)");

            // pedal sobe e volta ao 0: o som volta a ser o original (sem filtro pente nem perda de volume)
            p.setWhammy (37.0f, 12.0f);
            for (int k = 0; k < 13; ++k) { blk.clear(); p.process (blk); }
            p.setWhammy (0.0f, 12.0f);
            for (int k = 0; k < 30; ++k) { blk.clear(); p.process (blk); }
            juce::Random rnd (7);
            juce::AudioBuffer<float> noise (2, (int) (0.5 * sr));
            for (int i = 0; i < noise.getNumSamples(); ++i) { const float v = 0.2f * (rnd.nextFloat() * 2.0f - 1.0f); noise.setSample (0, i, v); noise.setSample (1, i, v); }
            juce::AudioBuffer<float> heard (noise);
            processInBlocks (p, heard);
            // o original sai atrasado pela latencia informada ao DAW
            const int lat = (int) std::lround (p.getLatencyMs() * 0.001 * sr);
            double err = 0.0;
            for (int i = lat; i < noise.getNumSamples(); ++i) err = std::max (err, (double) std::abs (heard.getSample (0, i) - noise.getSample (0, i - lat)));
            const float lossDb = gainToDb (rmsOf (heard, lat, heard.getNumSamples() - lat)) - gainToDb (rmsOf (noise, 0, noise.getNumSamples() - lat));
            check (err < 1.0e-4 && std::abs (lossDb) < 0.05f,
                   "Whammy: pedal de volta ao 0 passa o som original, atrasado pela latencia de " + juce::String (p.getLatencyMs(), 1)
                   + " ms (diferenca " + juce::String (lossDb, 2) + " dB)");
        }

        // Ring Mod: 1 kHz x portadora de 300 Hz = 700 Hz + 1,3 kHz, quase nada de 1 kHz
        {
            auto ring = [&] (bool follow, float freq, float ratio, double inHz, juce::AudioBuffer<float>& out)
            {
                SpecialModule s;
                SpecialModule::Settings st;
                st.mode = 6; st.ringFreq = freq; st.ringFollow = follow; st.ringRatio = ratio; st.tone = 10.0f; st.mixPct = 100.0f;
                s.setParameters (st);
                s.prepare (sr, 128);
                s.setParameters (st);
                out = sine (inHz, 1.0, 0.3f);
                processInBlocks (s, out);
                return s.getRingHz();
            };
            juce::AudioBuffer<float> fixedOut;
            ring (false, 300.0f, 1.0f, 1000.0, fixedOut);
            const float lo = band (fixedOut, 700.0f, 0.3f, 0.9f), hi = band (fixedOut, 1300.0f, 0.3f, 0.9f), orig = band (fixedOut, 1000.0f, 0.3f, 0.9f);
            check (lo > orig + 20.0f && hi > orig + 20.0f, "Ring Mod fixo 300 Hz em 1 kHz: 700 Hz " + juce::String (lo, 1) + " dB, 1,3 kHz "
                                                           + juce::String (hi, 1) + " dB, 1 kHz (original) " + juce::String (orig, 1) + " dB");
            juce::AudioBuffer<float> followOut;
            const float hz = ring (true, 300.0f, 2.0f, 220.0, followOut);
            const float h660 = band (followOut, 660.0f, 0.5f, 0.95f), h220 = band (followOut, 220.0f, 0.5f, 0.95f), h300 = band (followOut, 300.0f, 0.5f, 0.95f);
            check (std::abs (hz - 440.0f) < 4.0f && h660 > h300 + 20.0f && h220 > h300 + 20.0f,
                   "Ring Mod seguindo a nota (A3, Ratio 2): portadora " + juce::String (hz, 1) + " Hz; 220 Hz " + juce::String (h220, 1)
                   + " dB e 660 Hz " + juce::String (h660, 1) + " dB contra " + juce::String (h300, 1) + " dB em 300 Hz");
        }

        // Ducking: o eco abaixa enquanto a nota soa e volta inteiro depois que ela para
        {
            const auto in = sine (330.0, 2.2, 0.2f, 1.0);
            auto run = [&] (float duck)
            {
                DelayModule d;
                d.setParameters (0, 300.0f, 50.0f, 100.0f, 6.0f, 0.0f);
                d.prepare (sr, 128);
                d.setParameters (0, 300.0f, 50.0f, 100.0f, 6.0f, 0.0f);
                d.setDucking (duck);
                juce::AudioBuffer<float> b; b.makeCopyOf (in);
                processInBlocks (d, b);
                for (int c = 0; c < 2; ++c) b.addFrom (c, 0, in, c, 0, b.getNumSamples(), -1.0f);   // so as repeticoes
                return std::make_pair (gainToDb (rmsOf (b, (int) (0.5 * sr), (int) (0.4 * sr))), gainToDb (rmsOf (b, (int) (1.5 * sr), (int) (0.4 * sr))));
            };
            const auto off = run (0.0f), on = run (10.0f), mid = run (5.0f);
            check (off.first - on.first > 18.0f && off.first - mid.first > 4.0f && std::abs (off.second - on.second) < 1.5f,
                   "Ducking: tocando, o eco cai " + juce::String (off.first - on.first, 1) + " dB (Ducking 10) e " + juce::String (off.first - mid.first, 1)
                   + " dB (5); 0,5 s depois da nota: " + juce::String (on.second - off.second, 1) + " dB");
        }
    }

    // ---------------- Overdrive e Distortion ----------------
    // Sem compensacao: a curva medida (vai para as tabelas "measured" dos modulos). Com compensacao:
    // o volume deve subir so ~0,5 dB por ponto de gain (Level 0 dB = perto do ganho unitario).
    {
        auto measurePedal = [&] (auto& pedal, auto&& setTo, float gain, bool makeup)
        {
            pedal.prepare (sr, 128);
            pedal.setMakeupEnabled (makeup);
            setTo (gain);
            pedal.reset();
            setTo (gain);
            juce::AudioBuffer<float> b; b.makeCopyOf (di2);
            processInBlocks (pedal, b);
            return gainToDb (rmsOf (b, 0, b.getNumSamples()) / diRms);
        };
        juce::String table;
        auto runPedal = [&] (const juce::String& title, const juce::StringArray& names, auto makePedal, auto setFn, std::function<bool (int)> isBoost)
        {
            std::cout << "\n== " << title << ": RMS de saida (dB relativo ao DI) | tone 5, level 0 dB ==\n"
                      << "                       gain:   0      2.5     5      7.5     10   | sem compensacao\n";
            table << title << ":\n";
            for (int t = 0; t < names.size(); ++t)
            {
                std::array<float, 5> with {}, raw {};
                int k = 0;
                for (float g : { 0.0f, 2.5f, 5.0f, 7.5f, 10.0f })
                {
                    auto p1 = makePedal(); with[(size_t) k] = measurePedal (*p1, [&] (float gg) { setFn (*p1, t, gg); }, g, true);
                    auto p2 = makePedal(); raw[(size_t) k]  = measurePedal (*p2, [&] (float gg) { setFn (*p2, t, gg); }, g, false);
                    ++k;
                }
                juce::String line = "  " + names[t].paddedRight (' ', 26);
                for (float v : with) line << juce::String (v, 1).paddedLeft (' ', 7);
                line << "   |";
                for (float v : raw) line << juce::String (v, 1).paddedLeft (' ', 6);
                std::cout << line << "\n";
                table << "            { ";
                for (int i = 0; i < 5; ++i) table << juce::String (raw[(size_t) i], 1) << "f" << (i < 4 ? ", " : " },\n");
                if (isBoost (t))
                    check (with[4] - with[0] > 15.0f, names[t] + ": o Drive sobe o volume (" + juce::String (with[4] - with[0], 1) + " dB do 0 ao 10)");
                else
                {
                    float worst = 0.0f;
                    for (int i = 0; i < 5; ++i) worst = std::max (worst, std::abs (with[(size_t) i] - (with[0] + 1.25f * (float) i)));
                    check (std::abs (with[2]) < 4.0f && worst < 2.0f, names[t] + ": volume compensado (gain 5 = " + juce::String (with[2], 1)
                                                                       + " dB do DI, desvio maximo " + juce::String (worst, 1) + " dB)");
                }
            }
        };
        runPedal ("Overdrive", OverdriveModule::typeNames(), [] { return std::make_unique<OverdriveModule>(); },
                  [] (OverdriveModule& o, int t, float g) { o.setParameters (t, g, 5.0f, 0.0f); },
                  [] (int t) { return t == (int) OverdriveModule::Type::cleanBoost; });
        runPedal ("Distortion", DriveModule::typeNames(), [] { return std::make_unique<DriveModule>(); },
                  [] (DriveModule& d, int t, float g) { DriveModule::Settings st; st.type = t; st.gain = g; d.setParameters (st); },
                  [] (int) { return false; });
        if (args.contains ("--calibrate-drives"))
            std::cout << "\nTabelas para os modulos (measured):\n" << table;

        // ---- carater de cada circuito ----
        std::cout << "\n== Pedais: o que cada modelo faz ==\n";
        auto sine = [&] (double hz, float amp, double secs)
        {
            juce::AudioBuffer<float> b (2, (int) (secs * sr));
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / sr);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            return b;
        };
        auto runDist = [&] (DriveModule::Settings st, juce::AudioBuffer<float> b)
        {
            DriveModule d; d.prepare (sr, 128); d.setParameters (st); d.reset(); d.setParameters (st);
            processInBlocks (d, b);
            return b;
        };
        auto runOd = [&] (int type, float drive, float tone, juce::AudioBuffer<float> b)
        {
            OverdriveModule o; o.prepare (sr, 128); o.setParameters (type, drive, tone, 0.0f); o.reset(); o.setParameters (type, drive, tone, 0.0f);
            processInBlocks (o, b);
            return b;
        };
        {
            DriveModule::Settings st; st.type = (int) DriveModule::Type::octaveFuzz; st.gain = 2.0f;
            const auto out = runDist (st, sine (330.0, 0.15f, 1.0));
            const float f1 = toneLevel (out.getReadPointer (0, sec / 2), sec / 2, sr, 330.0);
            const float f2 = toneLevel (out.getReadPointer (0, sec / 2), sec / 2, sr, 660.0);
            check (f2 > 2.0f * f1, "Octave fuzz: nota de 330 Hz sai com a oitava acima (660 Hz) " + juce::String (gainToDb (f2 / f1), 1) + " dB mais forte que a original");
        }
        {
            DriveModule::Settings st; st.type = (int) DriveModule::Type::gatedFuzz; st.gain = 5.0f;
            auto level = [&] (float starve, float amp)
            {
                st.starve = starve;
                const auto out = runDist (st, sine (196.0, amp, 1.0));
                return gainToDb (rmsOf (out, sec / 2, sec / 2) + 1e-9f);
            };
            const float softFresh = level (0.0f, 0.01f), softDead = level (9.0f, 0.01f), hardDead = level (9.0f, 0.3f);
            check (softFresh - softDead > 20.0f && hardDead - softDead > 20.0f,
                   "Gated fuzz: nota fraca com Starve 9 corta (" + juce::String (juce::roundToInt (softDead)) + " dB contra " + juce::String (juce::roundToInt (softFresh))
                   + " dB com Starve 0); nota forte passa (" + juce::String (juce::roundToInt (hardDead)) + " dB)");
        }
        {
            juce::AudioBuffer<float> noise (2, 2 * sec);
            juce::Random rnd (7);
            for (int i = 0; i < noise.getNumSamples(); ++i) { const float v = 0.02f * (rnd.nextFloat() * 2.0f - 1.0f); noise.setSample (0, i, v); noise.setSample (1, i, v); }
            DriveModule::Settings st; st.type = (int) DriveModule::Type::modern; st.gain = 0.0f;
            st.mid = 0.0f; const auto lo = runDist (st, noise);
            st.mid = 10.0f; const auto hi = runDist (st, noise);
            const float dMid = bandDb (hi, 0, sr, 600, 900) - bandDb (lo, 0, sr, 600, 900);
            const float dLow = bandDb (hi, 0, sr, 60, 120) - bandDb (lo, 0, sr, 60, 120);
            check (dMid > 10.0f && dMid > dLow + 6.0f, "Modern high-gain: Mid 0 -> 10 sobe " + juce::String (dMid, 1) + " dB em 600-900 Hz (grave: "
                                                         + juce::String (dLow, 1) + " dB)");
            st = {}; st.type = (int) DriveModule::Type::swedish; st.gain = 5.0f; st.tone = 10.0f;
            const auto sw = runDist (st, noise);
            const float buzz = bandDb (sw, 0, sr, 1200, 1500) - bandDb (sw, 0, sr, 400, 450);
            check (buzz > 8.0f, "Swedish chainsaw: medio-agudo (1,2-1,5 kHz) " + juce::String (buzz, 1) + " dB acima do medio (400 Hz)");
        }
        {
            juce::AudioBuffer<float> chord (2, 2 * sec);
            chord.clear();
            for (double hz : { 110.0, 165.0, 220.0, 1760.0, 2640.0 })
            {
                auto s1 = sine (hz, 0.04f, 2.0);
                for (int c = 0; c < 2; ++c) chord.addFrom (c, 0, s1, c, 0, chord.getNumSamples());
            }
            const auto full = runOd ((int) OverdriveModule::Type::trebleBooster, 5.0f, 0.0f, chord);
            const auto treble = runOd ((int) OverdriveModule::Type::trebleBooster, 5.0f, 10.0f, chord);
            auto ratio = [&] (const juce::AudioBuffer<float>& b)
            {
                const float* x = b.getReadPointer (0, sec);
                return gainToDb (toneLevel (x, sec, sr, 1760.0) / (toneLevel (x, sec, sr, 110.0) + 1e-9f));
            };
            check (ratio (treble) - ratio (full) > 10.0f, "Treble booster: Range 10 deixa so o agudo (agudo/grave " + juce::String (ratio (treble), 1)
                                                            + " dB contra " + juce::String (ratio (full), 1) + " dB com Range 0)");
        }
    }

    // ---------------- Mod: o que cada modo faz de fato ----------------
    std::cout << "\n== Mod ==\n";
    {
        // Tremolo: seno de 1 kHz; mede a taxa real (minimos do envelope) e a profundidade
        for (float tex : { 0.0f, 10.0f })
        {
            ModModule m;
            m.prepare (sr, 128);
            m.setParameters (2, 4.0f, 5.0f, 50.0f, tex);
            m.reset();
            juce::AudioBuffer<float> b (2, 4 * sec);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = 0.5f * std::sin (2.0f * kPi * 1000.0f * (float) i / (float) sr);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            const float inRms = rmsOf (b, sec, 3 * sec);
            processInBlocks (m, b);
            const int hop = (int) (0.005 * sr);
            std::vector<float> env;
            for (int i = sec; i + hop <= b.getNumSamples(); i += hop)
            {
                float pk = 0; for (int k = 0; k < hop; ++k) pk = std::max (pk, std::abs (b.getSample (0, i + k)));
                env.push_back (pk);
            }
            const auto [mn, mx] = std::minmax_element (env.begin(), env.end());
            std::vector<int> falls; bool below = env[0] < 0.5f * (*mn + *mx);
            const float mid = 0.5f * (*mn + *mx);
            for (int k = 0; k < (int) env.size(); ++k)
            {
                if (! below && env[(size_t) k] < mid) { below = true; falls.push_back (k); }
                else if (below && env[(size_t) k] > mid) below = false;
            }
            const double rate = falls.size() > 1 ? (double) (falls.size() - 1) / ((falls.back() - falls.front()) * 0.005) : 0.0;
            std::cout << "  Tremolo  rate 4 Hz, depth 5, textura " << (int) tex << ": taxa medida "
                      << juce::String (rate, 2) << " Hz, profundidade "
                      << juce::String (gainToDb (*mx / *mn), 1) << " dB, volume medio "
                      << juce::String (gainToDb (rmsOf (b, sec, 3 * sec) / inRms), 1) << " dB\n";
        }

        // Chorus: desvio de afinacao do sinal molhado (seno 1 kHz, mix 100%) e largura estereo/volume (ruido, mix 50%)
        {
            ModModule m;
            m.prepare (sr, 128);
            m.setParameters (0, 0.8f, 5.0f, 100.0f, 4.0f);
            m.reset();
            juce::AudioBuffer<float> b (2, 4 * sec);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = 0.5f * std::sin (2.0f * kPi * 1000.0f * (float) i / (float) sr);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            processInBlocks (m, b);
            // frequencia instantanea pelos intervalos entre cruzamentos por zero (subida)
            double last = -1, fMin = 1e9, fMax = 0;
            for (int i = sec; i < b.getNumSamples() - 1; ++i)
            {
                const float a = b.getSample (0, i), c = b.getSample (0, i + 1);
                if (a < 0 && c >= 0)
                {
                    const double t = i + a / (a - c);
                    if (last > 0) { const double f = sr / (t - last); fMin = std::min (fMin, f); fMax = std::max (fMax, f); }
                    last = t;
                }
            }
            const double cents = 1200.0 * std::log2 (fMax / fMin) * 0.5;

            ModModule m2;
            m2.prepare (sr, 128);
            m2.setParameters (0, 0.8f, 5.0f, 50.0f, 4.0f);
            m2.reset();
            juce::AudioBuffer<float> n; n.makeCopyOf (di2);  // guitarra sintetizada
            const float inRms = rmsOf (n, sec, n.getNumSamples() - sec);
            processInBlocks (m2, n);
            double sLL = 0, sRR = 0, sLR = 0;
            for (int i = sec; i < n.getNumSamples(); ++i)
            {
                const double l = n.getSample (0, i), r = n.getSample (1, i);  // correlacao com guitarra
                sLL += l * l; sRR += r * r; sLR += l * r;
            }
            std::cout << "  Chorus   rate 0.8 Hz, depth 5: desvio de afinacao +-" << juce::String (cents, 1)
                      << " cents | mix 50%: correlacao L/R " << juce::String (sLR / std::sqrt (sLL * sRR), 2)
                      << ", volume " << juce::String (gainToDb (rmsOf (n, sec, n.getNumSamples() - sec) / inRms), 1) << " dB (guitarra)\n";
        }

        // Phaser: LFO bem lento; um impulso a cada 0,5 s da a resposta em frequencia naquele ponto da varredura
        for (float tex : { 0.0f, 7.0f })
        {
            ModModule m;
            m.prepare (sr, 128);
            m.setParameters (1, 0.05f, 5.0f, 50.0f, tex);
            m.reset();
            const int step = sec / 2;
            juce::AudioBuffer<float> b (2, 21 * sec);
            b.clear();
            for (int pos = 0; pos < b.getNumSamples(); pos += step) { b.setSample (0, pos, 1.0f); b.setSample (1, pos, 1.0f); }
            processInBlocks (m, b);

            constexpr int order = 14, fftN = 1 << order;
            juce::dsp::FFT fft (order);
            double lo = 1e9, hi = 0, dMin = 1e9, dMax = 0;
            for (int pos = 0; pos + step <= b.getNumSamples(); pos += step)
            {
                std::vector<float> buf ((size_t) fftN * 2, 0.0f);
                for (int i = 0; i < step && i < fftN; ++i) buf[(size_t) i] = b.getSample (0, pos + i);
                fft.performFrequencyOnlyForwardTransform (buf.data());
                // 1o minimo local entre 60 Hz e 4 kHz
                for (int k = (int) (60.0 * fftN / sr); k < (int) (4000.0 * fftN / sr); ++k)
                {
                    if (buf[(size_t) k] < buf[(size_t) k - 1] && buf[(size_t) k] <= buf[(size_t) k + 1])
                    {
                        const double hz = k * sr / fftN;
                        const double depthDb = -gainToDb (buf[(size_t) k] + 1e-9f);
                        lo = std::min (lo, hz); hi = std::max (hi, hz);
                        dMin = std::min (dMin, depthDb); dMax = std::max (dMax, depthDb);
                        break;
                    }
                }
            }
            std::cout << "  Phaser   depth 5, textura " << (int) tex << ": 1o notch varre " << juce::roundToInt (lo) << " a "
                      << juce::roundToInt (hi) << " Hz (profundidade " << juce::roundToInt (dMin) << " a " << juce::roundToInt (dMax) << " dB)\n";
        }
    }

    // ---------------- Compressor ----------------
    std::cout << "\n== Comp ==\n  Curva estatica (reducao em dB) | entrada:  -40   -30   -20   -10    -3 dBFS\n";
    for (float sus : { 0.0f, 5.0f, 10.0f })
    {
        CompModule c; c.prepare (sr, 128); c.setParameters (sus, 10.0f, 100.0f, 0.0f);
        std::cout << "    sustain " << juce::String (sus, 0).paddedLeft (' ', 2) << "                      ";
        for (float in : { -40.0f, -30.0f, -20.0f, -10.0f, -3.0f })
            std::cout << juce::String (c.staticReduction (in), 1).paddedLeft (' ', 6);
        std::cout << "\n";
    }
    std::cout << "  Attack (degrau de -30 para -6 dBFS, tempo ate 63% da reducao final):";
    for (float att : { 2.0f, 10.0f, 30.0f })
    {
        CompModule c; c.prepare (sr, 32); c.setParameters (5.0f, att, 100.0f, 0.0f); c.reset();
        juce::AudioBuffer<float> b (2, 32);
        std::vector<float> grs;
        for (int blk = 0; blk < (int) (0.6 * sr / 32); ++blk)
        {
            const float amp = blk * 32 < (int) (0.3 * sr) ? 0.0316f : 0.5f;
            for (int i = 0; i < 32; ++i) { const float v = amp * std::sin (2.0f * kPi * 1000.0f * (float) (blk * 32 + i) / (float) sr); b.setSample (0, i, v); b.setSample (1, i, v); }
            c.process (b);
            grs.push_back (c.getGainReductionDb());
        }
        const int stepBlk = (int) (0.3 * sr / 32);
        const float base = grs[(size_t) stepBlk - 1], fin = grs.back();
        int k = stepBlk; while (k < (int) grs.size() && grs[(size_t) k] - base < 0.63f * (fin - base)) ++k;
        std::cout << "  " << (int) att << " ms -> " << juce::String ((k - stepBlk) * 32.0 * 1000.0 / sr, 1) << " ms";
    }
    std::cout << "\n  Com a guitarra (blend 100, level 0). Faixa dinamica = diferenca entre trechos fortes e fracos\n"
                 "  (percentis 90 e 20 do volume em janelas de 30 ms, so onde ha nota tocando):\n";
    {
        auto dynRange = [&] (const juce::AudioBuffer<float>& b)
        {
            const int w = (int) (0.03 * sr);
            std::vector<float> lv;
            for (int i = 0; i + w <= b.getNumSamples(); i += w)
            {
                const float db = gainToDb (rmsOf (b, i, w));
                if (db > -60.0f) lv.push_back (db);
            }
            std::sort (lv.begin(), lv.end());
            return lv.empty() ? 0.0f : lv[(size_t) (lv.size() * 0.9)] - lv[(size_t) (lv.size() * 0.2)];
        };
        const float diRange = dynRange (di2);
        std::cout << "    DI sem compressor: pico " << juce::String (gainToDb (di2.getMagnitude (0, 0, di2.getNumSamples())), 1) << " dBFS, faixa " << juce::String (diRange, 1) << " dB\n";
        for (float sus : { 0.0f, 2.5f, 5.0f, 7.5f, 10.0f })
        {
            CompModule c; c.prepare (sr, 128); c.setParameters (sus, 10.0f, 100.0f, 0.0f); c.reset();
            juce::AudioBuffer<float> b; b.makeCopyOf (di2);
            processInBlocks (c, b);
            std::cout << "    sustain " << juce::String (sus, 1).paddedLeft (' ', 4) << ": volume " << juce::String (gainToDb (rmsOf (b, 0, b.getNumSamples()) / diRms), 1).paddedLeft (' ', 5)
                      << " dB, faixa " << juce::String (dynRange (b), 1).paddedLeft (' ', 5) << " dB\n";
        }
    }

    // ---------------- EQ ----------------
    std::cout << "\n== EQ ==\n";
    {
        auto gainAt = [&] (EqModule::Settings s, float freq)
        {
            EqModule e; e.prepare (sr, 128); e.setParameters (s); e.reset();
            juce::AudioBuffer<float> b (2, sec);
            for (int i = 0; i < sec; ++i) { const float v = 0.25f * std::sin (2.0f * kPi * freq * (float) i / (float) sr); b.setSample (0, i, v); b.setSample (1, i, v); }
            processInBlocks (e, b);
            return gainToDb (rmsOf (b, sec / 2, sec / 2) / (0.25f / std::sqrt (2.0f)));
        };
        // neutro: com tudo em 0 a saida tem que ser identica a entrada
        {
            EqModule e; e.prepare (sr, 128); e.setParameters ({}); e.reset();
            juce::AudioBuffer<float> b; b.makeCopyOf (di2);
            processInBlocks (e, b);
            float maxDiff = 0;
            for (int i = 0; i < b.getNumSamples(); ++i) maxDiff = std::max (maxDiff, std::abs (b.getSample (0, i) - di2.getSample (0, i)));
            std::cout << "  Tudo em 0: maior diferenca para a entrada = " << juce::String (gainToDb (maxDiff + 1e-12f), 0) << " dBFS\n";
        }
        const char* names[] = { "Low 100 Hz", "Low-mid 250 Hz", "Mid 800 Hz", "High-mid 2.2 kHz", "High 5 kHz" };
        std::cout << "  Cada banda em +6 dB, medido na frequencia da banda (e numa oitava acima):\n";
        for (int band = 0; band < 5; ++band)
        {
            EqModule::Settings s;
            float* f[] = { &s.low, &s.lowMid, &s.mid, &s.highMid, &s.high };
            *f[band] = 6.0f;
            const float fc = EqModule::kFreqs[band];
            std::cout << "    " << juce::String (names[band]).paddedRight (' ', 18) << juce::String (gainAt (s, band == 0 ? 50.0f : (band == 4 ? 10000.0f : fc)), 1).paddedLeft (' ', 5)
                      << " dB  (oitava acima: " << juce::String (gainAt (s, fc * 2.0f), 1) << " dB)\n";
        }
        EqModule::Settings cut; cut.lowCut = 100.0f; cut.highCut = 5000.0f;
        std::cout << "  Low cut 100 Hz: " << juce::String (gainAt (cut, 50.0f), 1) << " dB em 50 Hz, " << juce::String (gainAt (cut, 100.0f), 1)
                  << " dB em 100 Hz | High cut 5 kHz: " << juce::String (gainAt (cut, 5000.0f), 1) << " dB em 5 kHz, " << juce::String (gainAt (cut, 10000.0f), 1) << " dB em 10 kHz\n";
    }


    // ---------------- Pitch ----------------
    std::cout << "\n== Pitch: afinacao da saida (seno de 220 Hz) ==\n";
    {
        auto sine = [&] (std::initializer_list<float> fs, int len)
        {
            juce::AudioBuffer<float> b (2, len);
            for (int i = 0; i < len; ++i)
            {
                float v = 0;
                for (float f : fs) v += 0.25f * std::sin (2.0f * kPi * f * (float) i / (float) sr);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            return b;
        };
        struct Cfg { const char* name; int mode; float semis, sub, up, dry; float expectRatio; };
        const Cfg cfgs[] = { { "Transpose -1", 1, -1, 0, 0, 0, std::exp2 (-1.0f / 12) }, { "Transpose -5", 1, -5, 0, 0, 0, std::exp2 (-5.0f / 12) },
                             { "Transpose +7", 1, 7, 0, 0, 0, std::exp2 (7.0f / 12) },   { "Oitava abaixo", 0, 0, 100, 0, 0, 0.5f },
                             { "Oitava acima", 0, 0, 0, 100, 0, 2.0f } };
        for (int engine = 0; engine < 2; ++engine)
        {
            std::cout << "  " << (engine == 0 ? "Low latency" : "Quality") << ":";
            for (const auto& c : cfgs)
            {
                PitchModule pm; pm.prepare (sr, 128);
                pm.setParameters (c.mode, engine, c.semis, 8, c.sub, c.up, c.dry, 100); pm.reset();
                pm.setParameters (c.mode, engine, c.semis, 8, c.sub, c.up, c.dry, 100);
                auto b = sine ({ 220.0f }, 2 * sec);
                processInBlocks (pm, b);
                // pico do espectro de 0,74 s (o grao do Low latency oscila de fase; a media e o que o ouvido ouve)
                const int order = 15, N = 1 << order;
                juce::dsp::FFT fft (order);
                std::vector<float> d ((size_t) (2 * N), 0.0f);
                for (int i = 0; i < N; ++i) d[(size_t) i] = b.getSample (0, b.getNumSamples() - N + i) * (0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) N));
                fft.performFrequencyOnlyForwardTransform (d.data());
                int best = 1; for (int k = 2; k < N / 2 - 1; ++k) if (d[(size_t) k] > d[(size_t) best]) best = k;
                const float a = std::log (d[(size_t) best - 1] + 1e-12f), m0 = std::log (d[(size_t) best] + 1e-12f), z = std::log (d[(size_t) best + 1] + 1e-12f);
                const float freq = ((float) best + 0.5f * (a - z) / (a - 2 * m0 + z)) * (float) sr / (float) N;
                const float cents = 1200.0f * std::log2 (freq / (220.0f * c.expectRatio));
                std::cout << "  " << c.name << " " << juce::String (freq, 1) << " Hz (" << (cents >= 0 ? "+" : "") << juce::String (cents, 1) << " c)";
            }
            std::cout << "\n";
        }

        // acorde (G maior em senos) descendo 2 semitons: quanto da energia cai nas notas certas
        std::cout << "  Acorde G-B-D transposto -2 st: energia nas 3 notas esperadas (resto = artefato)\n";
        auto cleanFraction = [&] (const juce::AudioBuffer<float>& b, std::initializer_list<float> targets)
        {
            const int order = 15, N = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> d ((size_t) (2 * N), 0.0f);
            const int start = b.getNumSamples() - N;
            for (int i = 0; i < N; ++i)
                d[(size_t) i] = b.getSample (0, start + i) * (0.5f - 0.5f * std::cos (2.0f * kPi * (float) i / (float) N));
            fft.performFrequencyOnlyForwardTransform (d.data());
            double total = 0, inside = 0;
            for (int k = 1; k < N / 2; ++k)
            {
                const double f = (double) k * sr / N, e = (double) d[(size_t) k] * d[(size_t) k];
                total += e;
                for (float t : targets) if (std::abs (f - t) < t * 0.02) { inside += e; break; }
            }
            return 100.0 * inside / (total + 1e-30);
        };
        const float r2 = std::exp2 (-2.0f / 12.0f);
        struct Chord { const char* name; std::vector<float> f; };
        const Chord chords[] = { { "nota A3 sozinha ", { 220.0f } }, { "G-B-D grave      ", { 196.0f, 246.94f, 293.66f } },
                                 { "E-G#-B agudo     ", { 329.63f, 415.3f, 493.88f } } };
        for (const auto& ch : chords)
        {
            std::cout << "    " << ch.name;
            for (int engine = 0; engine < 2; ++engine)
            {
                PitchModule pm; pm.prepare (sr, 128);
                pm.setParameters (1, engine, -2, 8, 0, 0, 0, 100); pm.reset();
                pm.setParameters (1, engine, -2, 8, 0, 0, 0, 100);
                juce::AudioBuffer<float> b (2, 3 * sec);
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    float v = 0;
                    for (float f : ch.f) v += 0.25f * std::sin (2.0f * kPi * f * (float) i / (float) sr);
                    b.setSample (0, i, v); b.setSample (1, i, v);
                }
                processInBlocks (pm, b);
                double inside = 0;
                if (ch.f.size() == 1) inside = cleanFraction (b, { ch.f[0] * r2 });
                else inside = cleanFraction (b, { ch.f[0] * r2, ch.f[1] * r2, ch.f[2] * r2 });
                std::cout << "  " << (engine == 0 ? "Low latency" : "Quality") << " " << juce::String (inside, 1) << " %";
            }
            std::cout << "\n";
        }
        std::cout << "\n  Atraso medido (ataque de uma nota, Transpose -2):";
        for (int engine = 0; engine < 2; ++engine)
        {
            PitchModule pm; pm.prepare (sr, 128);
            pm.setParameters (1, engine, -2, 8, 0, 0, 0, 100); pm.reset();
            pm.setParameters (1, engine, -2, 8, 0, 0, 0, 100);
            juce::AudioBuffer<float> b (2, sec); b.clear();
            for (int i = sec / 4; i < sec; ++i) { const float v = 0.3f * std::sin (2.0f * kPi * 330.0f * (float) i / (float) sr); b.setSample (0, i, v); b.setSample (1, i, v); }
            processInBlocks (pm, b);
            const float target = 0.5f * b.getMagnitude (0, sec - 4000, 4000);
            int k = sec / 4; while (k < sec && std::abs (b.getSample (0, k)) < target) ++k;
            std::cout << "  " << (engine == 0 ? "Low latency" : "Quality") << " " << juce::String ((k - sec / 4) * 1000.0 / sr, 1) << " ms";
        }
        std::cout << "\n";
    }

    std::cout << "  Custo de CPU (guitarra real, % de um nucleo em tempo real):";
    for (int engine = 0; engine < 2; ++engine)
        for (int mode : { 0, 1 })
        {
            PitchModule pm; pm.prepare (sr, 128);
            pm.setParameters (mode, engine, -5, 8, 70, 50, 100, 100); pm.reset();
            juce::AudioBuffer<float> b; b.makeCopyOf (di2);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            processInBlocks (pm, b);
            const double secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            std::cout << "  " << (engine == 0 ? "LowLat" : "Quality") << (mode == 0 ? " Octave(2 vozes) " : " Transpose ")
                      << juce::String (100.0 * secs / (b.getNumSamples() / sr), 2) << " %";
        }
    std::cout << "\n";

    // ---------------- Wah ----------------
    std::cout << "\n== Wah (Fixed): frequencia do pico por posicao do pedal ==\n ";
    for (float pos : { 0.0f, 5.0f, 10.0f })
    {
        float bestF = 0, bestG = -100;
        for (int k = 0; k < 60; ++k)
        {
            const float f = 150.0f * std::pow (2.0f, (float) k / 12.0f);
            if (f > 6000) break;
            WahModule w; w.prepare (sr, 128); w.setParameters (2, pos, 5, 1.5f, 5, 100); w.reset();
            juce::AudioBuffer<float> b (2, sec / 2);
            for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.1f * std::sin (2.0f * kPi * f * (float) i / (float) sr); b.setSample (0, i, v); b.setSample (1, i, v); }
            processInBlocks (w, b);
            const float g = gainToDb (rmsOf (b, sec / 4, sec / 4) / (0.1f / std::sqrt (2.0f)));
            if (g > bestG) { bestG = g; bestF = f; }
        }
        std::cout << "  posicao " << juce::String (pos, 0) << ": " << juce::roundToInt (bestF) << " Hz (+" << juce::String (bestG, 1) << " dB)";
    }
    std::cout << "\n  Volume com a guitarra (mix 100%):";
    for (int mode = 0; mode < 3; ++mode)
    {
        WahModule w; w.prepare (sr, 128); w.setParameters (mode, 2, 6, 1.5f, 5, 100); w.reset();
        juce::AudioBuffer<float> b; b.makeCopyOf (di2);
        processInBlocks (w, b);
        const char* names[] = { "Envelope", "LFO", "Fixed" };
        std::cout << "  " << names[mode] << " " << juce::String (gainToDb (rmsOf (b, 0, b.getNumSamples()) / diRms), 1) << " dB";
    }
    std::cout << "\n";

    // ---------------- Mod: flanger e vibrato ----------------
    std::cout << "\n== Mod: Flanger e Vibrato ==\n";
    {
        ModModule m; m.prepare (sr, 128); m.setParameters (4, 5.0f, 10.0f, 50, 0); m.reset(); m.setParameters (4, 5.0f, 10.0f, 50, 0);
        juce::AudioBuffer<float> b (2, 2 * sec);
        for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.3f * std::sin (2.0f * kPi * 440.0f * (float) i / (float) sr); b.setSample (0, i, v); b.setSample (1, i, v); }
        processInBlocks (m, b);
        // frequencia instantanea por cruzamentos de zero em janelas de 10 ms
        float lo = 1e9f, hi = 0;
        int last = -1; std::vector<int> zc;
        for (int i = sec / 2; i < 2 * sec; ++i) if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) zc.push_back (i);
        for (size_t k = 4; k < zc.size(); ++k)
        {
            const float f = 4.0f * (float) sr / (float) (zc[k] - zc[k - 4]);
            lo = std::min (lo, f); hi = std::max (hi, f);
        }
        juce::ignoreUnused (last);
        std::cout << "  Vibrato 5 Hz depth 10: " << juce::String (1200.0f * std::log2 (lo / 440.0f), 0) << " a +" << juce::String (1200.0f * std::log2 (hi / 440.0f), 0) << " cents\n";
        for (float tex : { 0.0f, 8.0f })
        {
            ModModule f; f.prepare (sr, 128); f.setParameters (3, 0.3f, 6.0f, 50, tex); f.reset();
            juce::AudioBuffer<float> g; g.makeCopyOf (di2);
            processInBlocks (f, g);
            std::cout << "  Flanger texture " << juce::String (tex, 0) << ": volume " << juce::String (gainToDb (rmsOf (g, 0, g.getNumSamples()) / diRms), 1)
                      << " dB, pico " << juce::String (gainToDb (g.getMagnitude (0, 0, g.getNumSamples())), 1) << " dBFS\n";
        }
    }

    // ---------------- Mod: modos novos (0.7) ----------------
    std::cout << "\n== Mod: Rotary, Uni-Vibe, Ensemble, Harmonic e Pattern tremolo ==\n";
    {
        auto sine = [&] (std::initializer_list<std::pair<float, float>> parts, int len)
        {
            juce::AudioBuffer<float> b (2, len);
            for (int i = 0; i < len; ++i)
            {
                float v = 0; for (auto [hz, a] : parts) v += a * std::sin (2.0f * kPi * hz * (float) i / (float) sr);
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            return b;
        };
        // envelope de pico em janelas (canal c), opcionalmente depois de um passa-banda
        auto envelope = [&] (const juce::AudioBuffer<float>& b, int c, int start, double hopSec, float bandHz = 0)
        {
            Biquad bp; if (bandHz > 0) bp.set (Biquad::Type::bandPass, sr, bandHz, 2.0f);
            std::vector<float> env; const int hop = (int) (hopSec * sr);
            float pk = 0; int k = 0;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float x = bandHz > 0 ? bp.process (b.getSample (c, i), 0) : b.getSample (c, i);
                if (i < start) continue;
                pk = std::max (pk, std::abs (x));
                if (++k == hop) { env.push_back (pk); pk = 0; k = 0; }
            }
            return env;
        };
        auto corr = [] (const std::vector<float>& a, const std::vector<float>& b)
        {
            const size_t n = std::min (a.size(), b.size()); double ma = 0, mb = 0;
            for (size_t i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
            ma /= (double) n; mb /= (double) n;
            double sab = 0, saa = 0, sbb = 0;
            for (size_t i = 0; i < n; ++i) { sab += (a[i] - ma) * (b[i] - mb); saa += (a[i] - ma) * (a[i] - ma); sbb += (b[i] - mb) * (b[i] - mb); }
            return sab / std::sqrt (saa * sbb + 1e-20);
        };
        auto swingDb = [] (const std::vector<float>& e) { const auto [mn, mx] = std::minmax_element (e.begin(), e.end()); return gainToDb (*mx / std::max (*mn, 1e-9f)); };

        // volume na guitarra (todos os modos novos, ajustes padrao do app) e estereo
        const char* names[] = { "Rotary", "Uni-Vibe", "Ensemble", "Harmonic tremolo", "Pattern tremolo" };
        for (int mode = 5; mode <= 9; ++mode)
        {
            ModModule m; m.prepare (sr, 128);
            const float mix = mode == 5 ? 100.0f : 50.0f, rate = mode == 5 ? 0.8f : mode == 9 ? 2.0f : 1.5f;
            m.setParameters (mode, rate, 5.0f, mix, 4.0f, 0); m.reset();
            juce::AudioBuffer<float> g; g.makeCopyOf (di2);
            processInBlocks (m, g);
            bool finite = true;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < g.getNumSamples(); ++i) finite = finite && std::isfinite (g.getSample (c, i));
            const float lvl = gainToDb (rmsOf (g, 0, g.getNumSamples()) / diRms);
            double sLL = 0, sRR = 0, sLR = 0;
            for (int i = 0; i < g.getNumSamples(); ++i) { const double l = g.getSample (0, i), r = g.getSample (1, i); sLL += l * l; sRR += r * r; sLR += l * r; }
            const double lr = sLR / std::sqrt (sLL * sRR + 1e-20);
            check (finite && std::abs (lvl) < 2.5f, juce::String (names[mode - 5]) + ": volume na guitarra " + juce::String (lvl, 1)
                   + " dB (limite +-2.5), correlacao L/R " + juce::String (lr, 2));
            if (mode == 5 || mode == 7) check (lr < 0.9, juce::String (names[mode - 5]) + " abre em estereo (correlacao L/R " + juce::String (lr, 2) + " < 0.9)");
        }

        // Rotary rapido: Doppler na corneta (2 kHz) e inercia ao trocar slow -> fast
        {
            ModModule m; m.prepare (sr, 128); m.setParameters (5, 6.7f, 5.0f, 100.0f, 0.0f); m.reset();
            auto b = sine ({ { 2000.0f, 0.3f } }, 3 * sec);
            processInBlocks (m, b);
            std::vector<int> zc;
            for (int i = sec; i < 3 * sec; ++i) if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) zc.push_back (i);
            float lo = 1e9f, hi = 0;
            for (size_t k = 20; k < zc.size(); k += 4)
            {
                const float f = 20.0f * (float) sr / (float) (zc[k] - zc[k - 20]);
                lo = std::min (lo, f); hi = std::max (hi, f);
            }
            const float cents = 1200.0f * std::log2 (hi / lo) * 0.5f;
            const float am = swingDb (envelope (b, 0, sec, 0.01));
            check (cents > 6.0f && cents < 60.0f && am > 2.0f && am < 14.0f,
                   "Rotary fast (6.7 Hz): Doppler +-" + juce::String (cents, 1) + " cents e volume variando " + juce::String (am, 1) + " dB na corneta");

            ModModule s; s.prepare (sr, 128); s.setParameters (5, 0.8f, 5.0f, 100.0f, 0.0f); s.reset();
            juce::AudioBuffer<float> q (2, 128); 
            auto runFor = [&] (double secs) { for (int k = 0; k < (int) (secs * sr / 128); ++k) { q.clear(); s.process (q); } };
            runFor (0.5);
            s.setParameters (5, 6.7f, 5.0f, 100.0f, 0.0f);
            runFor (0.3); const float at03 = s.getHornSpeed();
            runFor (2.7); const float at3 = s.getHornSpeed();
            check (at03 < 4.0f && at3 > 6.3f, "Rotary acelera com inercia: corneta em " + juce::String (at03, 1) + " Hz depois de 0.3 s e "
                   + juce::String (at3, 1) + " Hz depois de 3 s (alvo 6.7)");
        }

        // Uni-Vibe: os notches andam (energia em 400 Hz sobe e desce com o LFO); 100% = vibrato (afinacao oscila)
        {
            ModModule m; m.prepare (sr, 128); m.setParameters (6, 2.0f, 6.0f, 50.0f, 4.0f); m.reset();
            juce::AudioBuffer<float> n (2, 3 * sec);
            juce::Random rnd (7);
            for (int i = 0; i < n.getNumSamples(); ++i) { const float v = 0.2f * (rnd.nextFloat() * 2 - 1); n.setSample (0, i, v); n.setSample (1, i, v); }
            processInBlocks (m, n);
            const float sw = swingDb (envelope (n, 0, sec, 0.025, 400.0f));
            ModModule v; v.prepare (sr, 128); v.setParameters (6, 2.0f, 6.0f, 100.0f, 4.0f); v.reset();
            auto b = sine ({ { 440.0f, 0.3f } }, 3 * sec);
            processInBlocks (v, b);
            std::vector<int> zc;
            for (int i = sec; i < 3 * sec; ++i) if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) zc.push_back (i);
            float lo = 1e9f, hi = 0;
            for (size_t k = 8; k < zc.size(); k += 2) { const float f = 8.0f * (float) sr / (float) (zc[k] - zc[k - 8]); lo = std::min (lo, f); hi = std::max (hi, f); }
            const float cents = 1200.0f * std::log2 (hi / lo) * 0.5f;
            check (sw > 6.0f && cents > 5.0f && cents < 80.0f, "Uni-Vibe: notches varrendo (400 Hz oscila " + juce::String (sw, 1)
                   + " dB) e no Mix 100% vira vibrato (+-" + juce::String (cents, 1) + " cents)");
        }

        // Harmonic: graves (150 Hz) e agudos (3 kHz) pulsam em oposicao
        {
            ModModule m; m.prepare (sr, 128); m.setParameters (8, 4.0f, 8.0f, 50.0f, 3.0f); m.reset();
            auto b = sine ({ { 150.0f, 0.25f }, { 3000.0f, 0.25f } }, 3 * sec);
            processInBlocks (m, b);
            const auto lowE = envelope (b, 0, sec, 0.01, 150.0f), highE = envelope (b, 0, sec, 0.01, 3000.0f);
            const double c = corr (lowE, highE);
            check (c < -0.6 && swingDb (lowE) > 4.0f, "Harmonic tremolo: graves e agudos em oposicao (correlacao " + juce::String (c, 2)
                   + ", graves variando " + juce::String (swingDb (lowE), 1) + " dB)");
        }

        // Pattern: conta os ataques por segundo a 120 BPM (Rate 2 Hz)
        {
            const int expected[] = { 8, 4, 6, 6, 3, 2 };
            juce::String report; bool ok = true;
            for (int pat = 0; pat < ModModule::kNumPatterns; ++pat)
            {
                ModModule m; m.prepare (sr, 128); m.setParameters (9, 2.0f, 10.0f, 50.0f, 0.0f, pat); m.reset();
                auto b = sine ({ { 1000.0f, 0.3f } }, 5 * sec);
                processInBlocks (m, b);
                const auto e = envelope (b, 0, sec, 0.002);
                const float top = *std::max_element (e.begin(), e.end());
                const float hiTh = top * (pat == 5 ? 0.85f : 0.5f), loTh = top * (pat == 5 ? 0.6f : 0.15f);   // Accents: so os passos fortes contam
                int rises = 0; bool up = e[0] > hiTh;
                for (const float x : e) { if (! up && x > hiTh) { up = true; ++rises; } else if (up && x < loTh) up = false; }
                const float perSec = (float) rises / 4.0f;
                ok = ok && std::abs (perSec - (float) expected[pat]) < 0.6f;
                report << ModModule::patternName (pat) << " " << juce::String (perSec, 1) << "/s  ";
            }
            check (ok, "Pattern tremolo a 120 BPM, ataques por segundo: " + report + "(esperado 8, 4, 6, 6, 3 e 2 fortes)");
        }
    }

    // ---------------- Looper ----------------
    std::cout << "\n== Looper ==\n";
    {
        Looper lp; lp.prepare (sr);
        const int blk = 128;
        auto run = [&] (juce::AudioBuffer<float>& b) { for (int p = 0; p < b.getNumSamples(); p += blk) { const int n = juce::jmin (blk, b.getNumSamples() - p); lp.process (b.getWritePointer (0, p), b.getWritePointer (1, p), n); } };
        juce::AudioBuffer<float> a (2, sec), silence (2, sec), b2 (2, sec);
        for (int i = 0; i < sec; ++i) { const float v = 0.2f * std::sin (2.0f * kPi * 300.0f * (float) i / (float) sr); a.setSample (0, i, v); a.setSample (1, i, v); }
        silence.clear();
        lp.send (Looper::Command::recDub); juce::AudioBuffer<float> rec; rec.makeCopyOf (a); run (rec);   // grava 1 s
        lp.send (Looper::Command::recDub);                                                            // fecha e toca
        juce::AudioBuffer<float> play; play.makeCopyOf (silence); run (play);
        float err = 0; for (int i = 1000; i < sec - 1000; ++i) err = std::max (err, std::abs (play.getSample (0, i) - a.getSample (0, i)));
        std::cout << "  Loop de " << juce::String (lp.getLengthSeconds(), 3) << " s; reproducao = gravacao? maior diferenca " << juce::String (gainToDb (err + 1e-12f), 0) << " dB\n";
        lp.send (Looper::Command::recDub);                         // overdub: soma a mesma onda
        juce::AudioBuffer<float> dub; dub.makeCopyOf (a); run (dub);
        lp.send (Looper::Command::recDub);                         // volta a so tocar
        play.makeCopyOf (silence); run (play);
        const float afterDub = rmsOf (play, 0, sec) / rmsOf (a, 0, sec);
        lp.send (Looper::Command::undo);
        play.makeCopyOf (silence); run (play);
        const float afterUndo = rmsOf (play, 0, sec) / rmsOf (a, 0, sec);
        std::cout << "  Volume do loop: depois do overdub x" << juce::String (afterDub, 2) << " (esperado x2), depois do undo x" << juce::String (afterUndo, 2) << " (esperado x1)\n";
        lp.send (Looper::Command::clear);
        play.makeCopyOf (silence); run (play);
        std::cout << "  Depois do Clear: " << (play.getMagnitude (0, 0, sec) == 0.0f ? "silencio" : "AINDA TOCA") << "\n";
    }

    // ---------------- Ordem salva por versoes antigas ----------------
    std::cout << "\n== Ordem dos blocos: migracao ==\n";
    {
        GuitarProcessor proc;
        auto withOrderAttr = [&] (const char* attr, const juce::String& value)
        {
            auto xml = proc.createStateXml();
            xml->removeAttribute (ids::chainOrderList.toString());
            xml->setAttribute (attr, value);
            proc.restoreStateXml (*xml);
            return GuitarProcessor::orderToString (proc.getOrder());
        };
        // v2 (5 blocos, reverb antes do delay): 0 drive,1 amp,2 cab,4 reverb,3 delay
        const int old5 = 0 | (1 << 3) | (2 << 6) | (4 << 9) | (3 << 12);
        std::cout << "  5 blocos (reverb antes do delay) -> " << withOrderAttr ("chainOrder", juce::String (old5)) << "\n";
        // v9 (8 blocos, eq antes do amp): comp,drive,eq,amp,cab,mod,delay,reverb = 6,0,7,1,2,5,3,4
        const int ids8[] = { 6, 0, 7, 1, 2, 5, 3, 4 };
        int old8 = 0; for (int i = 0; i < 8; ++i) old8 |= ids8[i] << (3 * i);
        std::cout << "  8 blocos (EQ antes do Amp)      -> " << withOrderAttr ("chainOrder", juce::String (old8)) << "\n";
        std::cout << "  texto parcial \"rev,drv,amp\"      -> " << withOrderAttr ("chainOrderList", "rev,drv,amp") << "\n";
    }

    // ---------------- Caudas: desligar o delay nao corta os ecos ----------------
    std::cout << "\n== Caudas (delay 300 ms ligado, depois desligado) ==\n";
    {
        GuitarProcessor proc;
        proc.prepareToPlay (sr, 128);
        proc.updateCabImpulseNow();
        juce::Thread::sleep (400);
        auto set = [&] (const juce::String& id, float v) { auto* prm = proc.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
        set (ids::dlyOn, 1); set (ids::dlyMode, 0); set (ids::dlyTime, 300); set (ids::dlyFeedback, 50); set (ids::dlyMix, 50);
        set (ids::revOn, 0); set (ids::gateOn, 0);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> io (2, 128);
        std::vector<float> outEnv;
        const int total = (int) (2.5 * sr / 128);
        for (int blk = 0; blk < total; ++blk)
        {
            io.clear();
            if (blk < (int) (0.1 * sr / 128))   // 100 ms de nota
                for (int i = 0; i < 128; ++i) { const float v = 0.3f * std::sin (2.0f * kPi * 330.0f * (float) (blk * 128 + i) / (float) sr); io.setSample (0, i, v); io.setSample (1, i, v); }
            if (blk == (int) (0.2 * sr / 128)) set (ids::dlyOn, 0);   // desliga logo depois da nota
            proc.processBlock (io, midi);
            outEnv.push_back (io.getMagnitude (0, 0, 128));
        }
        auto peakIn = [&] (double t0, double t1) { float m = 0; for (int k = (int) (t0 * sr / 128); k < (int) (t1 * sr / 128); ++k) m = std::max (m, outEnv[(size_t) k]); return gainToDb (m + 1e-9f); };
        std::cout << "  nota (0-0,1 s): " << juce::String (peakIn (0.0, 0.1), 1) << " dBFS | delay desligado em 0,2 s\n";
        std::cout << "  pico do eco 1 (0,30-0,45 s): " << juce::String (peakIn (0.30, 0.45), 1) << " dBFS | eco 2 (0,60-0,75 s): "
                  << juce::String (peakIn (0.60, 0.75), 1) << " dBFS | 2,2-2,5 s: " << juce::String (peakIn (2.2, 2.5), 1) << " dBFS\n";
    }

    // ---------------- Gabinete: resposta em frequencia dos IRs internos ----------------
    std::cout << "\n== Gabinete: resposta (dB) por frequencia, relativo a 1 kHz ==\n";
    const float freqs[] = { 80, 120, 250, 500, 1000, 2000, 3000, 4000, 6000, 8000 };
    std::cout << "  " << juce::String().paddedRight (' ', 14);
    for (float f : freqs) std::cout << juce::String ((int) f).paddedLeft (' ', 7);
    std::cout << "\n";
    for (int model = 0; model < 3; ++model)
    {
        auto ir = CabModule::generateImpulse (model, sr);
        std::vector<float> mags;
        for (float fc : freqs)
        {
            double power = 0;  // media de energia em 1/3 de oitava em torno de fc
            for (int k = -3; k <= 3; ++k)
            {
                const double f = fc * std::pow (2.0, k / 18.0);
                double re = 0, im = 0;
                for (int i = 0; i < ir.getNumSamples(); ++i)
                {
                    const double w = 2.0 * juce::MathConstants<double>::pi * f * i / sr;
                    re += ir.getSample (0, i) * std::cos (w);
                    im -= ir.getSample (0, i) * std::sin (w);
                }
                power += re * re + im * im;
            }
            mags.push_back ((float) std::sqrt (power / 7.0));
        }
        const float ref = mags[4];
        std::cout << "  " << cabModelNames()[model].paddedRight (' ', 14);
        for (float m : mags) std::cout << juce::String (gainToDb (m / ref), 1).paddedLeft (' ', 7);
        std::cout << "\n";
    }
    std::cout << (failures == 0 ? "Todos os testes dos modulos passaram.\n" : "Ha testes dos modulos falhando.\n");
    return failures == 0 ? 0 : 1;
}

//==============================================================================
// Testes das ferramentas de pratica e do plugin: MIDI, tocar junto, bateria e o VST3 carregado num host.
static float zeroCrossFreq (const float* x, int n, double sr)
{
    int crossings = 0, first = -1, last = -1;
    for (int i = 1; i < n; ++i)
        if (x[i - 1] <= 0.0f && x[i] > 0.0f) { if (first < 0) first = i; last = i; ++crossings; }
    return crossings > 1 ? (float) ((crossings - 1) * sr / (double) (last - first)) : 0.0f;
}


//==============================================================================
// Capturas NAM: carga, conversao de taxa, volume, CPU e o caminho completo pelo processador.
static float toneLevel (const float* x, int n, double sr, double hz)
{
    // Goertzel: amplitude da componente em hz
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / sr, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    return (float) (std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) * 2.0 / n);
}

static juce::AudioBuffer<float> loadDi (const juce::File& f)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    juce::AudioBuffer<float> di;
    if (reader == nullptr) return di;
    di.setSize (1, (int) reader->lengthInSamples);
    reader->read (&di, 0, (int) reader->lengthInSamples, 0, true, false);
    const float peak = di.getMagnitude (0, 0, di.getNumSamples());
    if (peak > 0.0f) di.applyGain (dbToGain (-8.0f) / peak);
    return di;
}

static int runCaptureTests (const juce::StringArray& args)
{
    int failures = 0;
    auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << "  " << (ok ? "ok    " : "FALHOU") << "  " << what << "\n";
        if (! ok) ++failures;
    };

    juce::Array<juce::File> models;
    const int namArg = args.indexOf ("--nam");
    if (namArg >= 0 && namArg + 1 < args.size()) models.add (juce::File::getCurrentWorkingDirectory().getChildFile (args[namArg + 1]));
    const auto examples = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("dev/sdk/NeuralAmpModelerCore-0.6.2/example_models");
    for (auto name : { "A2.nam", "wavenet_a1_standard.nam" })
        if (examples.getChildFile (name).existsAsFile()) models.add (examples.getChildFile (name));

    std::cout << "\n== Capturas NAM (modelos de exemplo do NAM) ==\n";
    if (models.isEmpty()) { check (false, "nenhum .nam encontrado"); return failures; }

    for (const auto& file : models)
    {
        std::cout << "  -- " << file.getFileName() << "\n";
        float rms[2] {}, fund[2] {};
        int loadedCount = 0;
        for (int r = 0; r < 2; ++r)
        {
            const double sr = r == 0 ? 48000.0 : 44100.0;
            std::string error;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            auto model = NamModel::load (file.getFullPathName().toWideCharPointer(), sr, 128, error);
            const auto loadMs = juce::Time::getMillisecondCounterHiRes() - t0;
            if (model == nullptr) { check (false, "carregar a " + juce::String (sr / 1000.0, 1) + " kHz: " + juce::String (error)); continue; }
            ++loadedCount;

            // 4 s de 220 Hz a -12 dBFS, em blocos de 128; mede o ultimo segundo
            const int n = (int) (4 * sr);
            std::vector<float> x ((size_t) n), y ((size_t) n);
            for (int i = 0; i < n; ++i) x[(size_t) i] = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            for (int pos = 0; pos < n; pos += 128)
                model->process (x.data() + pos, y.data() + pos, juce::jmin (128, n - pos));
            const double secs = (juce::Time::getMillisecondCounterHiRes() - t1) / 1000.0;

            bool finite = true;
            for (float v : y) finite = finite && std::isfinite (v);
            const int last = (int) sr;
            const float* tail = y.data() + n - last;
            double sq = 0; for (int i = 0; i < last; ++i) sq += (double) tail[i] * tail[i];
            rms[r] = gainToDb ((float) std::sqrt (sq / last) * model->getNormalisationGain());
            const float at220 = toneLevel (tail, last, sr, 220.0), at202 = toneLevel (tail, last, sr, 202.1), at240 = toneLevel (tail, last, sr, 239.5);
            fund[r] = gainToDb (at220) - gainToDb (juce::jmax (at202, at240));

            check (finite && rms[r] > -60.0f,
                   juce::String (sr / 1000.0, 1) + " kHz" + (model->isResampling() ? " (convertido de/para " + juce::String (model->getModelRate() / 1000.0, 1) + " kHz)" : juce::String())
                   + ": " + juce::String (model->getDescription()) + ", carregou em " + juce::String (juce::roundToInt (loadMs)) + " ms, RMS normalizado "
                   + juce::String (rms[r], 1) + " dB, " + juce::String (juce::roundToInt (4.0 / secs)) + "x tempo real");
            check (fund[r] > 20.0f, "  o 220 Hz continua em 220 Hz (" + juce::String (juce::roundToInt (fund[r])) + " dB acima de 202/240 Hz)");
        }
        if (loadedCount == 2) check (std::abs (rms[0] - rms[1]) < 1.5f, "mesmo volume a 48 e 44,1 kHz (diferenca " + juce::String (rms[1] - rms[0], 2) + " dB)");
    }

    // ---- pelo processador completo, com um DI real ----
    std::cout << "\n== Canal Capture no app (DI real) ==\n";
    const auto diFile = GuitarProcessor::getAppFolder().getChildFile ("DI de teste").getChildFile ("Boogiesnakes Gtr3 DI (trecho).wav");
    auto di = loadDi (diFile);
    if (di.getNumSamples() == 0)
    {
        GuitarSynth synth (44100.0);
        di = synth.render (demoSong(), 6.0);
        std::cout << "  (DI real nao encontrado: usando a guitarra sintetizada)\n";
    }
    constexpr double sr = 44100.0;
    auto set = [] (GuitarProcessor& proc, const juce::String& id, float v)
    { auto* prm = proc.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };

    float crunchRms = 0;
    {
        GuitarProcessor proc;
        PresetManager presets (proc);
        presets.load (PresetManager::getFolder().getChildFile (juce::String ("02 Classic Crunch") + PresetManager::extension));
        double secs = 0;
        crunchRms = analyse (runThrough (proc, di, sr, secs), sr, secs).rmsDb;
    }
    {
        GuitarProcessor proc;
        PresetManager presets (proc);
        presets.load (PresetManager::getFolder().getChildFile (juce::String ("02 Classic Crunch") + PresetManager::extension));
        proc.setAmpCapture (models[0]);
        proc.updateCabImpulseNow();
        auto st = proc.getCaptureStatus();
        check (st.loaded && (int) proc.apvts.getRawParameterValue (ids::ampChannel)->load() == 3,
               "Load capture: canal vira Capture, carregada (" + st.description + ")");
        double secs = 0;
        auto out = runThrough (proc, di, sr, secs);
        const auto s = analyse (out, sr, secs);
        check (s.finite && s.rmsDb > -40.0f, "toca o DI: pico " + juce::String (s.peakDb, 1) + " dBFS, RMS " + juce::String (s.rmsDb, 1)
                                             + " dBFS (Crunch interno: " + juce::String (crunchRms, 1) + "), " + juce::String (juce::roundToInt (di.getNumSamples() / sr / secs)) + "x tempo real");
        writeWav (outFolder (args).getChildFile ("Capture - " + models[0].getFileNameWithoutExtension() + ".wav"), out, sr);

        // preset guarda o caminho e reabre a captura
        auto xml = proc.createStateXml();
        GuitarProcessor other;
        other.prepareToPlay (sr, 128);
        other.restoreStateXml (*xml);
        other.updateCabImpulseNow();
        check (other.getCaptureStatus().loaded && other.getAmpCapturePath() == models[0].getFullPathName(), "preset salvo reabre a mesma captura");

        // arquivo sumiu: avisa e toca o Crunch interno (nao fica mudo)
        xml->setAttribute (ids::ampCapturePath.toString(), "C:/nao/existe/amp.nam");
        GuitarProcessor missing;
        missing.restoreStateXml (*xml);
        missing.updateCabImpulseNow();
        const auto ms = missing.getCaptureStatus();
        double secs2 = 0;
        const auto s2 = analyse (runThrough (missing, di, sr, secs2), sr, secs2);
        check (! ms.loaded && ms.error.isNotEmpty() && s2.rmsDb > -40.0f,
               "arquivo ausente: erro \"" + ms.error + "\" e toca o Crunch (RMS " + juce::String (s2.rmsDb, 1) + " dBFS)");

        // trocar de preset (sem captura) libera o modelo
        presets.load (PresetManager::getFolder().getChildFile (juce::String ("01 Crystal Clean") + PresetManager::extension));
        proc.updateCabImpulseNow();
        check (! proc.getCaptureStatus().loaded && proc.getAmpCapturePath().isEmpty(), "preset sem captura descarrega o modelo");
        juce::ignoreUnused (set);
    }

    std::cout << (failures == 0 ? "Todos os testes de captura passaram.\n" : "Ha testes de captura falhando.\n");
    return failures;
}


//==============================================================================
// Sala do gabinete: posicao/distancia/tipo dos mics, segundo mic e mics de sala.
static float bandDb (const juce::AudioBuffer<float>& ir, int ch, double sr, double lo, double hi)
{
    int order = 1;
    while ((1 << order) < ir.getNumSamples()) ++order;
    order = juce::jmax (order, 12);
    juce::dsp::FFT fft (order);
    std::vector<float> d ((size_t) (2 << order), 0.0f);
    std::copy (ir.getReadPointer (ch), ir.getReadPointer (ch) + ir.getNumSamples(), d.begin());
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    double e = 0; int n = 0;
    const int size = 1 << order;
    for (int k = 1; k < size / 2; ++k)
    {
        const double f = k * sr / size;
        if (f >= lo && f < hi) { e += (double) d[(size_t) k] * d[(size_t) k]; ++n; }
    }
    return n > 0 ? (float) (10.0 * std::log10 (e / n + 1e-30)) : -300.0f;
}

static int runCabRoomTests (const juce::StringArray& args)
{
    int failures = 0;
    auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << "  " << (ok ? "ok    " : "FALHOU") << "  " << what << "\n";
        if (! ok) ++failures;
    };
    constexpr double sr = 48000.0;
    std::cout << "\n== Sala do gabinete (mics e ambiente) ==\n";

    GuitarProcessor proc;
    proc.prepareToPlay (sr, 128);
    auto set = [&proc] (const juce::String& id, float v) { auto* prm = proc.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
    auto irNow = [&proc]() { proc.updateCabImpulseNow(); return proc.getCabImpulse(); };
    auto energy = [] (const juce::AudioBuffer<float>& b, int ch) { double e = 0; for (int i = 0; i < b.getNumSamples(); ++i) e += (double) b.getSample (ch, i) * b.getSample (ch, i); return e; };

    // 1) posicao padrao = o IR original (normalizado como antes)
    set (ids::cabModel, 2);
    auto ref = irNow();
    const auto base = CabModule::generateImpulse (2, sr);
    bool same = ref.getNumSamples() == base.getNumSamples();
    double eb = 0; for (int i = 0; i < base.getNumSamples(); ++i) eb += (double) base.getSample (0, i) * base.getSample (0, i);
    const float k = (float) (0.125 / std::sqrt (eb));
    float maxDiff = 0;
    for (int i = 0; same && i < base.getNumSamples(); ++i)
        maxDiff = juce::jmax (maxDiff, std::abs (ref.getSample (0, i) - k * base.getSample (0, i)), std::abs (ref.getSample (1, i) - ref.getSample (0, i)));
    check (same && maxDiff < 1e-6f, "posicao padrao: IR identico ao gabinete original (presets nao mudam), diferenca " + juce::String (maxDiff, 8));

    // 2) do centro (cap) para a borda: menos agudo
    set (ids::cabMicPos, 0); auto atCap = irNow();
    set (ids::cabMicPos, 100); auto atEdge = irNow();
    const float hiCap = bandDb (atCap, 0, sr, 2500, 6000), hiEdge = bandDb (atEdge, 0, sr, 2500, 6000);
    check (hiCap - hiEdge > 6.0f, "cap -> borda do cone: agudos (2,5-6 kHz) caem " + juce::String (hiCap - hiEdge, 1) + " dB");
    set (ids::cabMicPos, 30);

    // 3) efeito de proximidade: colado na tela tem mais grave que a 15 cm
    set (ids::cabMicDist, 0); auto close0 = irNow();
    set (ids::cabMicDist, 15); auto far15 = irNow();
    const float tiltClose = bandDb (close0, 0, sr, 80, 250) - bandDb (close0, 0, sr, 800, 2000);
    const float tiltFar = bandDb (far15, 0, sr, 80, 250) - bandDb (far15, 0, sr, 800, 2000);
    check (tiltClose - tiltFar > 4.0f, "proximidade: 0 cm tem " + juce::String (tiltClose - tiltFar, 1) + " dB a mais de grave (80-250 Hz) que 15 cm");
    set (ids::cabMicDist, 2.5f);

    // 4) tipos de mic
    set (ids::cabMicType, 2); auto ribbon = irNow();
    set (ids::cabMicType, 1); auto cond = irNow();
    set (ids::cabMicType, 0);
    const float hiDyn = bandDb (ref, 0, sr, 5000, 9000);
    check (bandDb (ribbon, 0, sr, 5000, 9000) < hiDyn - 3.0f && bandDb (cond, 0, sr, 5000, 9000) > hiDyn,
           "ribbon mais escuro (" + juce::String (bandDb (ribbon, 0, sr, 5000, 9000) - hiDyn, 1) + " dB em 5-9 kHz), condensador mais aberto (+"
           + juce::String (bandDb (cond, 0, sr, 5000, 9000) - hiDyn, 1) + " dB)");

    // 5) segundo mic 10 cm mais longe: chega 0,29 ms depois (soma com o primeiro = filtro pente, como na vida real)
    set (ids::cabMic2On, 1); set (ids::cabMic2Dist, 12.5f); set (ids::cabMic2Pos, 30); set (ids::cabMic2Type, 0); set (ids::cabMic2Level, 0);
    auto two = irNow();
    int p1 = 0; float v1 = 0;
    for (int i = 0; i < 40; ++i) if (std::abs (ref.getSample (0, i)) > v1) { v1 = std::abs (ref.getSample (0, i)); p1 = i; }
    const int expected = p1 + juce::roundToInt (0.10 / 343.0 * sr);
    // tira o mic 1 da soma: sobra o mic 2
    int peakAt = 0; float peakV = 0;
    for (int i = 0; i < 60; ++i)
    {
        const float only2 = std::abs (two.getSample (0, i) - (i < ref.getNumSamples() ? ref.getSample (0, i) : 0.0f));
        if (only2 > peakV) { peakV = only2; peakAt = i; }
    }
    check (std::abs (peakAt - expected) <= 1, "mic 2 a +10 cm chega " + juce::String (peakAt - p1) + " amostras depois do mic 1 (esperado "
                                               + juce::String (expected - p1) + " = 0,29 ms)");
    set (ids::cabMic2On, 0);

    // 6) sala grande a 60%: cauda longa, estereo de verdade
    set (ids::cabRoom, 60); set (ids::cabRoomSize, 2);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto room = irNow();
    const auto buildMs = juce::Time::getMillisecondCounterHiRes() - t0;
    double cross = 0, el = 0, er = 0;
    const int tail0 = (int) (0.05 * sr);
    for (int i = tail0; i < room.getNumSamples(); ++i)
    { cross += (double) room.getSample (0, i) * room.getSample (1, i); el += (double) room.getSample (0, i) * room.getSample (0, i); er += (double) room.getSample (1, i) * room.getSample (1, i); }
    const double corr = cross / std::sqrt (el * er + 1e-30);
    // decaimento: energia do trecho 0,2-0,4 s contra 0,6-0,8 s
    auto seg = [&] (double a, double b2) { double e = 0; for (int i = (int) (a * sr); i < juce::jmin (room.getNumSamples(), (int) (b2 * sr)); ++i) e += (double) room.getSample (0, i) * room.getSample (0, i); return 10.0 * std::log10 (e + 1e-30); };
    const double drop = seg (0.2, 0.4) - seg (0.6, 0.8);
    check (room.getNumSamples() > (int) (1.0 * sr) && corr < 0.6 && drop > 10.0,
           "sala grande: IR de " + juce::String (room.getNumSamples() / sr, 2) + " s, correlacao L/R da cauda " + juce::String (corr, 2)
           + ", cai " + juce::String (juce::roundToInt (drop)) + " dB em 0,4 s, montado em " + juce::String (juce::roundToInt (buildMs)) + " ms");

    // 7) CPU e audio pelo app com a sala ligada
    {
        auto di = loadDi (GuitarProcessor::getAppFolder().getChildFile ("DI de teste").getChildFile ("Boogiesnakes Gtr3 DI (trecho).wav"));
        if (di.getNumSamples() == 0) { GuitarSynth synth (44100.0); di = synth.render (demoSong(), 6.0); }
        const auto folder = outFolder (args).getChildFile ("Sala do gabinete");
        folder.createDirectory();
        struct Shot { const char* name; float pos, dist; int type; bool mic2; float room; int size; };
        const Shot shots[] = { { "1 Padrao (como antes)", 30, 2.5f, 0, false, 0, 1 }, { "2 No centro (cap) colado", 0, 0.0f, 0, false, 0, 1 },
                               { "3 Na borda do cone", 100, 2.5f, 0, false, 0, 1 }, { "4 Ribbon a 10 cm", 40, 10.0f, 2, false, 0, 1 },
                               { "5 Dinamico + ribbon (2 mics)", 30, 2.5f, 0, true, 0, 1 }, { "6 Sala pequena 40%", 30, 2.5f, 0, false, 40, 0 },
                               { "7 Sala grande 60%", 30, 2.5f, 0, false, 60, 2 } };
        PresetManager presets (proc);
        for (const auto& sh : shots)
        {
            presets.load (PresetManager::getFolder().getChildFile (juce::String ("02 Classic Crunch") + PresetManager::extension));
            set (ids::cabMicPos, sh.pos); set (ids::cabMicDist, sh.dist); set (ids::cabMicType, (float) sh.type);
            set (ids::cabMic2On, sh.mic2 ? 1.0f : 0.0f); set (ids::cabRoom, sh.room); set (ids::cabRoomSize, (float) sh.size);
            double secs = 0;
            auto out = runThrough (proc, di, 44100.0, secs);
            const auto st = analyse (out, 44100.0, secs);
            writeWav (folder.getChildFile (juce::String (sh.name) + ".wav"), out, 44100.0);
            check (st.finite && st.rmsDb > -40.0f, juce::String (sh.name).paddedRight (' ', 30) + " RMS " + juce::String (st.rmsDb, 1) + " dBFS, "
                                                  + juce::String (juce::roundToInt (di.getNumSamples() / 44100.0 / secs)) + "x tempo real");
        }
    }

    std::cout << (failures == 0 ? "Todos os testes da sala passaram.\n" : "Ha testes da sala falhando.\n");
    return failures;
}

static int runPracticeTests (const juce::StringArray& args)
{
    constexpr double sr = 44100.0;
    const int sec = (int) sr;
    int failures = 0;
    auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << "  " << (ok ? "ok    " : "FALHOU") << "  " << what << "\n";
        if (! ok) ++failures;
    };

    // ---------------- MIDI ----------------
    std::cout << "\n== MIDI (mapa de CCs, pelo processBlock) ==\n";
    {
        GuitarProcessor proc;
        proc.prepareToPlay (sr, 128);
        auto& map = proc.midiMap;
        juce::AudioBuffer<float> io (2, 128);
        auto sendCc = [&] (int cc, int value)
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, value), 0);
            io.clear();
            proc.processBlock (io, midi);
        };
        auto wait = [&] (double seconds) { juce::MidiBuffer none; for (int i = 0; i < (int) (seconds * sr / 128); ++i) { io.clear(); proc.processBlock (io, none); } };
        auto value = [&] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };

        map.startLearn (map.paramTarget (ids::ampGain));
        sendCc (20, 64);   // o movimento que ensina nao muda nada
        check (map.ccFor (map.paramTarget (ids::ampGain)) == 20, "MIDI learn: CC 20 ficou ligado ao Amp Gain");
        sendCc (20, 127);
        const float gainMax = value (ids::ampGain);
        sendCc (20, 0);
        const float gainMin = value (ids::ampGain);
        const auto* gp = proc.apvts.getParameter (ids::ampGain);
        check (std::abs (gainMax - gp->convertFrom0to1 (1.0f)) < 1e-3f && std::abs (gainMin - gp->convertFrom0to1 (0.0f)) < 1e-3f,
               "CC 20 = 127/0 leva o Gain ao maximo/minimo (" + juce::String (gainMax, 1) + " / " + juce::String (gainMin, 1) + ")");

        map.startLearn (map.paramTarget (ids::dlyOn));
        sendCc (21, 0);
        const bool before = value (ids::dlyOn) > 0.5f;
        sendCc (21, 127); wait (0.1); sendCc (21, 0);   // pedal momentaneo: pisa e solta
        const bool afterMomentary = value (ids::dlyOn) > 0.5f;
        wait (0.3);
        sendCc (21, 127); wait (1.3); sendCc (21, 0);   // pedal com trava: 127 numa pisada, 0 na outra
        const bool afterLatch = value (ids::dlyOn) > 0.5f;
        check (afterMomentary != before, "pedal momentaneo (127 e 0 em seguida) alterna o Delay uma vez");
        check (afterLatch == afterMomentary, "pedal com trava (127 ... 0 depois de 1,3 s) alterna duas vezes, uma por pisada");

        map.startLearn (MidiMap::actionTarget (MidiMap::Action::nextPreset));
        sendCc (22, 127); sendCc (22, 0);
        map.takePendingActions();
        sendCc (22, 127);
        const auto acts = map.takePendingActions();
        sendCc (22, 127);   // segurando: nao repete
        const auto again = map.takePendingActions();
        check ((acts & (1u << (int) MidiMap::Action::nextPreset)) != 0 && again == 0, "pedal de acao (Next preset) dispara uma vez por pisada");

        juce::MidiBuffer pc;
        pc.addEvent (juce::MidiMessage::programChange (1, 4), 0);
        io.clear(); proc.processBlock (io, pc);
        check (map.takePendingProgram() == 4, "Program Change 5 chega para a tela trocar o preset");

        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-midi-test.xml");
        map.save (tmp);
        MidiMap copy (proc);
        copy.load (tmp);
        tmp.deleteFile();
        check (copy.mappings() == map.mappings(), "mapa salvo e relido igual (" + juce::String ((int) map.mappings().size()) + " ligacoes)");
    }

    // ---------------- Tocar junto ----------------
    std::cout << "\n== Tocar junto (velocidade sem mudar o tom) ==\n";
    {
        // "musica": 220 Hz + harmonico, 6 s, gravada a 48 kHz (o app converte para a taxa do audio)
        const double fileRate = 48000.0;
        const int len = (int) (6.0 * fileRate);
        juce::AudioBuffer<float> song (2, len);
        for (int i = 0; i < len; ++i)
        {
            const double t = i / fileRate;
            const float v = (float) (0.3 * std::sin (2 * juce::MathConstants<double>::pi * 220.0 * t) + 0.1 * std::sin (2 * juce::MathConstants<double>::pi * 660.0 * t));
            song.setSample (0, i, v); song.setSample (1, i, v);
        }
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-song-test.wav");
        writeWav (wav, song, fileRate);
        juce::String error;
        auto track = PlayAlong::readFile (wav, sr, error);
        wav.deleteFile();
        check (track != nullptr && std::abs (track->audio.getNumSamples() / sr - 6.0) < 0.01, "leitura de WAV a 48 kHz convertido para 44,1 kHz (" + juce::String (track != nullptr ? track->audio.getNumSamples() / sr : 0.0, 3) + " s)");
        if (track != nullptr)
        {
            for (float speed : { 1.0f, 0.75f, 0.5f, 1.25f })
            {
                PlayAlong pa;
                pa.prepare (sr);
                pa.setTrack (track);
                pa.setSpeed (speed);
                pa.setVolumeDb (0.0f);
                pa.setPlaying (true);
                juce::AudioBuffer<float> out (2, 4 * sec);
                out.clear();
                for (int p0 = 0; p0 < out.getNumSamples(); p0 += 128)
                    pa.process (out.getWritePointer (0, p0), out.getWritePointer (1, p0), juce::jmin (128, out.getNumSamples() - p0));
                // so o fundamental: passa-baixas simples antes de contar cruzamentos
                std::vector<float> lp ((size_t) (2 * sec));
                float z = 0; for (int i = 0; i < 2 * sec; ++i) { z += 0.06f * (out.getSample (0, sec + i) - z); lp[(size_t) i] = z; }
                const float f = zeroCrossFreq (lp.data(), 2 * sec, sr);
                // estabilidade do volume em janelas de 50 ms (emendas ruins aparecem como buracos)
                float lo = 1e9f, hi = 0;
                for (int w = sec; w + 2205 <= 3 * sec; w += 2205) { const float r = rmsOf (out, w, 2205); lo = std::min (lo, r); hi = std::max (hi, r); }
                const double pos = pa.getPositionSeconds();
                const bool ok = std::abs (f - 220.0f) < 2.0f && gainToDb (hi / lo) < 1.5f && std::abs (pos - 4.0 * speed) < 0.1;
                check (ok, "velocidade " + juce::String (juce::roundToInt (speed * 100)) + "%: tom " + juce::String (f, 1) + " Hz (original 220), avancou "
                               + juce::String (pos, 2) + " s em 4 s, variacao de volume " + juce::String (gainToDb (hi / lo), 2) + " dB");
            }

            PlayAlong pa;
            pa.prepare (sr);
            pa.setTrack (track);
            pa.setLoop (2.0, 3.0);
            pa.seek (2.0);
            pa.setPlaying (true);
            juce::AudioBuffer<float> out (2, 128);
            double lo = 1e9, hi = 0;
            for (int b = 0; b < (int) (4.0 * sr / 128); ++b)
            {
                out.clear();
                pa.process (out.getWritePointer (0), out.getWritePointer (1), 128);
                if (b > 10) { lo = std::min (lo, pa.getPositionSeconds()); hi = std::max (hi, pa.getPositionSeconds()); }
            }
            check (lo >= 1.99 && hi <= 3.05 && pa.isPlaying(), "loop A-B 2,0-3,0 s: ficou entre " + juce::String (lo, 2) + " e " + juce::String (hi, 2) + " s por 4 s");
            const int passes = pa.getLoopPasses();
            check (passes >= 3 && passes <= 4, "voltas do loop contadas (treino de velocidade): " + juce::String (passes) + " em 4 s de um loop de 1 s");

            // contagem ao dar Play: 4 cliques a 120 BPM (2 s) e so depois a musica
            {
                PlayAlong pc;
                pc.prepare (sr);
                pc.setTrack (track);
                pc.setTrackBpm (120.0f);
                pc.setVolumeDb (0.0f);
                pc.setCountIn (1);
                pc.setPlaying (true);
                juce::AudioBuffer<float> o (2, 3 * sec);
                o.clear();
                int beatsSeen = 0, lastBeat = 0;
                for (int p0 = 0; p0 < o.getNumSamples(); p0 += 128)
                {
                    pc.process (o.getWritePointer (0, p0), o.getWritePointer (1, p0), juce::jmin (128, o.getNumSamples() - p0));
                    const int beat = pc.getCountInBeat();
                    if (beat != lastBeat && beat > 0) ++beatsSeen;
                    lastBeat = beat;
                }
                const float click = o.getMagnitude (0, 0, (int) (0.04 * sr));
                const float between = rmsOf (o, (int) (0.1 * sr), (int) (0.35 * sr));        // entre o 1o e o 2o clique
                const float lastGap = rmsOf (o, (int) (1.6 * sr), (int) (0.35 * sr));        // entre o 4o clique e a musica
                const float song = rmsOf (o, (int) (2.3 * sr), (int) (0.5 * sr));
                const double pos = pc.getPositionSeconds();
                check (beatsSeen == 4 && click > 0.1f && between < 1.0e-4f && lastGap < 1.0e-4f && song > 0.1f && std::abs (pos - 1.0) < 0.1,
                       "contagem ao dar Play: " + juce::String (beatsSeen) + " cliques em 2 s (120 BPM), silencio entre eles, musica depois (andou "
                           + juce::String (pos, 2) + " s em 3 s)");
            }

            // contagem antes de cada volta: loop 2-3 s, 120 BPM -> 1 s de musica, 2 s de contagem, de novo do ponto A
            {
                PlayAlong pc;
                pc.prepare (sr);
                pc.setTrack (track);
                pc.setTrackBpm (120.0f);
                pc.setVolumeDb (0.0f);
                pc.setLoop (2.0, 3.0);
                pc.seek (2.0);
                pc.setCountIn (2);
                pc.setPlaying (true);
                juce::AudioBuffer<float> o (2, (int) (6.5 * sr));
                o.clear();
                double posAt35 = -1.0;
                for (int p0 = 0; p0 < o.getNumSamples(); p0 += 128)
                {
                    pc.process (o.getWritePointer (0, p0), o.getWritePointer (1, p0), juce::jmin (128, o.getNumSamples() - p0));
                    if (posAt35 < 0.0 && p0 >= (int) (5.5 * sr)) posAt35 = pc.getPositionSeconds();
                }
                // linha do tempo: contagem 0-2 s, musica 2-3 s (A..B), contagem 3-5 s, musica 5-6 s (A..B)
                const float gap = rmsOf (o, (int) (3.6 * sr), (int) (0.35 * sr));
                const float again = rmsOf (o, (int) (5.2 * sr), (int) (0.5 * sr));
                const int loops = pc.getLoopPasses();
                check (gap < 1.0e-4f && again > 0.1f && loops == 2 && std::abs (posAt35 - 2.5) < 0.1,
                       "contagem antes de cada volta: pausa com cliques entre as voltas, volta do ponto A (aos 5,5 s estava em "
                           + juce::String (posAt35, 2) + " s), " + juce::String (loops) + " voltas completas em 6,5 s");
            }

            // tom: muda a altura sem mudar a velocidade (e combinado com a velocidade)
            struct KeyCase { float semis, speed; };
            for (const auto kc : { KeyCase { 2.0f, 1.0f }, KeyCase { -3.0f, 1.0f }, KeyCase { -3.0f, 0.75f }, KeyCase { 5.0f, 1.25f }, KeyCase { -6.0f, 0.5f } })
            {
                PlayAlong pk;
                pk.prepare (sr);
                pk.setTrack (track);
                pk.setSpeed (kc.speed);
                pk.setPitchSemitones (kc.semis);
                pk.setVolumeDb (0.0f);
                pk.setPlaying (true);
                juce::AudioBuffer<float> o (2, 4 * sec);
                o.clear();
                for (int p0 = 0; p0 < o.getNumSamples(); p0 += 128)
                    pk.process (o.getWritePointer (0, p0), o.getWritePointer (1, p0), juce::jmin (128, o.getNumSamples() - p0));
                std::vector<float> lp ((size_t) (2 * sec));
                float z = 0; for (int i = 0; i < 2 * sec; ++i) { z += 0.06f * (o.getSample (0, sec + i) - z); lp[(size_t) i] = z; }
                const float f = zeroCrossFreq (lp.data(), 2 * sec, sr);
                const float want = 220.0f * std::pow (2.0f, kc.semis / 12.0f);
                float lo2 = 1e9f, hi2 = 0;
                for (int w = sec; w + 2205 <= 3 * sec; w += 2205) { const float r = rmsOf (o, w, 2205); lo2 = std::min (lo2, r); hi2 = std::max (hi2, r); }
                const double pos = pk.getPositionSeconds();
                check (std::abs (f - want) < 2.0f && std::abs (pos - 4.0 * kc.speed) < 0.1 && gainToDb (hi2 / lo2) < 1.5f,
                       "tom " + juce::String (kc.semis > 0 ? "+" : "") + juce::String ((int) kc.semis) + " st, velocidade " + juce::String (juce::roundToInt (kc.speed * 100)) + "%: "
                       + juce::String (f, 1) + " Hz (esperado " + juce::String (want, 1) + "), avancou " + juce::String (pos, 2) + " s em 4 s, variacao "
                       + juce::String (gainToDb (hi2 / lo2), 2) + " dB");
            }
        }
    }

    // ---------------- Andamento ----------------
    std::cout << "\n== Tocar junto: deteccao de andamento ==\n";
    {
        struct TempoCase { double bpm; DrumMachine::Pattern pat; double offset; };
        for (const auto tc : { TempoCase { 120.0, DrumMachine::Pattern::rock, 0.25 }, TempoCase { 93.0, DrumMachine::Pattern::funk, 0.6 },
                               TempoCase { 150.0, DrumMachine::Pattern::rock, 0.1 }, TempoCase { 76.0, DrumMachine::Pattern::halfTime, 0.4 } })
        {
            // 20 s de bateria (com um baixo em colcheias por cima) comecando depois de "offset" s
            const double fileRate = 44100.0;
            const int len = (int) (20.0 * fileRate);
            juce::AudioBuffer<float> song (2, len);
            song.clear();
            DrumMachine dm;
            dm.prepare (fileRate);
            dm.setPattern (tc.pat);
            dm.setBpm (tc.bpm);
            dm.setVolumeDb (-6.0f);
            dm.setRunning (true);
            const int off = (int) (tc.offset * fileRate);
            for (int p0 = off; p0 < len; p0 += 256)
                dm.process (song.getWritePointer (0, p0), song.getWritePointer (1, p0), juce::jmin (256, len - p0));
            const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-tempo-" + juce::String ((int) tc.bpm) + ".wav");
            writeWav (wav, song, fileRate);
            juce::String error;
            auto t = PlayAlong::readFile (wav, sr, error);
            if (! args.contains ("--keep")) wav.deleteFile();
            if (t == nullptr) { check (false, "leitura"); continue; }
            const double beat = 60.0 / tc.bpm;
            double phaseErr = std::fmod (t->firstBeat - tc.offset, beat);
            if (phaseErr > beat * 0.5) phaseErr -= beat;
            if (phaseErr < -beat * 0.5) phaseErr += beat;
            // half-time e ambiguo de verdade (76 ou 152): aceita o dobro, que o botao x2/(1/2) corrige
            const bool exact = std::abs (t->bpm - tc.bpm) < 1.0;
            const bool octave = tc.pat == DrumMachine::Pattern::halfTime && std::abs (t->bpm - 2.0 * tc.bpm) < 2.0;
            check ((exact || octave) && std::abs (phaseErr) < 0.03,
                   juce::String (tc.bpm, 0) + " BPM " + DrumMachine::patternNames()[(int) tc.pat] + ": detectou " + juce::String (t->bpm, 1)
                   + " BPM" + (octave ? " (o dobro: ambiguo no half-time, botao 1/2 corrige)" : "") + ", batidas " + juce::String (juce::roundToInt (phaseErr * 1000.0)) + " ms fora");
        }
    }

    // ---------------- Abaixar a guitarra ----------------
    std::cout << "\n== Tocar junto: abaixar a guitarra (aberta nos lados) ==\n";
    {
        // centro: baixo 110 Hz e "voz" 440 Hz; guitarras: 330 Hz so na esquerda e 523 Hz so na direita
        const double fileRate = 44100.0;
        const int len = (int) (8.0 * fileRate);
        juce::AudioBuffer<float> song (2, len);
        const double tw = 2.0 * juce::MathConstants<double>::pi;
        for (int i = 0; i < len; ++i)
        {
            const double t = i / fileRate;
            const float centre = (float) (0.2 * std::sin (tw * 110.0 * t) + 0.15 * std::sin (tw * 440.0 * t));
            song.setSample (0, i, centre + (float) (0.15 * std::sin (tw * 330.0 * t)));
            song.setSample (1, i, centre + (float) (0.15 * std::sin (tw * 523.25 * t)));
        }
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-cut-test.wav");
        writeWav (wav, song, fileRate);
        juce::String error;
        auto t = PlayAlong::readFile (wav, sr, error);
        wav.deleteFile();
        auto measure = [&] (float cut, float& gtr, float& voice, float& bass)
        {
            PlayAlong pa;
            pa.prepare (sr);
            pa.setTrack (t);
            pa.setGuitarCut (cut);
            pa.setVolumeDb (0.0f);
            pa.setPlaying (true);
            juce::AudioBuffer<float> o (2, 5 * sec);
            o.clear();
            for (int p0 = 0; p0 < o.getNumSamples(); p0 += 128)
                pa.process (o.getWritePointer (0, p0), o.getWritePointer (1, p0), juce::jmin (128, o.getNumSamples() - p0));
            const float* l = o.getReadPointer (0, 2 * sec);
            gtr = gainToDb (toneLevel (l, 2 * sec, sr, 330.0));
            voice = gainToDb (toneLevel (l, 2 * sec, sr, 440.0));
            bass = gainToDb (toneLevel (l, 2 * sec, sr, 110.0));
        };
        if (t != nullptr)
        {
            float g0, v0, b0, g1, v1, b1;
            measure (0.0f, g0, v0, b0);
            measure (1.0f, g1, v1, b1);
            check (g0 - g1 > 15.0f && std::abs (v0 - v1) < 1.5f && std::abs (b0 - b1) < 1.0f,
                   "guitarra -" + juce::String (g0 - g1, 1) + " dB; voz " + juce::String (v1 - v0, 1) + " dB, baixo " + juce::String (b1 - b0, 1)
                   + " dB (centro intacto); estimativa = " + juce::String (juce::roundToInt (t->guitarShare * 100.0f)) + "% da mixagem");
        }
    }

    // ---------------- Presets antigos com o bloco Drive unico ----------------
    std::cout << "\n== Presets antigos: Drive (Overdrive/Distortion/Fuzz) -> blocos Overdrive e Distortion ==\n";
    {
        struct Old { int mode; bool on; };
        for (const auto o : { Old { 0, true }, Old { 1, true }, Old { 2, true }, Old { 0, false } })
        {
            GuitarProcessor proc;
            auto xml = proc.createStateXml();
            // como um preset da 0.4: drv_mode no lugar de drv_type, sem od_*, ordem sem "od"
            for (auto* id : { "od_on", "od_type", "od_drive", "od_tone", "od_level", "drv_type" })
                if (auto* el = xml->getChildByAttribute ("id", id)) xml->removeChildElement (el, true);
            auto setAttr = [&] (const juce::String& id, double v)
            {
                auto* el = xml->getChildByAttribute ("id", id);
                if (el == nullptr) { el = xml->createNewChildElement ("PARAM"); el->setAttribute ("id", id); }
                el->setAttribute ("value", v);
            };
            setAttr ("drv_mode", o.mode); setAttr ("drv_on", o.on ? 1 : 0);
            setAttr ("drv_gain", 2.0); setAttr ("drv_tone", 6.0); setAttr ("drv_level", 4.0);
            xml->setAttribute ("chainOrderList", "pit,cmp,wah,drv,amp,cab,eq,mod,dly,rev");
            proc.restoreStateXml (*xml);
            auto v = [&] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
            const auto order = proc.getOrder();
            const auto posOf = [&] (ModuleId m) { return (int) (std::find (order.begin(), order.end(), m) - order.begin()); };
            bool ok = posOf (ModuleId::od) == posOf (ModuleId::drive) - 1;
            juce::String what;
            if (o.mode == 0)
            {
                ok = ok && (v ("od_on") > 0.5f) == o.on && v ("drv_on") < 0.5f && (int) v ("od_type") == 0
                        && std::abs (v ("od_drive") - 2.0f) < 0.01f && std::abs (v ("od_tone") - 6.0f) < 0.01f && std::abs (v ("od_level") - 4.0f) < 0.01f;
                what = juce::String ("modo Overdrive") + (o.on ? "" : " (desligado)") + " -> Overdrive Mid-hump " + (v ("od_on") > 0.5f ? "ligado" : "desligado")
                       + ", drive " + juce::String (v ("od_drive"), 1) + ", tone " + juce::String (v ("od_tone"), 1) + ", level " + juce::String (v ("od_level"), 1);
            }
            else
            {
                const int want = o.mode == 2 ? 2 : 0;
                ok = ok && v ("drv_on") > 0.5f && v ("od_on") < 0.5f && (int) v ("drv_type") == want && std::abs (v ("drv_gain") - 2.0f) < 0.01f;
                what = juce::String (o.mode == 1 ? "modo Distortion" : "modo Fuzz") + " -> Distortion " + DriveModule::typeNames()[(int) v ("drv_type")];
            }
            check (ok, what + "; Overdrive entrou logo antes da Distortion na cadeia");
        }
    }

    // ---------------- Aviso de atualizacao ----------------
    std::cout << "\n== Aviso de atualizacao (comparacao de versoes) ==\n";
    {
        struct V { const char* a; const char* b; bool newer; };
        bool ok = true;
        juce::String detail;
        for (const auto v : { V { "v0.5.0", "0.4.0", true }, V { "0.4.0", "0.4.0", false }, V { "v0.4.1", "0.4.0", true },
                              V { "0.3.9", "0.4.0", false }, V { "v0.10.0", "0.9.0", true }, V { "1.0", "0.9.9", true },
                              V { "v0.4.0-beta", "0.4.0", false } })
        {
            const bool r = UpdateChecker::isNewer (v.a, v.b);
            ok = ok && r == v.newer;
            detail << v.a << (r ? " > " : " <= ") << v.b << "  ";
        }
        check (ok, detail.trim());
        check (UpdateChecker::currentVersion() == "0.16.3", "versao deste build: " + UpdateChecker::currentVersion()
                                                             + (UpdateChecker::isConfigured() ? ", repositorio " + UpdateChecker::repo() : ", repositorio ainda nao configurado"));
    }

    // ---------------- Ordem da lista de presets ----------------
    std::cout << "\n== Ordem da lista de presets ==\n";
    {
        using PS = PresetSorting;
        auto make = [] (const char* name, int channel, bool ampOn, const char* pickup, bool factory)
        {
            PS::Info i;
            i.file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (name) + ".bundfx");
            i.name = name; i.ampChannel = channel; i.ampOn = ampOn; i.pickup = Pickup::parse (pickup); i.factory = factory;
            return i;
        };
        // na ordem dos arquivos (por numero), como a lista chega
        const std::vector<PS::Info> list { make ("02 Zed", 13, true, "hb:bridge", true),      // Modern Hi-Gain
                                           make ("10 alpha", 0, true, "sc:neck", true),       // Clean
                                           make ("11 Bravo", 8, true, "p90:bridge", true),    // Plexi
                                           make ("12 Off", 1, false, "", true),
                                           make ("My tone", 1, true, "any:neck", false) };    // Crunch
        auto describe = [] (const std::vector<PS::Group>& groups)
        {
            juce::String s;
            for (const auto& g : groups)
            {
                if (g.heading.isNotEmpty()) s << "[" << g.heading << "] ";
                for (const auto& i : g.items) s << i.name << ", ";
            }
            return s.trimCharactersAtEnd (", ");
        };
        bool countsOk = true;
        for (const auto& [mode, label] : PS::modes())
        {
            size_t n = 0;
            for (const auto& g : PS::sort (list, mode, { "11 Bravo" })) n += g.items.size();
            countsOk = countsOk && n == list.size();
        }
        check (countsOk, "toda ordem mostra todos os presets, uma vez cada");
        check (PS::nameWithoutNumber ("24 EVH") == "EVH" && PS::nameWithoutNumber ("1984") == "1984"
                   && PS::nameWithoutNumber ("My tone") == "My tone",
               "nome sem o numero da frente: \"24 EVH\" -> \"" + PS::nameWithoutNumber ("24 EVH") + "\"");
        const auto byName = describe (PS::sort (list, PresetSort::name));
        check (byName == "10 alpha, 11 Bravo, My tone, 12 Off, 02 Zed", "por nome (sem o numero): " + byName);
        const auto byNumber = describe (PS::sort (list, PresetSort::number));
        check (byNumber == "02 Zed, 10 alpha, 11 Bravo, 12 Off, My tone", "por numero, como sempre: " + byNumber);
        const auto byRecent = describe (PS::sort (list, PresetSort::recent, { "My tone", "apagado", "02 Zed" }));
        check (byRecent == "[Recently used] My tone, 02 Zed, [Not used yet] 10 alpha, 11 Bravo, 12 Off",
               "usados por ultimo primeiro (nome que nao existe mais e ignorado): " + byRecent);
        const auto noRecent = describe (PS::sort (list, PresetSort::recent, {}));
        check (noRecent == byNumber, "sem nada usado ainda, a ordem e a por numero, sem titulo: " + noRecent);
        const auto byAmp = describe (PS::sort (list, PresetSort::amp));
        check (byAmp == "[Clean] 10 alpha, [Crunch] 11 Bravo, My tone, [High gain] 02 Zed, [Amp off] 12 Off",
               "por amp, nos grupos da lista de modelos: " + byAmp);
        const auto byPickup = describe (PS::sort (list, PresetSort::pickup));
        check (byPickup == "[Humbucker] 02 Zed, [Single coil] 10 alpha, [P90] 11 Bravo, [Single coil or humbucker] My tone, [No pickup set] 12 Off",
               "por captador: " + byPickup);
        const auto byMine = describe (PS::sort (list, PresetSort::mine));
        check (byMine == "[My presets] My tone, [Factory presets] 02 Zed, 10 alpha, 11 Bravo, 12 Off", "meus primeiro: " + byMine);
        check (PS::fromInt (99) == PresetSort::number && PS::fromInt (-1) == PresetSort::number && PS::fromInt (3) == PresetSort::amp,
               "ordem salva invalida volta para a por numero");

        // o que a ordem le de um arquivo de preset de verdade
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("BundFxSortTest.bundfx");
        tmp.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<TimbreState pickup=\"sc:neck;Tele\" factoryVersion=\"33\">"
                             "<PARAM id=\"amp_channel\" value=\"9.0\"/><PARAM id=\"amp_on\" value=\"0.0\"/></TimbreState>");
        const auto info = PS::read (tmp);
        tmp.deleteFile();
        check (info.factory && info.ampChannel == 9 && ! info.ampOn && info.pickup.type == Pickup::single && info.name == "BundFxSortTest",
               "le do arquivo: fabrica, canal " + juce::String (info.ampChannel) + ", amp " + (info.ampOn ? "ligado" : "desligado")
                   + ", captador " + info.pickup.describe());
    }

    // ---------------- Blocos duplicados ----------------
    std::cout << "\n== Delay 2, Mod 2 e EQ 2 ==\n";
    {
        const double rate = 48000.0;
        constexpr int bs = 256;
        auto setP = [] (GuitarProcessor& pr, const juce::String& id, float v) { auto* prm = pr.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
        auto dry = [&] (GuitarProcessor& pr)
        {
            for (auto* id : { "amp_on", "cab_on", "rev_on", "gate_on", "dly_on", "mod_on", "eq_on" }) setP (pr, id, 0);
            setP (pr, "out_level", 0);
        };
        // impulso: ecos do Delay 2 sozinho, e dos dois delays juntos
        auto echoes = [&] (bool both)
        {
            GuitarProcessor pr;
            dry (pr);
            setP (pr, "dly2_on", 1); setP (pr, "dly2_mode", 0); setP (pr, "dly2_time", 150); setP (pr, "dly2_feedback", 0); setP (pr, "dly2_mix", 50);
            if (both) { setP (pr, "dly_on", 1); setP (pr, "dly_mode", 0); setP (pr, "dly_time", 400); setP (pr, "dly_feedback", 0); setP (pr, "dly_mix", 50); }
            pr.prepareToPlay (rate, bs);
            juce::AudioBuffer<float> out (2, (int) (0.8 * rate)), io (2, bs);
            juce::MidiBuffer midi;
            for (int w = 0; w < (int) (1.5 * rate / bs); ++w) { io.clear(); pr.processBlock (io, midi); }   // o tempo do delay desliza ate o valor
            for (int pos = 0; pos < out.getNumSamples(); pos += bs)
            {
                io.clear();
                if (pos == 0) { io.setSample (0, 10, 0.5f); io.setSample (1, 10, 0.5f); }
                pr.processBlock (io, midi);
                for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, io, c, 0, juce::jmin (bs, out.getNumSamples() - pos));
            }
            std::vector<float> peaksMs;
            auto peakIn = [&] (double fromMs, double toMs)
            {
                int best = -1; float mag = 0.0f;
                for (int i = (int) (fromMs * rate / 1000.0); i < (int) (toMs * rate / 1000.0); ++i)
                    if (std::abs (out.getSample (0, i)) > mag) { mag = std::abs (out.getSample (0, i)); best = i; }
                return mag > 0.02f ? (float) ((best - 10) * 1000.0 / rate) : -1.0f;
            };
            return std::make_pair (peakIn (60, 300), peakIn (300, 700));
        };
        const auto one = echoes (false), two = echoes (true);
        check (std::abs (one.first - 150.0f) < 4.0f && one.second < 0.0f,
               "Delay 2 sozinho (150 ms): eco em " + juce::String (one.first, 1) + " ms, nenhum eco do Delay 1");
        check (std::abs (two.first - 150.0f) < 4.0f && std::abs (two.second - 400.0f) < 4.0f,
               "Delay + Delay 2 juntos: ecos em " + juce::String (two.first, 1) + " ms e " + juce::String (two.second, 1) + " ms");

        // EQ 2 e Mod 2 com seus proprios knobs (o EQ/Mod originais desligados)
        auto toneOut = [&] (std::function<void (GuitarProcessor&)> setup, double hz, std::vector<float>* env = nullptr)
        {
            GuitarProcessor pr;
            dry (pr);
            setup (pr);
            pr.prepareToPlay (rate, bs);
            juce::AudioBuffer<float> io (2, bs);
            juce::MidiBuffer midi;
            double phase = 0.0, sum = 0.0; int count = 0;
            for (int b = 0; b < (int) (2.0 * rate / bs); ++b)
            {
                for (int i = 0; i < bs; ++i)
                {
                    const float v = 0.1f * (float) std::sin (phase);
                    phase += 2.0 * juce::MathConstants<double>::pi * hz / rate;
                    io.setSample (0, i, v); io.setSample (1, i, v);
                }
                pr.processBlock (io, midi);
                if (b > (int) (0.5 * rate / bs))
                {
                    const float r = io.getRMSLevel (0, 0, bs);
                    sum += r; ++count;
                    if (env != nullptr) env->push_back (r);
                }
            }
            return gainToDb ((float) (sum / count));
        };
        const float flat = toneOut ([&] (GuitarProcessor&) {}, 100.0);
        const float boosted = toneOut ([&] (GuitarProcessor& pr) { setP (pr, "eq2_on", 1); setP (pr, "eq2_low", 9); }, 100.0);
        const float boosted1 = toneOut ([&] (GuitarProcessor& pr) { setP (pr, "eq_on", 1); setP (pr, "eq_low", 9); }, 100.0);
        check (boosted - flat > 3.0f && std::abs (boosted - boosted1) < 0.2f,
               "EQ 2: Low +9 sobe 100 Hz em " + juce::String (boosted - flat, 1) + " dB, igual ao EQ 1 (" + juce::String (boosted1 - flat, 1)
               + " dB; a banda e uma prateleira centrada em 100 Hz)");
        std::vector<float> env;
        toneOut ([&] (GuitarProcessor& pr) { setP (pr, "mod2_on", 1); setP (pr, "mod2_mode", 2); setP (pr, "mod2_rate", 4); setP (pr, "mod2_depth", 10); }, 440.0, &env);
        const auto mm = std::minmax_element (env.begin(), env.end());
        const float swing = gainToDb (*mm.second / juce::jmax (1.0e-6f, *mm.first));
        check (swing > 6.0f, "Mod 2 em Tremolo (4 Hz, depth 10): o volume oscila " + juce::String (swing, 1) + " dB");

        // ordem salva por uma versao antiga (sem os blocos novos): eles entram nos lugares padrao
        const auto order = GuitarProcessor::orderFromString ("pit,cmp,wah,od,drv,amp,cab,eq,mod,dly,rev");
        const auto txt = GuitarProcessor::orderToString (order);
        check (txt == "pit,cmp,wah,spc,od,drv,eq2,amp,cab,match,eq,mod,mod2,dly,dly2,rev",
               "Ordem de um preset antigo completada: " + txt);
    }

    // ---------------- Cenas ----------------
    std::cout << "\n== Cenas ==\n";
    {
        auto setP = [] (GuitarProcessor& pr, const juce::String& id, float v) { auto* prm = pr.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
        auto getP = [] (GuitarProcessor& pr, const juce::String& id) { return pr.apvts.getRawParameterValue (id)->load(); };
        GuitarProcessor pr;
        setP (pr, "amp_gain", 3.0f); setP (pr, "dly_on", 0); setP (pr, "in_gain", 2.0f);
        const bool startsEmpty = pr.getCurrentScene() == 0 && ! pr.isSceneUsed (1);
        pr.selectScene (1);
        const bool copied = std::abs (getP (pr, "amp_gain") - 3.0f) < 0.01f;
        setP (pr, "amp_gain", 8.0f); setP (pr, "dly_on", 1); setP (pr, "in_gain", 5.0f);
        pr.setSceneName (1, "Solo");
        pr.selectScene (0);
        const bool back = std::abs (getP (pr, "amp_gain") - 3.0f) < 0.01f && getP (pr, "dly_on") < 0.5f;
        const bool inputKept = std::abs (getP (pr, "in_gain") - 5.0f) < 0.01f;
        pr.selectScene (1);
        const bool again = std::abs (getP (pr, "amp_gain") - 8.0f) < 0.01f && getP (pr, "dly_on") > 0.5f;
        check (startsEmpty && copied && back && again && inputKept,
               "Cena nova nasce como copia; cada cena guarda seus knobs e blocos (Amp gain 3 / 8, Delay off / on); ganho de entrada fica fora das cenas");

        // salvar e abrir: as cenas vao no preset; o preset abre na cena 1
        auto xml = pr.createStateXml();
        GuitarProcessor other;
        other.restoreStateXml (*xml);
        const bool restored = other.getCurrentScene() == 1 && std::abs (getP (other, "amp_gain") - 8.0f) < 0.01f && other.getSceneName (1) == "Solo";
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-scenes-test.bundfx");
        xml->writeTo (file);
        PresetManager pm (other);
        pm.load (file);
        const bool opensOnScene1 = other.getCurrentScene() == 0 && std::abs (getP (other, "amp_gain") - 3.0f) < 0.01f;
        other.selectScene (1);
        const bool solo = std::abs (getP (other, "amp_gain") - 8.0f) < 0.01f;
        file.deleteFile();
        check (restored && opensOnScene1 && solo, "Cenas salvas no preset (nomes incluidos); ao abrir, o preset comeca na cena 1");
        {
            // compartilhar: exporta com o IR dentro, importa num "PC" sem o IR, importa de novo, IR some
            const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-share-test");
            tmp.deleteRecursively();
            tmp.createDirectory();
            juce::AudioBuffer<float> impulse (1, 2048);
            impulse.clear();
            for (int i = 0; i < 2048; ++i) impulse.setSample (0, i, std::exp (-i / 200.0f) * (i % 7 == 0 ? 0.5f : -0.2f));
            const auto ir = tmp.getChildFile ("zz share test IR.wav");
            writeWav (ir, impulse, 48000.0);

            GuitarProcessor src;
            src.setCabUserIr (ir);
            setP (src, "amp_gain", 7.25f);
            const auto presetFile = tmp.getChildFile ("zz share test.bundfx");
            src.createStateXml()->writeTo (presetFile);
            const auto pack = tmp.getChildFile ("friend.bundfxpack");
            const auto ex = pm.exportPack ({ presetFile }, pack);
            ir.deleteFile();   // quem recebe nao tem o IR

            const auto first = pm.importFiles ({ pack });
            const auto imported = PresetManager::getFolder().getChildFile ("zz share test.bundfx");
            pm.load (imported);
            const juce::File localIr (other.getCabUserIrPath());
            const bool arrived = ex.ok && ex.presets == 1 && ex.files == 1 && first.imported.size() == 1 && first.files == 1
                                 && localIr.existsAsFile() && localIr.isAChildOf (GuitarProcessor::getIrFolder())
                                 && std::abs (getP (other, "amp_gain") - 7.25f) < 0.01f && pm.missingResources().isEmpty();
            const auto again = pm.importFiles ({ pack });
            const bool noDuplicates = again.imported.isEmpty() && again.unchanged.size() == 1 && again.files == 0;

            localIr.deleteFile();
            pm.load (imported);
            const bool warns = pm.missingResources().size() == 1 && pm.missingResources()[0].contains ("zz share test IR.wav");

            // zip com caminho malicioso: o arquivo so pode cair na pasta de IRs
            juce::ZipFile::Builder evil;
            auto xml = src.createStateXml();
            xml->setAttribute ("cabIrPath", "pack:../../../zz evil.wav");
            const auto text = xml->toString();
            evil.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()), true), 9,
                           "Presets/zz share test.bundfx", juce::Time::getCurrentTime());
            evil.addEntry (new juce::MemoryInputStream (juce::MemoryBlock ("RIFF", 4), true), 9, "../../../zz evil.wav", juce::Time::getCurrentTime());
            const auto evilPack = tmp.getChildFile ("evil.zip");
            { juce::FileOutputStream out (evilPack); evil.writeToStream (out, nullptr); }
            const auto ev = pm.importFiles ({ evilPack });
            const auto evilIr = GuitarProcessor::getIrFolder().getChildFile ("Imported").getChildFile ("zz evil.wav");
            const bool contained = ! GuitarProcessor::getAppFolder().getParentDirectory().getChildFile ("zz evil.wav").exists()
                                   && ev.imported.size() == 1 && ev.imported[0] == "zz share test (2)";

            // setlist no pacote: vai junto, e a musica segue o preset que entrou com outro nome
            juce::XmlElement show ("SETLIST");
            show.setAttribute ("name", "zz share show");
            show.createNewChildElement ("SONG")->setAttribute ("preset", "zz share test");
            show.createNewChildElement ("SONG")->setAttribute ("preset", "01 Crystal Clean");
            const auto showFile = tmp.getChildFile ("zz share show.setlist");
            show.writeTo (showFile);
            src.setCabUserIr ({});
            setP (src, "amp_gain", 2.5f);   // preset diferente com o mesmo nome -> "zz share test (3)"
            src.createStateXml()->writeTo (presetFile);
            const auto showPack = tmp.getChildFile ("show.bundfxpack");
            const auto exShow = pm.exportPack ({ presetFile, PresetManager::getFolder().getChildFile ("01 Crystal Clean.bundfx") }, showPack, { showFile });
            const auto imShow = pm.importFiles ({ showPack });
            auto importedShow = juce::XmlDocument::parse (PresetManager::getSetlistFolder().getChildFile ("zz share show.setlist"));
            juce::StringArray songs;
            if (importedShow != nullptr)
                for (auto* s : importedShow->getChildWithTagNameIterator ("SONG")) songs.add (s->getStringAttribute ("preset"));
            const auto showAgain = pm.importFiles ({ showPack });
            const bool setlistOk = exShow.ok && exShow.setlists == 1 && exShow.presets == 2 && imShow.setlists.size() == 1
                                   && songs.joinIntoString ("|") == "zz share test (3)|01 Crystal Clean"
                                   && showAgain.setlists.isEmpty() && showAgain.setlistsUnchanged.size() == 1;
            for (const auto& f : PresetManager::getSetlistFolder().findChildFiles (juce::File::findFiles, false, "zz share show*")) f.deleteFile();

            for (const auto& f : PresetManager::getFolder().findChildFiles (juce::File::findFiles, false, "zz share test*")) f.deleteFile();
            for (const auto& f : GuitarProcessor::getIrFolder().getChildFile ("Imported").findChildFiles (juce::File::findFiles, false, "zz *")) f.deleteFile();
            evilIr.deleteFile();
            tmp.deleteRecursively();
            check (arrived && noDuplicates && warns && contained,
                   "Compartilhar: pacote leva o IR; importar copia para IRs\\Imported; reimportar nao duplica; IR faltando e avisado; zip nao escreve fora da pasta");
            check (setlistOk, "Compartilhar setlist: vai no pacote com os presets; musica segue o preset renomeado (\"zz share test (3)\"); reimportar nao duplica");
        }
        const auto badIds = pm.unknownFactoryParamIds();
        check (badIds.isEmpty(), "Presets de fabrica so usam parametros que existem (e captadores validos)" + (badIds.isEmpty() ? juce::String() : ": " + badIds.joinIntoString (", ")));
        {
            // captador recomendado: texto, descricao, preset x cena, e vai junto no estado
            const bool texts = Pickup::parse ("HB:Bridge").toString() == "hb:bridge"
                            && Pickup::parse ("sc:neck+middle").describe() == "neck + middle single coils (position 4)"
                            && Pickup::parse ("hb:neck;tone rolled back").describe() == "neck humbucker, tone rolled back"
                            && Pickup::parse ("any:bridge").describe() == "bridge pickup (single coil or humbucker)"
                            && ! Pickup::parse ("xx:neck").isSet() && ! Pickup::parse ("hb:").isSet() && ! Pickup::parse ({}).isSet();
            GuitarProcessor a;
            a.setPresetPickup ("hb:bridge");
            a.setScenePickup (1, "hb:neck");            // cena 2 nasce como copia, com o braco
            const bool scenes = a.isSceneUsed (1) && a.getPickup() == "hb:bridge";
            a.selectScene (1);
            const bool inSolo = a.getPickup() == "hb:neck";
            a.selectScene (0);
            auto xml = a.createStateXml();
            GuitarProcessor b;
            b.restoreStateXml (*xml);
            const bool kept = b.getPresetPickup() == "hb:bridge" && b.getScenePickup (1) == "hb:neck"
                           && xml->getStringAttribute ("pickup") == "hb:bridge";
            b.setScenePickup (1, {});
            b.selectScene (1);
            const bool cleared = b.getPickup() == "hb:bridge";
            b.setPresetPickup ("nonsense");
            const bool removed = b.getPresetPickup().isEmpty() && b.getPickup().isEmpty();
            check (texts && scenes && inSolo && kept && cleared && removed,
                   "Captador recomendado: texto e descricao; um por cena (solo no braco); vai no arquivo do preset; limpar volta ao do preset");

            {
                // palco: bloco usado = ligado agora ou em alguma cena
                GuitarProcessor u;
                auto setOn = [&u] (ModuleId m, bool on) { u.apvts.getParameter (bypassParamId (m))->setValueNotifyingHost (on ? 1.0f : 0.0f); };
                setOn (ModuleId::delay2, false);
                setOn (ModuleId::eq2, false);
                u.selectScene (1);                 // cena 2: copia, com o Delay 2 ligado
                setOn (ModuleId::delay2, true);
                u.selectScene (0);                 // volta: Delay 2 desligado aqui
                const bool used = ! (u.apvts.getRawParameterValue (bypassParamId (ModuleId::delay2))->load() > 0.5f)
                               && u.isModuleUsed (ModuleId::delay2) && ! u.isModuleUsed (ModuleId::eq2);
                check (used, "Palco: o Delay 2 ligado so na cena 2 conta como usado (aparece como pedal); EQ 2 desligado em todas nao");
            }

            // minha guitarra: a posicao equivalente na chave
            struct G { const char* guitar; const char* want; const char* slot; bool same; };
            bool all = true;
            juce::String detail;
            for (const auto g : { G { "sss", "hb:bridge", "position 1", false }, G { "hss", "hb:bridge", "position 1", true },
                                  G { "sss", "sc:middle+bridge", "position 2", true }, G { "hh", "hb:neck", "neck", true },
                                  G { "ss", "sc:neck+middle", "middle (both)", true }, G { "p90", "hb:bridge", "bridge", false },
                                  G { "sss", "any:bridge", "position 1", true }, G { "hh", "sc:neck", "neck", false },
                                  G { "hsh", "hb:neck+bridge", "position 2", true } })
            {
                const auto* layout = GuitarLayout::find (g.guitar);
                const auto sug = layout != nullptr ? layout->suggest (Pickup::parse (g.want)) : GuitarLayout::Suggestion {};
                const bool ok = sug.slot != nullptr && juce::String (sug.slot->label) == g.slot && sug.sameType == g.same
                             && (sug.sameType == sug.hint.isEmpty());
                all = all && ok;
                if (! ok) detail << g.guitar << " " << g.want << " -> " << (sug.slot != nullptr ? sug.slot->label : "?") << "; ";
            }
            const auto strat = GuitarLayout::find ("sss")->suggest (Pickup::parse ("hb:bridge"));
            check (all, "Minha guitarra: posicao equivalente (Strat + preset de humbucker na ponte -> \"" + strat.text + "\", " + strat.hint + ") " + detail);
        }
        {
            // ordem escrita com blocos de menos (como um preset de fabrica antigo): vira uma ordem completa
            GuitarProcessor tmp;
            ChainOrder shortOrder {};
            const ModuleId fourteen[] = { ModuleId::pitch, ModuleId::comp, ModuleId::wah, ModuleId::drive, ModuleId::od, ModuleId::eq2, ModuleId::amp,
                                          ModuleId::cab, ModuleId::eq, ModuleId::mod, ModuleId::mod2, ModuleId::delay, ModuleId::delay2, ModuleId::reverb };
            for (size_t i = 0; i < shortOrder.size(); ++i) shortOrder[i] = i < 14 ? fourteen[i] : ModuleId::drive;
            tmp.setOrder (shortOrder);
            const auto txt = GuitarProcessor::orderToString (tmp.getOrder());
            check (txt == "pit,cmp,wah,spc,drv,od,eq2,amp,cab,match,eq,mod,mod2,dly,dly2,rev", "Ordem com um bloco a menos e repetido vira completa: " + txt);
        }

        // troca sem corte: nota continua soando durante a troca de cena (troca de preset abaixa o volume por alguns ms)
        const double rate = 48000.0;
        constexpr int bs = 64;
        auto gapDb = [&] (bool usePresetSwitch)
        {
            GuitarProcessor g;
            for (auto* id : { "rev_on", "gate_on", "dly_on" }) setP (g, id, 0);
            setP (g, "amp_channel", 0); setP (g, "amp_gain", 4.0f); setP (g, "od_on", 0);
            g.selectScene (1);
            setP (g, "od_on", 1); setP (g, "od_type", 3); setP (g, "od_drive", 0.0f);   // solo: clean boost (mesmo volume)
            g.selectScene (0);
            auto state = g.createStateXml();
            g.prepareToPlay (rate, bs);
            g.updateCabImpulseNow();
            juce::AudioBuffer<float> io (2, bs);
            juce::MidiBuffer midi;
            double phase = 0.0;
            float before = 0.0f, minWin = 1.0e9f;
            int nb = 0;
            for (int b = 0; b < (int) (1.5 * rate / bs); ++b)
            {
                if (b == (int) (1.0 * rate / bs))
                {
                    if (usePresetSwitch) g.restoreStateXml (*state);
                    else g.selectScene (1);
                }
                for (int i = 0; i < bs; ++i)
                {
                    const float v = 0.08f * (float) std::sin (phase);
                    phase += 2.0 * juce::MathConstants<double>::pi * 220.0 / rate;
                    io.setSample (0, i, v); io.setSample (1, i, v);
                }
                g.processBlock (io, midi);
                const float r = io.getRMSLevel (0, 0, bs);
                if (b > (int) (0.6 * rate / bs) && b < (int) (1.0 * rate / bs)) { before += r; ++nb; }
                if (b >= (int) (1.0 * rate / bs) && b < (int) (1.1 * rate / bs)) minWin = std::min (minWin, r);
            }
            return gainToDb (minWin / (before / (float) nb));
        };
        const float sceneDip = gapDb (false), presetDip = gapDb (true);
        check (sceneDip > -6.0f && presetDip < sceneDip - 10.0f, "Troca de cena sem corte: menor volume na troca " + juce::String (sceneDip, 1)
                                 + " dB (troca de preset: " + juce::String (presetDip, 1) + " dB)");

        // cauda: o delay da cena de solo continua soando quando volta para a cena sem delay
        {
            GuitarProcessor g;
            for (auto* id : { "rev_on", "gate_on", "amp_on", "cab_on" }) setP (g, id, 0);
            setP (g, "dly_on", 0);   // cena 1: delay desligado, ajustes padrao (380 ms)
            g.selectScene (1);
            setP (g, "dly_on", 1); setP (g, "dly_mode", 0); setP (g, "dly_time", 300); setP (g, "dly_feedback", 60); setP (g, "dly_mix", 50);
            g.prepareToPlay (rate, bs);
            juce::AudioBuffer<float> io (2, bs);
            juce::MidiBuffer midi;
            for (int w = 0; w < (int) (1.5 * rate / bs); ++w) { io.clear(); g.processBlock (io, midi); }
            float tail = 0.0f;
            for (int b = 0; b < (int) (1.5 * rate / bs); ++b)
            {
                io.clear();
                if (b == 0) { io.setSample (0, 5, 0.5f); io.setSample (1, 5, 0.5f); }
                if (b == (int) (0.2 * rate / bs)) g.selectScene (0);   // antes do 1o eco (300 ms)
                g.processBlock (io, midi);
                if (b > (int) (0.5 * rate / bs)) tail = std::max (tail, io.getMagnitude (0, 0, bs));
            }
            const bool keptDuringTail = std::abs (getP (g, "dly_time") - 300.0f) < 0.5f;
            for (int b = 0; b < (int) (20.0 * rate / bs); ++b) { io.clear(); g.processBlock (io, midi); }
            g.updateSceneSpillover();
            const bool appliedAfter = std::abs (getP (g, "dly_time") - 380.0f) < 0.5f;
            g.selectScene (1);
            const bool soloIntact = std::abs (getP (g, "dly_time") - 300.0f) < 0.5f && getP (g, "dly_on") > 0.5f;
            check (tail > 0.02f && keptDuringTail && appliedAfter && soloIntact,
                   "Cauda do delay continua ao voltar para a cena sem delay (ecos ate " + juce::String (gainToDb (tail), 1)
                   + " dBFS, com os ajustes da cena de solo); quando a cauda acaba, entram os da cena 1; a cena de solo fica intacta");
        }
    }

    // ---------------- Reamp ----------------
    std::cout << "\n== Reamp (DI em loop no lugar da entrada) ==\n";
    {
        // DI de 1,5 s a 44,1 kHz: nota de 196 Hz com ataque; o app roda a 48 kHz
        const double fileRate = 44100.0;
        const int len = (int) (1.5 * fileRate);
        juce::AudioBuffer<float> di (1, len);
        for (int i = 0; i < len; ++i)
        {
            const double t = i / fileRate;
            di.setSample (0, i, (float) (0.05 * std::sin (2.0 * juce::MathConstants<double>::pi * 196.0 * t) * std::exp (-t * 1.5)));
        }
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-reamp-test.wav");
        writeWav (wav, di, fileRate);

        GuitarProcessor proc;
        const double rate = 48000.0;
        proc.prepareToPlay (rate, 256);
        proc.startReamp (wav);
        for (int w = 0; w < 200 && (proc.getReampStatus().loading || ! proc.isReamping()); ++w) juce::Thread::sleep (10);
        const auto st = proc.getReampStatus();
        juce::AudioBuffer<float> io (2, 256);
        juce::MidiBuffer midi;
        float inPeak = 0.0f, outRms = 0.0f;
        int blocks = 0;
        for (int b = 0; b < (int) (3.0 * rate / 256); ++b)
        {
            io.clear();   // a interface manda silencio
            proc.processBlock (io, midi);
            inPeak = std::max (inPeak, proc.takeInputPeak());
            if (b > (int) (0.2 * rate / 256)) { outRms += io.getRMSLevel (0, 0, 256); ++blocks; }
        }
        outRms /= (float) juce::jmax (1, blocks);
        check (st.active && std::abs (st.seconds - 1.5) < 0.01 && gainToDb (inPeak) > -8.5f && gainToDb (inPeak) < -7.5f && outRms > 1e-3f,
               "DI de 1,5 s a 44,1 kHz tocando num app a 48 kHz: duracao " + juce::String (st.seconds, 3) + " s, entrada no pico "
               + juce::String (gainToDb (inPeak), 1) + " dBFS (normalizado para -8), saida " + juce::String (gainToDb (outRms), 1) + " dB RMS");
        proc.stopReamp();
        float after = 0.0f;
        for (int b = 0; b < (int) (8.0 * rate / 256); ++b)
        {
            io.clear();
            proc.processBlock (io, midi);
            if (b > (int) (7.5 * rate / 256)) after = std::max (after, io.getMagnitude (0, 0, 256));
        }
        check (! proc.isReamping() && after < 1e-4f, "Stop reamp: volta para a entrada da interface (depois da cauda do reverb/delay: pico "
                                                        + juce::String (gainToDb (after + 1e-9f), 0) + " dBFS)");
        proc.startReamp (wav.getSiblingFile ("nao-existe.wav"));
        for (int w = 0; w < 100 && proc.getReampStatus().loading; ++w) juce::Thread::sleep (10);
        check (! proc.isReamping() && proc.getReampStatus().error.isNotEmpty(), "arquivo inexistente: \"" + proc.getReampStatus().error + "\"");
        wav.deleteFile();
    }

    // ---------------- Bateria seguindo a musica ----------------
    std::cout << "\n== Bateria seguindo a musica ==\n";
    {
        const double fileRate = 44100.0;
        const int len = (int) (16.0 * fileRate);
        juce::AudioBuffer<float> song (2, len);
        song.clear();
        DrumMachine dm;
        dm.prepare (fileRate);
        dm.setPattern (DrumMachine::Pattern::click);
        dm.setBpm (110.0);
        dm.setVolumeDb (-6.0f);
        dm.setRunning (true);
        const int off = (int) (0.3 * fileRate);
        for (int p0 = off; p0 < len; p0 += 256)
            dm.process (song.getWritePointer (0, p0), song.getWritePointer (1, p0), juce::jmin (256, len - p0));
        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-sync-test.wav");
        writeWav (wav, song, fileRate);
        juce::String error;
        auto t = PlayAlong::readFile (wav, sr, error);
        wav.deleteFile();

        GuitarProcessor proc;
        proc.prepareToPlay (sr, 128);
        proc.playAlong.setTrack (t);
        proc.playAlong.setSpeed (0.8f);
        proc.playAlongInRecording = false;
        proc.drumsInRecording = false;
        proc.playAlong.setVolumeDb (-60.0f);   // ouve so a bateria do app
        proc.drums.setPattern (DrumMachine::Pattern::click);
        proc.drums.setVolumeDb (0.0f);
        proc.drumSync = true;
        proc.playAlong.setPlaying (true);
        juce::AudioBuffer<float> io (2, 128);
        juce::MidiBuffer midi;
        std::vector<double> clicks;
        float prevEnv = 0.0f;
        for (int b = 0; b < (int) (8.0 * sr / 128); ++b)
        {
            io.clear();
            proc.processBlock (io, midi);
            const float m = io.getMagnitude (0, 0, 128);
            if (m > 0.05f && prevEnv < 0.01f) clicks.push_back (proc.playAlong.getPrecisePositionSeconds());
            prevEnv = m;
        }
        const bool running = proc.drums.isRunning();
        // cada clique da bateria do app deve cair numa batida da musica (110 BPM a partir de 0,3 s)
        double worst = 0.0;
        int counted = 0;
        for (size_t i = 2; i < clicks.size(); ++i)
        {
            const double beatLen = 60.0 / 110.0;
            double e = std::fmod (clicks[i] - 0.3, beatLen);
            if (e > beatLen * 0.5) e -= beatLen;
            worst = juce::jmax (worst, std::abs (e));
            ++counted;
        }
        proc.playAlong.setPlaying (false);
        for (int b = 0; b < 40; ++b) { io.clear(); proc.processBlock (io, midi); }
        check (running && std::abs (proc.drums.getBpm() - 110.0 * 0.8) < 1.0 && counted >= 6 && worst < 0.03 && ! proc.drums.isRunning(),
               "musica a 80%: bateria a " + juce::String (proc.drums.getBpm(), 1) + " BPM (88 esperado), " + juce::String (counted) + " cliques, o pior "
               + juce::String (juce::roundToInt (worst * 1000.0)) + " ms fora da batida da musica; parou junto com a musica");
    }

    // ---------------- Bateria ----------------
    std::cout << "\n== Bateria e metronomo ==\n";
    {
        DrumMachine dm;
        dm.prepare (sr);
        dm.setPattern (DrumMachine::Pattern::click);
        dm.setBpm (120.0);
        dm.setBeatsPerBar (4);
        dm.setVolumeDb (0.0f);
        dm.setRunning (true);
        juce::AudioBuffer<float> out (2, 4 * sec);
        out.clear();
        for (int p0 = 0; p0 < out.getNumSamples(); p0 += 128)
            dm.process (out.getWritePointer (0, p0), out.getWritePointer (1, p0), juce::jmin (128, out.getNumSamples() - p0));
        std::vector<int> onsets;
        bool above = false;
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            const float a = std::abs (out.getSample (0, i));
            if (! above && a > 0.1f) { onsets.push_back (i); above = true; }
            if (above && i - onsets.back() > 2000) above = false;
        }
        double maxErrMs = 0;
        for (size_t k = 0; k < onsets.size(); ++k) maxErrMs = std::max (maxErrMs, std::abs ((onsets[k] - onsets[0]) / sr - 0.5 * (double) k) * 1000.0);
        check (onsets.size() == 8 && maxErrMs < 1.0, "clique a 120 BPM: " + juce::String ((int) onsets.size()) + " batidas em 4 s, erro maximo " + juce::String (maxErrMs, 2) + " ms");

        for (int pat = 1; pat < (int) DrumMachine::Pattern::count; ++pat)
        {
            DrumMachine d2;
            d2.prepare (sr);
            d2.setPattern ((DrumMachine::Pattern) pat);
            d2.setBpm (100.0);
            d2.setVolumeDb (-8.0f);
            d2.setRunning (true);
            juce::AudioBuffer<float> o (2, 4 * sec);
            o.clear();
            for (int p0 = 0; p0 < o.getNumSamples(); p0 += 128)
                d2.process (o.getWritePointer (0, p0), o.getWritePointer (1, p0), juce::jmin (128, o.getNumSamples() - p0));
            const float peak = o.getMagnitude (0, 0, o.getNumSamples());
            const float rms = rmsOf (o, 0, o.getNumSamples());
            check (peak < 0.9f && rms > 0.01f, DrumMachine::patternNames()[pat] + " (volume -8 dB): pico " + juce::String (gainToDb (peak), 1) + " dBFS, RMS " + juce::String (gainToDb (rms), 1) + " dBFS");
        }
    }

    // ---------------- Plugin VST3 num host ----------------
    std::cout << "\n== Plugin VST3 (carregado como uma DAW carregaria) ==\n";
    {
        juce::File vst3;
        const int a = args.indexOf ("--vst3");
        if (a >= 0 && a + 1 < args.size()) vst3 = juce::File (args[a + 1]);
        else vst3 = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getParentDirectory().getParentDirectory()
                        .getChildFile ("BundFxPlugin_artefacts/Release/VST3/BundFx.vst3");
        if (! vst3.exists())
        {
            check (false, "plugin nao encontrado: " + vst3.getFullPathName());
        }
        else
        {
            juce::VST3PluginFormat format;
            juce::OwnedArray<juce::PluginDescription> found;
            format.findAllTypesForFile (found, vst3.getFullPathName());
            check (found.size() == 1, "o host encontrou " + juce::String (found.size()) + " plugin em " + vst3.getFileName()
                                          + (found.isEmpty() ? juce::String() : " (" + found[0]->name + ", " + found[0]->manufacturerName + ", " + found[0]->category + ")"));
            if (! found.isEmpty())
            {
                juce::String err;
                auto plugin = format.createInstanceFromDescription (*found[0], sr, 128, err);
                check (plugin != nullptr, "instancia criada" + (err.isNotEmpty() ? ": " + err : juce::String()));
                if (plugin != nullptr)
                {
                    GuitarProcessor direct;
                    // o VST3 acrescenta parametros internos que levam os CCs de MIDI ao plugin (16 canais x 130)
                    // e um Bypass; os do BundFx tem os mesmos nomes do motor
                    std::map<juce::String, juce::AudioProcessorParameter*> byName;
                    for (auto* prm : plugin->getParameters()) byName[prm->getName (128)] = prm;
                    int matched = 0;
                    for (auto* prm : direct.getParameters()) if (byName.count (prm->getName (128)) > 0) ++matched;
                    check (matched == direct.getParameters().size() && plugin->acceptsMidi(),
                           juce::String (matched) + " de " + juce::String (direct.getParameters().size()) + " parametros do BundFx visiveis para a DAW (+"
                               + juce::String (plugin->getParameters().size() - matched) + " internos do VST3 para MIDI CC/bypass), entrada MIDI: " + (plugin->acceptsMidi() ? "sim" : "nao"));

                    // mesmo ajuste nos dois (sem o gabinete, que carrega o IR por mensagem assincrona)
                    auto set = [&] (const juce::String& id, float v) { auto* prm = direct.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
                    set (ids::drvOn, 1); set (ids::drvGain, 6); set (ids::ampOn, 1); set (ids::ampChannel, 1); set (ids::cabOn, 0);
                    set (ids::dlyOn, 1); set (ids::dlyTime, 250); set (ids::revOn, 1); set (ids::gateOn, 0);
                    // a DAW automatiza pelos parametros: copia todos para o plugin pelo nome
                    for (auto* prm : direct.getParameters())
                        if (auto it = byName.find (prm->getName (128)); it != byName.end()) it->second->setValueNotifyingHost (prm->getValue());

                    GuitarSynth synth (sr);
                    auto di = synth.render (demoSong(), 4.0);
                    plugin->setPlayConfigDetails (2, 2, sr, 128);
                    plugin->prepareToPlay (sr, 128);
                    direct.prepareToPlay (sr, 128);
                    juce::AudioBuffer<float> io1 (2, 128), io2 (2, 128);
                    juce::MidiBuffer midi;
                    // 1 s de silencio: a DAW entrega os parametros no primeiro bloco e eles deslizam por alguns ms
                    for (int k = 0; k < (int) (sr / 128); ++k) { io1.clear(); io2.clear(); direct.processBlock (io1, midi); plugin->processBlock (io2, midi); }
                    float maxDiff = 0, peak = 0;
                    for (int p0 = 0; p0 + 128 <= di.getNumSamples(); p0 += 128)
                    {
                        for (int c = 0; c < 2; ++c) { io1.copyFrom (c, 0, di, 0, p0, 128); io2.copyFrom (c, 0, di, 0, p0, 128); }
                        direct.processBlock (io1, midi);
                        plugin->processBlock (io2, midi);
                        for (int i = 0; i < 128; ++i) { maxDiff = std::max (maxDiff, std::abs (io1.getSample (0, i) - io2.getSample (0, i))); peak = std::max (peak, std::abs (io2.getSample (0, i))); }
                    }
                    if (maxDiff >= 1e-4f)
                        for (auto* prm : direct.getParameters())
                            if (auto it = byName.find (prm->getName (128)); it != byName.end() && std::abs (it->second->getValue() - prm->getValue()) > 1e-5f)
                                std::cout << "        diferente: " << prm->getName (128) << "  app " << prm->getValue() << "  plugin " << it->second->getValue() << "\n";
                    check (peak > 0.01f && maxDiff < 1e-4f, "o plugin soa igual ao app: pico " + juce::String (gainToDb (peak), 1) + " dBFS, maior diferenca " + juce::String (gainToDb (maxDiff + 1e-12f), 0) + " dB");

                    // projeto salvo e reaberto: guarda o estado, muda o delay, restaura
                    auto* dlyTime = byName[direct.apvts.getParameter (ids::dlyTime)->getName (128)];
                    const float savedValue = dlyTime->getValue();
                    juce::MemoryBlock back;
                    plugin->getStateInformation (back);
                    dlyTime->setValueNotifyingHost (0.9f);
                    plugin->setStateInformation (back.getData(), (int) back.getSize());
                    check (std::abs (dlyTime->getValue() - savedValue) < 1e-4f, "projeto salvo e reaberto volta igual (Delay " + dlyTime->getCurrentValueAsText() + ")");

                    std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorIfNeeded());
                    check (editor != nullptr && editor->getWidth() > 1000, "tela do plugin criada (" + juce::String (editor != nullptr ? editor->getWidth() : 0) + " x " + juce::String (editor != nullptr ? editor->getHeight() : 0) + ")");
                    if (editor != nullptr) plugin->editorBeingDeleted (editor.get());
                    editor.reset();
                    plugin->releaseResources();
                }
            }
        }
    }

    // ---------------- Telas novas: monta e desenha fora da tela (pega falhas sem precisar clicar) ----------------
    std::cout << "\n== Telas (montadas e desenhadas fora da tela) ==\n";
    {
        GuitarProcessor proc;
        proc.prepareToPlay (sr, 128);
        juce::PropertiesFile::Options o;
        o.applicationName = "BundFxTest"; o.filenameSuffix = ".settings";
        o.folderName = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("BundFxTest").getFullPathName();
        juce::PropertiesFile props (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bundfx-ui-test.settings"), o);
        auto draws = [] (juce::Component& c, int w, int h)
        {
            c.setSize (w, h);
            auto img = c.createComponentSnapshot (c.getLocalBounds());
            return img.isValid() && img.getWidth() == w;
        };
        { MidiPanel m (proc, nullptr, props, {}); check (draws (m, 640, 640), "janela de MIDI"); }
        {
            juce::StringArray names;
            for (const auto& f : PresetManager (proc).getPresetFiles()) names.add (f.getFileNameWithoutExtension());
            SetlistEditor e (names, {}, {});
            check (draws (e, 780, 540), "editor de setlists (" + juce::String (names.size()) + " presets na lista)");
        }
        {
            StageView st (proc);
            st.setSetlists ({ "Show" }, {});
            st.setInfo ("10 Jangle Clean", "09 Funk Clean", "11 Octave Fuzz", "PRESET 10 OF 13", "Capo 2");
            check (draws (st, 1400, 860), "modo palco");
            st.setTunerVisible (true);
            check (draws (st, 1400, 860), "modo palco com afinador");
        }
        {
            PracticeDock d (proc, props, true);
            bool ok = true;
            for (int t = 0; t < 3; ++t) { d.showTab (t); ok = ok && draws (d, 1360, 64); }
            check (ok, "doca Looper / Play along / Drums (as 3 abas)");
        }
        {
            // painel do Amp: lista agrupada de modelos, ligada ao parametro pelo id (nao pela posicao)
            auto* chParam = proc.apvts.getParameter (ids::ampChannel);
            chParam->setValueNotifyingHost (chParam->convertTo0to1 ((float) AmpModule::Channel::plexi));
            ParamPanel panel (proc);
            Selection sel; sel.kind = Selection::Kind::module; sel.module = ModuleId::amp;
            panel.show (sel);
            juce::ComboBox* box = nullptr;
            for (auto* c : panel.getChildren()) if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) box = cb;
            const bool drawn = draws (panel, 1100, 470);
            bool ok = box != nullptr && box->getNumItems() == AmpModule::kNumChannels && box->getText() == "Plexi";
            if (box != nullptr)
            {
                box->setSelectedId ((int) AmpModule::Channel::modernHi + 1, juce::sendNotificationSync);
                ok = ok && juce::roundToInt (proc.apvts.getRawParameterValue (ids::ampChannel)->load()) == (int) AmpModule::Channel::modernHi;
                chParam->setValueNotifyingHost (chParam->convertTo0to1 ((float) AmpModule::Channel::tweed));
                ok = ok && box->getText() == "Tweed";
            }
            if (drawn && args.contains ("--keep"))
            {
                const auto img = panel.createComponentSnapshot (panel.getLocalBounds());
                juce::FileOutputStream os (outFolder (args).getChildFile ("amp-panel.png"));
                if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
            }
            check (drawn && ok, "painel do Amp: " + juce::String (box != nullptr ? box->getNumItems() : 0)
                                + " modelos em grupos; a lista e o parametro andam juntos (Plexi, Modern Hi-Gain, Tweed)");
            chParam->setValueNotifyingHost (chParam->convertTo0to1 ((float) AmpModule::Channel::crunch));
        }
        {
            // painel do Special: cada modo mostra so os seus knobs
            auto* modeParam = proc.apvts.getParameter (ids::spcMode);
            ParamPanel panel (proc);
            Selection sel; sel.kind = Selection::Kind::module; sel.module = ModuleId::special;
            panel.show (sel);
            panel.setSize (1100, 470);
            auto visibleSliders = [&panel]
            {
                int n = 0;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (! ch->isVisible()) continue;
                        if (dynamic_cast<juce::Slider*> (ch) != nullptr) ++n;
                        walk (*ch);
                    }
                };
                walk (panel);
                return n;
            };
            juce::String counts;
            bool ok = true;
            // Sens/Rise/Level; Sens/Attack/Tone/Glide/Level; Wow/Flutter/Age/Noise/Mix/Level;
            // Body/Tone/Mix/Level; Sens/Buzz/Tone/Mix/Level; Sens/Rise/Mix/Level
            const int expected[] = { 3, 5, 6, 4, 5, 4 };
            for (int m = 0; m < 6; ++m)
            {
                modeParam->setValueNotifyingHost (modeParam->convertTo0to1 ((float) m));
                panel.show (sel);
                const bool drawn = draws (panel, 1100, 470);
                const int n = visibleSliders();
                ok = ok && drawn && n == expected[m];
                counts << SpecialModule::modeNames()[m] << " " << n << "; ";
                if (drawn && args.contains ("--keep"))
                {
                    const auto img = panel.createComponentSnapshot (panel.getLocalBounds());
                    juce::FileOutputStream os (outFolder (args).getChildFile ("special-panel-" + juce::String (m) + ".png"));
                    if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
                }
            }
            check (ok, "painel do Special: knobs de cada modo (" + counts + ")");
            modeParam->setValueNotifyingHost (modeParam->convertTo0to1 (0.0f));
        }
        {
            // Harmonist: Key e Scale apagados nos intervalos que valem em qualquer tom; o palco mostra o tom
            auto* modeParam = proc.apvts.getParameter (ids::pitMode);
            auto* ivParam = proc.apvts.getParameter (ids::pitInterval);
            auto setP = [] (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            const float oldMode = proc.apvts.getRawParameterValue (ids::pitMode)->load();
            setP (modeParam, 3.0f);
            ParamPanel panel (proc);
            Selection sel; sel.kind = Selection::Kind::module; sel.module = ModuleId::pitch;
            panel.setSize (1100, 470);
            auto enabledSliders = [&panel]
            {
                int n = 0;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (! ch->isVisible()) continue;
                        if (auto* s = dynamic_cast<juce::Slider*> (ch)) { if (s->isEnabled()) ++n; }
                        walk (*ch);
                    }
                };
                walk (panel);
                return n;
            };
            StageView st (proc);
            setP (ivParam, 0.0f);
            panel.show (sel);
            const int diatonic = enabledSliders();
            const auto stageDiatonic = st.harmonyText();
            setP (ivParam, 8.0f);
            panel.show (sel);
            const int fixed = enabledSliders();
            const auto stageFixed = st.harmonyText();
            setP (ivParam, 0.0f);
            setP (modeParam, 1.0f);
            const auto stageOther = st.harmonyText();
            setP (modeParam, oldMode);
            const bool ok = diatonic == fixed + 2 && stageDiatonic.contains ("3RD UP") && (stageDiatonic.contains (" MAJOR") || stageDiatonic.contains (" MINOR"))
                            && stageFixed.contains ("ANY KEY") && stageFixed.contains ("5TH UP") && stageOther.isEmpty();
            check (ok, "Harmonist na tela: knobs ativos " + juce::String (diatonic) + " no 3rd up, " + juce::String (fixed)
                           + " no 5th up (any key); palco: \"" + stageDiatonic + "\" / \"" + stageFixed + "\"");
        }
        {
            // Whammy, Ring Mod e Ducking no painel: os knobs certos aparecem (e Freq/Ratio trocam de lugar)
            auto setP = [&proc] (const juce::String& id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            auto raw = [&proc] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
            const float oldPit = raw (ids::pitMode), oldSpc = raw (ids::spcMode), oldCar = raw (ids::spcCarrier);
            auto count = [] (ParamPanel& panel, bool enabledOnly)
            {
                int n = 0;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (! ch->isVisible()) continue;
                        if (auto* s = dynamic_cast<juce::Slider*> (ch)) { if (! enabledOnly || s->isEnabled()) ++n; }
                        walk (*ch);
                    }
                };
                walk (panel);
                return n;
            };
            auto show = [&] (ParamPanel& panel, ModuleId m)
            {
                Selection sel; sel.kind = Selection::Kind::module; sel.module = m;
                panel.setSize (1100, 470);
                panel.show (sel);
            };
            ParamPanel panel (proc);
            setP (ids::pitMode, 4.0f);
            show (panel, ModuleId::pitch);
            const int whammy = count (panel, false);
            auto hasLabel = [] (juce::Component& root, const juce::String& text)
            {
                bool found = false;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (auto* l = dynamic_cast<juce::Label*> (ch); l != nullptr && l->isVisible() && l->getText() == text) found = true;
                        walk (*ch);
                    }
                };
                walk (root);
                return found;
            };
            setP (ids::spcMode, 6.0f);
            setP (ids::spcCarrier, 0.0f);
            show (panel, ModuleId::special);
            const int ringShown = count (panel, false), ringFixed = count (panel, true);
            const bool fixedName = hasLabel (panel, "Fixed");
            setP (ids::spcCarrier, 1.0f);
            show (panel, ModuleId::special);
            const int ringFollow = count (panel, true);
            const bool followName = hasLabel (panel, "Follow note");
            const auto subPitch = moduleSubtitle (proc, ModuleId::pitch), subRing = moduleSubtitle (proc, ModuleId::special);
            show (panel, ModuleId::delay2);
            const int delay2 = count (panel, false);
            setP (ids::pitMode, oldPit); setP (ids::spcMode, oldSpc); setP (ids::spcCarrier, oldCar);
            check (whammy == 3 && ringShown == 6 && ringFixed == 5 && ringFollow == 5 && delay2 == 6
                       && subPitch.startsWith ("Whammy") && subRing.startsWith ("Ring Mod  note") && fixedName && followName,
                   "Whammy/Ring Mod/Ducking na tela: Whammy " + juce::String (whammy) + " knobs (Pedal, Bend to, Mix); Ring Mod "
                   + juce::String (ringShown) + " knobs, " + juce::String (ringFixed) + "/" + juce::String (ringFollow) + " ativos; Delay 2 " + juce::String (delay2) + " knobs; Carrier mostra " + (fixedName && followName ? "Fixed/Follow note" : "o numero (ERRADO)") + "; cadeia: \"" + subPitch + "\" / \"" + subRing + "\"");
        }
        props.getFile().deleteFile();
    }

    std::cout << "\n" << (failures == 0 ? "Todos os testes de pratica/MIDI/plugin passaram." : juce::String (failures) + " teste(s) falharam.") << "\n";
    return failures == 0 ? 0 : 4;
}

static int runMatchTests (const juce::StringArray& args)
{
    int failures = 0;
    auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << "  " << (ok ? "ok    " : "FALHOU") << "  " << what << "\n";
        if (! ok) ++failures;
    };
    std::cout << "\n== Match (timbre por referencia) ==\n";

    // 1) o FIR de fase minima segue a curva
    {
        constexpr double sr = 48000.0;
        tonematch::Curve c {};
        for (int i = 0; i < tonematch::kPoints; ++i)
        {
            const double oct = std::log2 (tonematch::freqAt (i) / 1000.0);
            c[(size_t) i] = (float) (8.0 * std::exp (-oct * oct * 2.0) - 5.0 * (tonematch::freqAt (i) > 4000.0 ? 1.0 : 0.0));
        }
        auto ir = tonematch::designFilter (c, 1.0f, sr);
        constexpr int order = 15, n = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> buf ((size_t) n * 2, 0.0f);
        for (int i = 0; i < ir.getNumSamples(); ++i) buf[(size_t) i] = ir.getSample (0, i);
        fft.performFrequencyOnlyForwardTransform (buf.data());
        double worst = 0, worstHz = 0;
        for (double hz : { 100.0, 200.0, 500.0, 800.0, 1000.0, 1500.0, 2500.0, 3000.0, 6000.0, 8000.0 })
        {
            const double got = 20.0 * std::log10 (buf[(size_t) std::round (hz * n / sr)] + 1e-12);
            const double err = std::abs (got - tonematch::curveAt (c, hz));
            if (err > worst) { worst = err; worstHz = hz; }
        }
        int peak = 0;
        for (int i = 1; i < ir.getNumSamples(); ++i) if (std::abs (ir.getSample (0, i)) > std::abs (ir.getSample (0, peak))) peak = i;
        check (worst < 1.0, "o filtro segue a curva: erro maximo " + juce::String (worst, 2) + " dB (em " + juce::String (juce::roundToInt (worstHz)) + " Hz)");
        check (peak < 48, "fase minima: energia no comeco do filtro (pico na amostra " + juce::String (peak) + ", sem latencia)");
        auto flat = tonematch::designFilter ({}, 1.0f, sr);
        double off = 0;
        for (int i = 1; i < flat.getNumSamples(); ++i) off += std::abs (flat.getSample (0, i));
        check (std::abs (flat.getSample (0, 0) - 1.0f) < 1e-3f && off < 1e-3, "curva vazia = filtro neutro");
    }

    const auto testDir = GuitarProcessor::getAppFolder().getChildFile ("DI de teste");
    auto di = loadDi (testDir.getChildFile ("Boogiesnakes Gtr3 DI (trecho).wav"));
    constexpr double sr = 44100.0;
    if (di.getNumSamples() == 0)
    {
        GuitarSynth synth (sr);
        di = synth.render (demoSong(), 12.0);
        std::cout << "  (DI real nao encontrado: usando a guitarra sintetizada)\n";
    }
    auto presetXml = [] (const juce::String& name, std::function<void (GuitarProcessor&)> tweak = {})
    {
        GuitarProcessor proc;
        PresetManager presets (proc);
        presets.load (PresetManager::getFolder().getChildFile (name + PresetManager::extension));
        if (tweak) tweak (proc);
        return proc.createStateXml();
    };
    auto set = [] (GuitarProcessor& proc, const juce::String& id, float v)
    { auto* prm = proc.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
    auto render = [&] (const juce::XmlElement& state)
    {
        GuitarProcessor proc;
        proc.restoreStateXml (state);
        double secs = 0;
        return runThrough (proc, di, sr, secs);
    };
    auto rmsDb = [] (const juce::AudioBuffer<float>& b) { return juce::Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples()), -120.0f); };
    const auto out = outFolder (args).getChildFile ("Match");
    out.createDirectory();

    // 2) referencia feita no proprio app (outro gabinete e EQ): o Match tem que chegar perto
    {
        auto mine = presetXml ("02 Classic Crunch");
        auto refState = presetXml ("02 Classic Crunch", [&] (GuitarProcessor& p)
        {
            set (p, ids::cabModel, 0); set (p, ids::eqOn, 1); set (p, ids::eqLowMid, -6); set (p, ids::eqHighMid, 5); set (p, ids::eqHigh, -4);
        });
        const auto reference = render (*refState);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto res = GuitarProcessor::computeToneMatch (*mine, di, sr, reference, sr);
        const auto secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        check (res.ok && res.after < res.before * 0.45 && res.after < 1.6,
               "referencia do proprio app (outro gabinete + EQ): diferenca " + juce::String (res.before, 1) + " dB -> " + juce::String (res.after, 1)
               + " dB, analise em " + juce::String (secs, 1) + " s");

        // o Match nao muda o volume, so o timbre; Amount 0 = desligado
        GuitarProcessor proc;
        proc.restoreStateXml (*mine);
        double s = 0;
        const auto offOut = runThrough (proc, di, sr, s);
        proc.setMatchCurve (res.curve, "ref.wav|di.wav|1|1");
        set (proc, ids::matchOn, 1);
        const auto onOut = runThrough (proc, di, sr, s);
        set (proc, ids::matchAmount, 0);
        proc.updateCabImpulseNow();
        const auto zeroOut = runThrough (proc, di, sr, s);
        check (std::abs (rmsDb (onOut) - rmsDb (offOut)) < 1.5f, "volume quase igual com e sem Match (" + juce::String (rmsDb (offOut), 1) + " -> "
                                                                   + juce::String (rmsDb (onOut), 1) + " dBFS)");
        float diff = 0;
        for (int i = 0; i < zeroOut.getNumSamples(); ++i) diff = juce::jmax (diff, std::abs (zeroOut.getSample (0, i) - offOut.getSample (0, i)));
        check (juce::Decibels::gainToDecibels (diff, -200.0f) < -60.0f, "Amount 0% = som original (diferenca " + juce::String (juce::Decibels::gainToDecibels (diff, -200.0f), 0) + " dB)");
    }

    // 3) referencia real: o mesmo DI gravado num amp de verdade, com microfone
    const auto realRef = testDir.getChildFile ("Boogiesnakes Gtr3 AMP REAL (referencia).wav");
    if (realRef.existsAsFile())
    {
        juce::AudioBuffer<float> ref;
        double refRate = 0;
        juce::String error;
        GuitarProcessor::readAudioFile (realRef, ref, refRate, error);
        for (const auto* name : { "02 Classic Crunch", "01 Crystal Clean" })
        {
            auto mine = presetXml (name);
            const auto res = GuitarProcessor::computeToneMatch (*mine, di, sr, ref, refRate);
            check (res.ok && res.after < res.before * 0.6, juce::String (name) + " -> amp real: diferenca " + juce::String (res.before, 1) + " dB -> "
                                                          + juce::String (res.after, 1) + " dB");
            if (! res.ok) continue;
            juce::StringArray pts;
            for (double hz : { 80.0, 160.0, 315.0, 630.0, 1250.0, 2500.0, 5000.0, 10000.0 })
                pts.add (juce::String (hz < 1000 ? juce::String ((int) hz) : juce::String (hz / 1000.0, 1) + "k") + " " + juce::String (tonematch::curveAt (res.curve, hz), 1));
            std::cout << "          curva (dB): " << pts.joinIntoString ("  ") << "\n";
            GuitarProcessor proc;
            proc.restoreStateXml (*mine);
            double s = 0;
            writeWav (out.getChildFile (juce::String (name) + " - sem Match.wav"), runThrough (proc, di, sr, s), sr);
            proc.setMatchCurve (res.curve, {});
            set (proc, ids::matchOn, 1);
            writeWav (out.getChildFile (juce::String (name) + " - com Match.wav"), runThrough (proc, di, sr, s), sr);
        }
    }

    // 4) estado: a curva vai no preset, presets antigos ganham o bloco logo depois do gabinete
    {
        GuitarProcessor proc;
        tonematch::Curve c {};
        c[10] = 4.5f; c[30] = -7.25f;
        proc.setMatchCurve (c, "C:/x/ref.wav|C:/x/di.wav|5.00|1.00");
        auto xml = proc.createStateXml();
        GuitarProcessor other;
        other.restoreStateXml (*xml);
        tonematch::Curve back {};
        check (other.getMatchCurve (back) && back == c && other.getMatchInfo().startsWith ("C:/x/ref.wav"), "a curva e salva e volta com o preset");

        auto old = presetXml ("01 Crystal Clean");
        old->setAttribute (ids::chainOrderList.toString(), "pit,cmp,wah,od,drv,eq2,amp,cab,eq,mod,mod2,dly,dly2,rev");
        old->removeAttribute (ids::matchCurve.toString());
        other.restoreStateXml (*old);
        const auto order = other.getOrder();
        const auto at = [&order] (ModuleId m) { return (int) (std::find (order.begin(), order.end(), m) - order.begin()); };
        check (! other.getMatchCurve (back) && at (ModuleId::match) == at (ModuleId::cab) + 1
                   && other.apvts.getRawParameterValue (ids::matchOn)->load() < 0.5f,
               "preset antigo: sem curva, Match desligado logo depois do Cab");
        check (at (ModuleId::special) == at (ModuleId::wah) + 1 && other.apvts.getRawParameterValue (ids::spcOn)->load() < 0.5f,
               "preset antigo: Special desligado, logo depois do Wah");
        GuitarProcessor withSpecial;
        withSpecial.apvts.getParameter (ids::spcOn)->setValueNotifyingHost (1.0f);
        withSpecial.apvts.getParameter (ids::spcMode)->setValueNotifyingHost (withSpecial.apvts.getParameter (ids::spcMode)->convertTo0to1 (1.0f));
        auto moved = withSpecial.getOrder();
        std::rotate (moved.begin(), std::find (moved.begin(), moved.end(), ModuleId::special), std::find (moved.begin(), moved.end(), ModuleId::special) + 1);
        withSpecial.setOrder (moved);   // Special no comeco da cadeia
        auto saved = withSpecial.createStateXml();
        GuitarProcessor back2;
        back2.restoreStateXml (*saved);
        check (back2.getOrder()[0] == ModuleId::special && back2.apvts.getRawParameterValue (ids::spcOn)->load() > 0.5f
                   && juce::roundToInt (back2.apvts.getRawParameterValue (ids::spcMode)->load()) == 1,
               "Special: ligado, modo e posicao na cadeia voltam com o preset (16 blocos na ordem)");
    }

    // 5) Comparar: a referencia toca no lugar da guitarra, no mesmo volume, sincronizada com o Reamp
    if (realRef.existsAsFile())
    {
        GuitarProcessor proc;
        PresetManager presets (proc);
        presets.load (PresetManager::getFolder().getChildFile (juce::String ("02 Classic Crunch") + PresetManager::extension));
        constexpr int block = 128;
        proc.prepareToPlay (sr, block);
        proc.updateCabImpulseNow();
        juce::Thread::sleep (400);
        auto waitFor = [] (std::function<bool()> ready) { for (int i = 0; i < 200 && ! ready(); ++i) juce::Thread::sleep (25); return ready(); };
        proc.startReamp (testDir.getChildFile ("Boogiesnakes Gtr3 DI (trecho).wav"));
        proc.loadReference (realRef);
        const bool loaded = waitFor ([&] { return proc.getReampStatus().active && proc.getReferenceStatus().ready && ! proc.getReferenceStatus().loading; });
        juce::AudioBuffer<float> refAudio;
        double refRate = 0;
        juce::String error;
        GuitarProcessor::readAudioFile (realRef, refAudio, refRate, error);
        const int len = refAudio.getNumSamples();

        juce::MidiBuffer midi;
        auto play = [&] (int samples)
        {
            juce::AudioBuffer<float> out (2, samples), io (2, block);
            for (int pos = 0; pos < samples; pos += block)
            {
                const int n = juce::jmin (block, samples - pos);
                juce::AudioBuffer<float> view (io.getArrayOfWritePointers(), 2, n);
                view.clear();
                proc.processBlock (view, midi);
                for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, view, c, 0, n);
            }
            return out;
        };
        // melhor correlacao com a referencia (deslocamentos de bloco em bloco: o Reamp anda de 128 em 128)
        auto bestCorrelation = [&] (const juce::AudioBuffer<float>& out)
        {
            const int span = juce::jmin (out.getNumSamples(), (int) (0.25 * sr));
            // o trecho mais forte da saida (a gravacao tem partes em silencio)
            int start = 0;
            float loudest = -1.0f;
            for (int st = 0; st + span <= out.getNumSamples(); st += (int) (0.25 * sr))
                if (const float rms = out.getRMSLevel (0, st, span); rms > loudest) { loudest = rms; start = st; }
            const float* o = out.getReadPointer (0, start);
            const float* r = refAudio.getReadPointer (0);
            auto corrAt = [&] (int off)
            {
                double xy = 0, xx = 0, yy = 0;
                for (int i = 0; i < span; ++i)
                {
                    const double x = o[i], y = r[((off % len) + len + i) % len];
                    xy += x * y; xx += x * x; yy += y * y;
                }
                return xx > 0 && yy > 0 ? xy / std::sqrt (xx * yy) : 0.0;
            };
            // de 8 em 8 amostras, depois amostra a amostra perto do melhor
            double best = 0;
            int bestOff = 0;
            for (int off = 0; off < len; off += 8)
                if (const double c = corrAt (off); c > best) { best = c; bestOff = off; }
            for (int off = bestOff - 8; off <= bestOff + 8; ++off) best = std::max (best, corrAt (off));
            return best;
        };

        play ((int) sr);   // o medidor aprende o volume da guitarra
        const auto guitar = play (len);
        proc.setComparing (true);
        play ((int) (0.1 * sr));   // crossfade
        const auto heard = play (len / 2);
        const auto st = proc.getReferenceStatus();
        const float gDb = juce::Decibels::gainToDecibels ((float) ReferencePlayer::playedRms (guitar, sr));
        const float hDb = juce::Decibels::gainToDecibels ((float) ReferencePlayer::playedRms (heard, sr));
        const double corrOn = bestCorrelation (heard);
        check (loaded && st.synced && corrOn > 0.97 && std::abs (hDb - gDb) < 1.5f,
               "Comparar: toca a referencia sincronizada com o Reamp (correlacao " + juce::String (corrOn, 3) + "), volume "
               + juce::String (gDb, 1) + " -> " + juce::String (hDb, 1) + " dBFS");
        writeWav (out.getChildFile ("Comparar - guitarra e referencia.wav"), [&]
        {
            juce::AudioBuffer<float> both (2, guitar.getNumSamples() + heard.getNumSamples());
            for (int c = 0; c < 2; ++c) { both.copyFrom (c, 0, guitar, c, 0, guitar.getNumSamples()); both.copyFrom (c, guitar.getNumSamples(), heard, c, 0, heard.getNumSamples()); }
            return both;
        }(), sr);

        proc.setComparing (false);
        play ((int) (0.1 * sr));
        const double corrOff = bestCorrelation (play ((int) sr));
        check (corrOff < 0.6, "desligar volta para a guitarra (correlacao com a referencia " + juce::String (corrOff, 2) + ")");

        // outra gravacao no Reamp: a referencia toca solta (sem sincronia), no mesmo volume
        proc.startReamp (testDir.getChildFile ("10_Gtr3DI.wav"));
        waitFor ([&] { return proc.getReampStatus().active && ! proc.getReampStatus().loading; });
        play ((int) (3 * sr));
        proc.setComparing (true);
        play ((int) (0.1 * sr));
        const auto loose = play ((int) (4 * sr));
        const auto st2 = proc.getReferenceStatus();
        const float g2 = proc.getGuitarLevelDb();
        const float l2 = juce::Decibels::gainToDecibels ((float) ReferencePlayer::playedRms (loose, sr));
        const double corrLoose = bestCorrelation (loose);
        check (! st2.synced && corrLoose > 0.97 && std::abs (l2 - g2) < 2.0f,
               "outro DI no Reamp: a referencia toca solta (correlacao " + juce::String (corrLoose, 3) + (st2.synced ? ", sincronizada?!" : "")
               + "), no volume da guitarra (" + juce::String (g2, 1) + " -> " + juce::String (l2, 1) + " dBFS)");
        proc.setComparing (false);
        proc.stopReamp();
    }

    std::cout << (failures == 0 ? "Todos os testes do Match passaram.\n" : "Ha testes do Match falhando.\n");
    return failures;
}

// Exportar gravacao em MP3: tamanho, duracao, taxa, nivel, conversao de taxa e cancelamento
static int runExportTests (const juce::StringArray&)
{
    int failures = 0;
    auto expect = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  ok    " : "  FALHA ") << what << "\n";
        if (! ok) ++failures;
    };

    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("BundFxExportTest");
    dir.deleteRecursively();
    dir.createDirectory();
    struct Cleanup { juce::File f; ~Cleanup() { f.deleteRecursively(); } } cleanup { dir };

    auto writeWav = [] (const juce::File& f, double rate, int channels, double seconds, std::initializer_list<std::pair<float, float>> tones)
    {
        juce::AudioBuffer<float> b (channels, (int) (rate * seconds));
        int c = 0;
        for (auto [hz, amp] : tones)
        {
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (c, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
            if (++c >= channels) break;
        }
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
        auto w = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                 .withNumChannels (channels).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    };

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    auto rmsDb = [] (juce::AudioFormatReader& r, int ch)
    {
        const int start = (int) (r.sampleRate * 0.5), n = (int) (r.sampleRate * 1.0);
        juce::AudioBuffer<float> b ((int) r.numChannels, n);
        r.read (&b, 0, n, start, true, true);
        return juce::Decibels::gainToDecibels (b.getRMSLevel (ch, 0, n));
    };
    auto partialsLeft = [&dir] { return dir.findChildFiles (juce::File::findFiles, false, "*.exporting.mp3").size(); };

    std::cout << "Exportar MP3\n";

    // gravacao normal da ME-80: estereo, 44,1 kHz, 24 bits
    {
        const auto wav = dir.getChildFile ("BundFx_test.wav");
        expect (writeWav (wav, 44100.0, 2, 4.0, { { 220.0f, 0.5f }, { 330.0f, 0.25f } }), "WAV de teste criado");
        float last = 0.0f; int calls = 0;
        const auto r = timbre::RecordingExport::toMp3 (wav, timbre::RecordingExport::mp3For (wav), [&] (float p) { last = p; ++calls; return true; });
        expect (r.ok && r.kbps == 256, "estereo 44,1 kHz exportado a " + juce::String (r.kbps) + " kbps" + (r.ok ? juce::String() : ": " + r.error));
        expect (r.file == dir.getChildFile ("BundFx_test.mp3") && r.file.existsAsFile(), "MP3 ao lado do WAV, mesmo nome");
        expect (r.bytes > 0 && r.bytes * 5 < r.sourceBytes,
                "bem menor: " + juce::File::descriptionOfSizeInBytes (r.bytes) + " contra " + juce::File::descriptionOfSizeInBytes (r.sourceBytes)
                + " (" + juce::String ((double) r.sourceBytes / juce::jmax<juce::int64> (1, r.bytes), 1) + "x)");
        expect (calls > 10 && std::abs (last - 1.0f) < 1.0e-4f, "progresso chega a 100% (" + juce::String (calls) + " avisos)");
        expect (partialsLeft() == 0, "nenhum arquivo provisorio sobrando");
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (r.file));
        expect (rd != nullptr, "MP3 legivel");
        if (rd != nullptr)
        {
            const double secs = (double) rd->lengthInSamples / rd->sampleRate;
            expect (std::abs (rd->sampleRate - 44100.0) < 1.0 && rd->numChannels == 2, "44,1 kHz, 2 canais");
            expect (std::abs (secs - 4.0) < 0.15, "duracao " + juce::String (secs, 3) + " s (WAV: 4 s)");
            const float l = rmsDb (*rd, 0), rr = rmsDb (*rd, 1);
            const float el = juce::Decibels::gainToDecibels (0.5f / std::sqrt (2.0f)), er = juce::Decibels::gainToDecibels (0.25f / std::sqrt (2.0f));
            expect (std::abs (l - el) < 0.5f && std::abs (rr - er) < 0.5f,
                    "nivel preservado: E " + juce::String (l - el, 2) + " dB, D " + juce::String (rr - er, 2) + " dB");
        }
        rd.reset();
        // de novo por cima: substitui o MP3 anterior
        const auto again = timbre::RecordingExport::toMp3 (wav, timbre::RecordingExport::mp3For (wav));
        expect (again.ok && dir.findChildFiles (juce::File::findFiles, false, "*.mp3").size() == 1, "exportar de novo substitui o MP3");
    }

    // DI mono a 96 kHz (outra interface): vira 48 kHz mono
    {
        const auto wav = dir.getChildFile ("BundFx_test_DI.wav");
        expect (writeWav (wav, 96000.0, 1, 2.0, { { 440.0f, 0.5f } }), "WAV mono 96 kHz criado");
        const auto r = timbre::RecordingExport::toMp3 (wav, timbre::RecordingExport::mp3For (wav));
        expect (r.ok && r.kbps >= 96 && r.kbps <= 160, "mono 96 kHz exportado a " + juce::String (r.kbps) + " kbps" + (r.ok ? juce::String() : ": " + r.error));
        std::unique_ptr<juce::AudioFormatReader> rd (r.ok ? fm.createReaderFor (r.file) : nullptr);
        if (rd != nullptr)
        {
            const double secs = (double) rd->lengthInSamples / rd->sampleRate;
            expect (std::abs (rd->sampleRate - 48000.0) < 1.0 && rd->numChannels == 1, "convertido para 48 kHz, 1 canal ("
                    + juce::String (rd->sampleRate) + " Hz, " + juce::String ((int) rd->numChannels) + " ch)");
            expect (std::abs (secs - 2.0) < 0.15, "duracao " + juce::String (secs, 3) + " s (WAV: 2 s)");
            const float d = rmsDb (*rd, 0) - juce::Decibels::gainToDecibels (0.5f / std::sqrt (2.0f));
            expect (std::abs (d) < 0.5f, "nivel preservado: " + juce::String (d, 2) + " dB");
        }
        else expect (false, "MP3 mono legivel");
    }

    // cancelar no meio: nao sobra nada
    {
        const auto wav = dir.getChildFile ("BundFx_cancel.wav");
        writeWav (wav, 44100.0, 2, 4.0, { { 220.0f, 0.5f }, { 220.0f, 0.5f } });
        const auto r = timbre::RecordingExport::toMp3 (wav, timbre::RecordingExport::mp3For (wav), [] (float p) { return p < 0.3f; });
        expect (! r.ok && ! timbre::RecordingExport::mp3For (wav).exists() && partialsLeft() == 0, "cancelado: nenhum MP3 nem provisorio");
    }

    // arquivo que nao e audio
    {
        const auto junk = dir.getChildFile ("nao_e_audio.wav");
        junk.replaceWithText ("isto nao e um WAV");
        const auto r = timbre::RecordingExport::toMp3 (junk, timbre::RecordingExport::mp3For (junk));
        expect (! r.ok && r.error.isNotEmpty() && ! timbre::RecordingExport::mp3For (junk).exists(), "arquivo invalido: erro claro (" + r.error + ")");
    }

    std::cout << (failures == 0 ? "Todos os testes de exportacao passaram.\n" : "Ha testes de exportacao falhando.\n");
    return failures;
}

int main (int argc, char* argv[])
{
    juce::SystemStats::setApplicationCrashHandler ([] (void*)
    {
        std::cout << "\n*** FALHA ***\n" << juce::SystemStats::getStackBacktrace() << std::endl;
        std::exit (3);
    });

    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (juce::String::fromUTF8 (argv[i]));

    // --presets-folder pasta: presets de fabrica (e os lidos/gravados) nessa pasta, nao em Documentos/BundFx/Presets.
    // --test sempre usa uma pasta temporaria, apagada no fim.
    // (variavel de ambiente do processo: vale tambem para o plugin carregado nos testes)
    auto usePresetsFolder = [] (const juce::File& f) { _wputenv_s (L"BUNDFX_PRESETS_FOLDER", f.getFullPathName().toWideCharPointer()); };
    if (const int pf = args.indexOf ("--presets-folder"); pf >= 0 && pf + 1 < args.size())
        usePresetsFolder (juce::File::getCurrentWorkingDirectory().getChildFile (args[pf + 1]));
    if (args.contains ("--test"))
    {
        const auto tmpPresets = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("BundFxTestPresets");
        tmpPresets.deleteRecursively();
        usePresetsFolder (tmpPresets);
        if (PresetManager::getFolder() != tmpPresets) { std::cout << "pasta de presets de teste nao foi aceita\n"; return 1; }
        struct Cleanup { juce::File f; ~Cleanup() { f.deleteRecursively(); } } cleanup { tmpPresets };
        const int r = runModuleTests (args);
        const int r2 = runPracticeTests (args);
        const int r3 = runCaptureTests (args);
        const int r4 = runCabRoomTests (args);
        const int r5 = runMatchTests (args);
        const int r6 = runExportTests (args);
        return r != 0 ? r : (r2 != 0 ? r2 : (r3 != 0 ? r3 : (r4 != 0 ? r4 : (r5 != 0 ? r5 : r6))));
    }
    // --icon arquivo.png: icone do app (quadrado arredondado escuro com a marca), 512 px
    if (const int iconArg = args.indexOf ("--icon"); iconArg >= 0 && iconArg + 1 < args.size())
    {
        constexpr int size = 512;
        juce::Image img (juce::Image::ARGB, size, size, true);
        {
            juce::Graphics g (img);
            const auto r = juce::Rectangle<float> (0, 0, (float) size, (float) size).reduced (14.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b2f37), r.getX(), r.getY(), juce::Colour (0xff15171b), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 112.0f);
            g.setColour (juce::Colour (0xff3a3f4a));
            g.drawRoundedRectangle (r.reduced (1.5f), 112.0f, 3.0f);
            const auto area = r.withSizeKeepingCentre (r.getWidth() * 0.72f, r.getHeight() * 0.56f).translated (0.0f, 4.0f);
            // brilho: a marca mais grossa, desfocada, por baixo
            constexpr int down = 16;   // desenha pequeno e amplia: desfoque suave e centrado
            juce::Image glow (juce::Image::ARGB, size / down, size / down, true);
            {
                juce::Graphics gg (glow);
                gg.addTransform (juce::AffineTransform::scale (1.0f / (float) down));
                draw::logo (gg, area.expanded (13.0f * 1.6f), 13.0f * 2.6f, false);   // mesmo encaixe da marca nitida
            }
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.setOpacity (0.6f);
            g.drawImage (glow, 0, 0, size, size, 0, 0, size / down, size / down);
            g.setOpacity (1.0f);
            draw::logo (g, area, 13.0f, false);
        }
        const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (args[iconArg + 1]));
        out.deleteFile();
        juce::FileOutputStream os (out);
        const bool ok = os.openedOk() && juce::PNGImageFormat().writeImageToStream (img, os);
        std::cout << (ok ? "Icone salvo: " : "Falhou: ") << out.getFullPathName() << "\n";
        return ok ? 0 : 1;
    }
    if (args.contains ("--check-update"))
    {
        // mesma consulta do botao de versao do app
        std::cout << "Repositorio: " << UpdateChecker::repo() << "  |  esta versao: " << UpdateChecker::currentVersion() << "\n";
        const auto r = UpdateChecker::fetchLatest();
        if (! r.ok) std::cout << "Resposta: " << r.error << "\n";
        else std::cout << "Ultima release: " << r.latest << (r.newer ? "  (mais nova: o app mostraria o aviso)" : "  (nao e mais nova)") << "\n" << r.url << "\n";
        return 0;
    }
    if (args.contains ("--test-modules") || args.contains ("--calibrate-drives"))
        return runModuleTests (args);
    if (args.contains ("--test-practice"))
        return runPracticeTests (args);
    if (args.contains ("--test-capture"))
        return runCaptureTests (args);
    if (args.contains ("--test-cab"))
        return runCabRoomTests (args);
    if (args.contains ("--test-match"))
        return runMatchTests (args);
    if (args.contains ("--test-export"))
        return runExportTests (args);
    // --export-mp3 gravacao.wav: o mesmo MP3 do botao Export MP3 (ao lado do arquivo)
    if (const int ex = args.indexOf ("--export-mp3"); ex >= 0 && ex + 1 < args.size())
    {
        const auto src = juce::File::getCurrentWorkingDirectory().getChildFile (args[ex + 1]);
        const auto r = timbre::RecordingExport::toMp3 (src, timbre::RecordingExport::mp3For (src));
        if (! r.ok) { std::cout << "Falhou: " << r.error << "\n"; return 1; }
        std::cout << r.file.getFullPathName() << "  " << juce::File::descriptionOfSizeInBytes (r.bytes)
                  << " (WAV: " << juce::File::descriptionOfSizeInBytes (r.sourceBytes) << ")\n";
        return 0;
    }

    constexpr double sr = 44100.0;  // taxa da ME-80
    juce::AudioBuffer<float> di;
    juce::String diName = "guitarra sintetizada";

    const int diArg = args.indexOf ("--di");
    if (diArg >= 0 && diArg + 1 < args.size())
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        const juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (args[diArg + 1]);
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) { std::cout << "Nao consegui ler " << f.getFullPathName() << "\n"; return 1; }
        di.setSize (1, (int) reader->lengthInSamples);
        reader->read (&di, 0, (int) reader->lengthInSamples, 0, true, false);
        if (std::abs (reader->sampleRate - sr) > 1.0)
            std::cout << "Aviso: o arquivo tem " << reader->sampleRate << " Hz; sera tratado como 44100 Hz.\n";
        diName = f.getFileName();

        // DIs de origens diferentes chegam com niveis muito diferentes, e o nivel de entrada
        // muda o quanto o amp/drive saturam. Por padrao, normaliza o pico em -8 dBFS (o mesmo
        // nivel da guitarra sintetizada). --raw mantem o nivel original do arquivo.
        if (! args.contains ("--raw"))
        {
            const float peak = di.getMagnitude (0, 0, di.getNumSamples());
            if (peak > 0.0f)
            {
                di.applyGain (dbToGain (-8.0f) / peak);
                std::cout << "DI normalizado: pico " << juce::String (gainToDb (peak), 1) << " -> -8.0 dBFS\n";
            }
        }
    }
    else
    {
        GuitarSynth synth (sr);
        di = synth.render (demoSong(), 17.5);
    }

    auto folder = outFolder (args);
    folder.createDirectory();
    writeWav (folder.getChildFile ("00 DI (sinal limpo).wav"), di, sr);

    // --ir arquivo.wav: troca o gabinete de todos os presets por esse IR
    juce::File irFile;
    const int irArg = args.indexOf ("--ir");
    if (irArg >= 0 && irArg + 1 < args.size())
    {
        irFile = juce::File::getCurrentWorkingDirectory().getChildFile (args[irArg + 1]);
        if (! irFile.existsAsFile()) { std::cout << "IR nao encontrado: " << irFile.getFullPathName() << "\n"; return 1; }
        folder = folder.getChildFile ("Com IR - " + irFile.getFileNameWithoutExtension());
        folder.createDirectory();
    }

    GuitarProcessor proc;
    PresetManager presets (proc);
    // --refresh-factory: recria presets de fabrica que faltam (e atualiza os desatualizados; os do usuario ficam)
    if (args.contains ("--refresh-factory")) presets.restoreFactoryPresets (true, true);
    const double length = di.getNumSamples() / sr;

    // --pedals: cada modelo de Overdrive e de Distortion, no mesmo amp/gabinete, para comparar
    if (args.contains ("--pedals"))
    {
        auto set = [&] (const juce::String& id, float v) { auto* prm = proc.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
        auto base = [&]
        {
            presets.load (PresetManager::getFolder().getChildFile (juce::String ("02 Classic Crunch") + PresetManager::extension));
            set (ids::odOn, 0); set (ids::drvOn, 0); set (ids::dlyOn, 0); set (ids::modOn, 0); set (ids::cmpOn, 0);
            set (ids::revOn, 1); set (ids::revType, 0); set (ids::revDecay, 1.0f); set (ids::revMix, 10.0f);
        };
        std::cout << "Fonte: " << diName << "\nSaida: " << folder.getFullPathName() << "\n\n";
        auto render = [&] (const juce::String& name)
        {
            double secs = 0;
            proc.takeLimiterReductionDb();
            auto out = runThrough (proc, di, sr, secs);
            const auto st = analyse (out, sr, secs);
            writeWav (folder.getChildFile (name + ".wav"), out, sr);
            std::cout << name.paddedRight (' ', 34) << juce::String (st.peakDb, 1).paddedLeft (' ', 6) << " pico  "
                      << juce::String (st.rmsDb, 1).paddedLeft (' ', 6) << " RMS" << (st.finite ? "" : "  <-- NaN/Inf!") << "\n";
        };
        base(); render ("00 Amp sem pedal (Crunch)");
        for (int t = 0; t < OverdriveModule::typeNames().size(); ++t)
        {
            // Overdrive como se usa: empurrando o amp crocante (o clean boost so sobe o volume)
            base(); set (ids::odOn, 1); set (ids::odType, (float) t); set (ids::odTone, 5.5f);
            set (ids::odDrive, t == (int) OverdriveModule::Type::cleanBoost ? 5.0f : 4.0f);
            set (ids::odLevel, t == (int) OverdriveModule::Type::cleanBoost ? 0.0f : 4.0f);
            render ("OD " + juce::String (t + 1) + " " + OverdriveModule::typeNames()[t]);
        }
        for (int t = 0; t < DriveModule::typeNames().size(); ++t)
        {
            // Distortion num amp limpo (o pedal faz o som)
            base(); set (ids::ampChannel, 0); set (ids::ampGain, 4.5f); set (ids::cabModel, 2);
            set (ids::drvOn, 1); set (ids::drvType, (float) t); set (ids::drvGain, 6.0f); set (ids::drvTone, 5.5f);
            set (ids::gateOn, 1); set (ids::gateThresh, -58.0f);
            render ("DS " + juce::String (t + 1) + " " + DriveModule::typeNames()[t]);
        }
        base(); set (ids::odOn, 1); set (ids::odType, 0); set (ids::odDrive, 1.0f); set (ids::odLevel, 6.0f);
        set (ids::ampChannel, 0); set (ids::ampGain, 4.5f); set (ids::cabModel, 2);
        set (ids::drvOn, 1); set (ids::drvType, 5); set (ids::drvGain, 6.0f); set (ids::gateOn, 1); set (ids::gateThresh, -55.0f);
        render ("Combo - Mid-hump empurrando o Modern high-gain");
        if (! args.contains ("--mods")) return 0;
        // --mods: os modos novos do Mod num amp limpo
        struct ModDemo { const char* name; int mode; float rate, depth, mix, texture; int pattern; };
        const ModDemo demos[] = {
            { "MOD 1 Rotary slow", 5, 0.8f, 6.0f, 100, 3.0f, 0 }, { "MOD 2 Rotary fast", 5, 6.7f, 6.0f, 100, 3.0f, 0 },
            { "MOD 3 Uni-Vibe", 6, 1.3f, 6.0f, 50, 5.0f, 0 }, { "MOD 4 Ensemble", 7, 0.6f, 5.0f, 50, 4.0f, 0 },
            { "MOD 5 Harmonic tremolo", 8, 4.0f, 7.0f, 50, 3.0f, 0 },
            { "MOD 6 Pattern tremolo (8ths, 120 BPM)", 9, 2.0f, 8.0f, 50, 2.0f, 1 },
            { "MOD 7 Pattern tremolo (gallop, 120 BPM)", 9, 2.0f, 8.0f, 50, 2.0f, 2 } };
        for (const auto& d : demos)
        {
            base(); set (ids::ampChannel, 0); set (ids::ampGain, 4.5f); set (ids::cabModel, 1);
            set (ids::modOn, 1); set (ids::modMode, (float) d.mode); set (ids::modRate, d.rate); set (ids::modDepth, d.depth);
            set (ids::modMix, d.mix); set (ids::modTexture, d.texture); set (ids::modPattern, (float) d.pattern);
            set (ids::revMix, 16.0f);
            render (d.name);
        }
        return 0;
    }

    if (irFile.existsAsFile()) std::cout << "Gabinete: IR " << irFile.getFileName() << "\n";
    std::cout << "Fonte: " << diName << "  (" << juce::String (length, 1) << " s)\n";
    std::cout << "Saida: " << folder.getFullPathName() << "\n\n";
    std::cout << juce::String ("Preset").paddedRight (' ', 24) << "Pico     RMS      Cauda    Clip  Limit.  Tempo real\n";

    bool allOk = true;
    // --only texto: so os presets cujo nome contem o texto
    const int onlyArg = args.indexOf ("--only");
    const juce::String only = onlyArg >= 0 && onlyArg + 1 < args.size() ? args[onlyArg + 1] : juce::String();
    for (const auto& file : presets.getPresetFiles())
      for (int scene = 0; scene < GuitarProcessor::kNumScenes; ++scene)
    {
        if (only.isNotEmpty() && ! file.getFileName().containsIgnoreCase (only)) break;
        presets.load (file);
        // presets com cenas: um WAV por cena ("20 Live Scenes - 2 Solo")
        if (scene > 0 && ! proc.isSceneUsed (scene)) break;
        juce::String name = file.getFileNameWithoutExtension();
        if (proc.isSceneUsed (1))
        {
            proc.selectScene (scene);
            name << " - " << (scene + 1) << " " << proc.getSceneName (scene);
        }
        if (irFile.existsAsFile()) proc.setCabUserIr (irFile);
        double secs = 0;
        proc.takeLimiterReductionDb();
        auto out = runThrough (proc, di, sr, secs);
        const float limDb = proc.takeLimiterReductionDb();
        const auto s = analyse (out, sr, secs);
        writeWav (folder.getChildFile (name + ".wav"), out, sr);

        const double speed = length / juce::jmax (secs, 1e-6);
        std::cout << name.paddedRight (' ', 24)
                  << juce::String (s.peakDb, 1).paddedLeft (' ', 5) << "  "
                  << juce::String (s.rmsDb, 1).paddedLeft (' ', 6) << "  "
                  << juce::String (s.tailRmsDb, 1).paddedLeft (' ', 6) << "  "
                  << juce::String (s.clipped).paddedLeft (' ', 5) << "  "
                  << (limDb > 0.05f ? "-" + juce::String (limDb, 1) : juce::String ("0")).paddedLeft (' ', 6) << "  "
                  << juce::String (juce::roundToInt (speed)) << "x"
                  << (s.finite ? "" : "  <-- NaN/Inf!") << "\n";
        allOk = allOk && s.finite;
    }

    // Comparacao dos dois motores do Pitch: o mesmo clean transposto -2 semitons
    for (int engine = 0; engine < (only.isEmpty() ? 2 : 0); ++engine)
    {
        const auto clean = PresetManager::getFolder().getChildFile (juce::String ("01 Crystal Clean") + PresetManager::extension);
        if (! presets.load (clean)) break;
        auto set = [&] (const juce::String& id, float v) { auto* prm = proc.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
        set ("pit_on", 1); set ("pit_mode", 1); set ("pit_engine", (float) engine); set ("pit_semis", -2); set ("pit_mix", 100);
        if (irFile.existsAsFile()) proc.setCabUserIr (irFile);
        double secs = 0;
        auto out = runThrough (proc, di, sr, secs);
        const auto name = juce::String ("Pitch -2 st - ") + (engine == 0 ? "Low latency" : "Quality");
        writeWav (folder.getChildFile (name + ".wav"), out, sr);
        const auto s = analyse (out, sr, secs);
        std::cout << name.paddedRight (' ', 24) << juce::String (s.peakDb, 1).paddedLeft (' ', 5) << "  " << juce::String (s.rmsDb, 1).paddedLeft (' ', 6)
                  << "  (comparacao dos motores do Pitch)\n";
    }

    std::cout << "\nPico/RMS/Cauda em dBFS. Cauda = ultimos 0,4 s (ruido ou reverb restante).\n"
              << "Clip = amostras em 0 dBFS. Limit. = maior reducao do limitador de saida (dB).\nTempo real = quantas vezes mais rapido que o tempo real.\n";
    return allOk ? 0 : 2;
}
