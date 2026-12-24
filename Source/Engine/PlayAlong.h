#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <memory>
#include <vector>

namespace timbre
{
/** "Tocar junto": toca uma musica (WAV/MP3/FLAC/...) junto com a guitarra.
    Velocidade de 50% a 125% sem mudar o tom (WSOLA: graos de ~46 ms emendados no ponto de
    maior semelhanca), volume proprio e loop A-B para treinar um trecho.
    O arquivo e lido inteiro para a memoria (convertido para a taxa do audio) numa thread
    separada; a thread de audio so le o buffer pronto.
    Na carga tambem: deteccao de andamento (BPM e onde cai o 1o tempo) e uma estimativa da
    guitarra da gravacao (o que esta aberto para os lados na faixa de 150 Hz-7 kHz), para abaixar.
    Tom: -6..+6 semitons, reamostrando a saida do WSOLA (a velocidade continua a escolhida). */
class PlayAlong
{
public:
    struct Track
    {
        juce::AudioBuffer<float> audio;   // 2 canais, ja na taxa do audio
        double sampleRate = 44100.0;
        juce::String name;
        std::vector<float> peaks;         // envelope para desenhar (0..1)
        float bpm = 0.0f;                 // 0 = nao detectado
        double firstBeat = 0.0;           // segundos
        float bpmConfidence = 0.0f;
        juce::AudioBuffer<float> guitar;  // estimativa da guitarra (vazio se a musica for longa demais)
        float guitarShare = 0.0f;         // energia da estimativa / energia da musica
    };

    //==============================================================================
    // Thread de mensagens / carregamento
    /** Le e converte o arquivo (pode levar ~1 s numa musica inteira). Nao chame na thread de audio. */
    static std::shared_ptr<Track> readFile (const juce::File& file, double targetRate, juce::String& error)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr) { error = "Unsupported or unreadable file: " + file.getFileName(); return {}; }
        const auto maxSamples = (juce::int64) (reader->sampleRate * 60.0 * 20.0);
        if (reader->lengthInSamples <= 0 || reader->lengthInSamples > maxSamples) { error = "The file is empty or longer than 20 minutes."; return {}; }

        const int len = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> raw (2, len);
        reader->read (&raw, 0, len, 0, true, reader->numChannels > 1);
        if (reader->numChannels == 1) raw.copyFrom (1, 0, raw, 0, 0, len);

        auto t = std::make_shared<Track>();
        t->sampleRate = targetRate;
        t->name = file.getFileNameWithoutExtension();
        const double ratio = reader->sampleRate / targetRate;
        if (std::abs (ratio - 1.0) < 1.0e-6)
            t->audio = std::move (raw);
        else
        {
            const int outLen = (int) std::floor ((double) len / ratio);
            t->audio.setSize (2, outLen);
            for (int c = 0; c < 2; ++c)
            {
                juce::LagrangeInterpolator interp;
                interp.process (ratio, raw.getReadPointer (c), t->audio.getWritePointer (c), outLen);
            }
        }

        constexpr int bins = 1200;
        t->peaks.assign (bins, 0.0f);
        const int total = t->audio.getNumSamples();
        float maxPeak = 1.0e-6f;
        for (int b = 0; b < bins; ++b)
        {
            const int s0 = (int) ((juce::int64) total * b / bins), s1 = (int) ((juce::int64) total * (b + 1) / bins);
            float m = 0.0f;
            for (int c = 0; c < 2; ++c) m = std::max (m, t->audio.getMagnitude (c, s0, juce::jmax (1, s1 - s0)));
            t->peaks[(size_t) b] = m;
            maxPeak = std::max (maxPeak, m);
        }
        for (auto& p : t->peaks) p /= maxPeak;

        analyseTempo (*t);
        if (t->audio.getNumSamples() <= (int) (targetRate * 60.0 * 10.0))
            estimateGuitar (*t);
        return t;
    }

    /** Andamento: fluxo espectral (inicio das notas) -> autocorrelacao entre 60 e 200 BPM, com
        preferencia suave por ~120 BPM para nao cair no dobro/metade; depois a fase das batidas. */
    static void analyseTempo (Track& t)
    {
        const double sr = t.sampleRate;
        constexpr int order = 10, N = 1 << order, hop = 512;
        const int len = t.audio.getNumSamples();
        const int frames = (len - N) / hop;
        if (frames < 400) return;   // menos de ~4 s

        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), buf ((size_t) N * 2), prev ((size_t) N / 2 + 1, 0.0f), env ((size_t) frames, 0.0f);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) N);
        const int maxBin = juce::jmin (N / 2, (int) (8000.0 * N / sr));
        const int lowBin = (int) (300.0 * N / sr);
        const float* L = t.audio.getReadPointer (0);
        const float* R = t.audio.getReadPointer (1);
        for (int f = 0; f < frames; ++f)
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            for (int i = 0; i < N; ++i) buf[(size_t) i] = 0.5f * (L[f * hop + i] + R[f * hop + i]) * win[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            // o grave (bumbo, corpo da caixa, baixo) marca a batida; o chimbal marca colcheias/semicolcheias.
            // Pesar mais o grave evita pegar o dobro do andamento ou o ritmo das sincopas.
            float flux = 0.0f;
            for (int k = 1; k <= maxBin; ++k)
            {
                const float m = std::log1p (100.0f * buf[(size_t) k] * (2.0f / N));   // magnitude normalizada (0 dBFS ~ 1)
                const float w = k <= lowBin ? 1.0f : 0.5f;
                flux += w * juce::jmax (0.0f, m - prev[(size_t) k]);
                prev[(size_t) k] = m;
            }
            env[(size_t) f] = flux;
        }
        // tira a media movel (~0,5 s) e fica so com os picos
        const double frameRate = sr / hop;
        const int avgW = (int) (0.5 * frameRate);
        std::vector<float> on ((size_t) frames, 0.0f);
        double run = 0.0;
        for (int f = 0; f < frames; ++f)
        {
            run += env[(size_t) f];
            if (f >= avgW) run -= env[(size_t) (f - avgW)];
            const float mean = (float) (run / juce::jmin (f + 1, avgW));
            on[(size_t) f] = juce::jmax (0.0f, env[(size_t) f] - mean);
        }

        const int minLag = (int) std::floor (frameRate * 60.0 / 200.0), maxLag = (int) std::ceil (frameRate * 60.0 / 60.0);
        std::vector<double> ac ((size_t) maxLag * 4 + 4, 0.0);
        for (int lag = 1; lag < (int) ac.size(); ++lag)
        {
            double sum = 0.0;
            for (int f = 0; f + lag < frames; ++f) sum += (double) on[(size_t) f] * on[(size_t) (f + lag)];
            ac[(size_t) lag] = sum / (double) (frames - lag);
        }
        double best = -1.0, sumScore = 0.0; int bestLag = 0, count = 0;
        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            const double bpm = 60.0 * frameRate / lag;
            const double oct = std::log2 (bpm / 120.0) / 0.7;
            // metrica: a batida certa tambem se repete em 2 batidas e no compasso (4); periodos de
            // sincopa (3 semicolcheias, por exemplo) nao. +-1 quadro de folga em cada multiplo.
            auto acNear = [&ac] (int l)
            {
                const int last = (int) ac.size() - 2;
                l = juce::jlimit (1, last, l);
                return juce::jmax (ac[(size_t) l - 1], ac[(size_t) l], ac[(size_t) l + 1]);
            };
            const double score = (acNear (lag) + acNear (lag * 2) + 0.5 * acNear (lag * 4)) * std::exp (-0.5 * oct * oct);
            sumScore += score; ++count;
            if (score > best) { best = score; bestLag = lag; }
        }
        if (bestLag <= 0 || best <= 0.0) return;
        // refinamento parabolico
        double lag = bestLag;
        {
            const double a = ac[(size_t) bestLag - 1], b = ac[(size_t) bestLag], c = ac[(size_t) bestLag + 1];
            const double den = a - 2.0 * b + c;
            if (std::abs (den) > 1e-12) lag += juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / den);
        }
        // fase: o deslocamento cujo pente de batidas pega mais inicios de nota
        double bestPhase = 0.0, bestSum = -1.0;
        for (double ph = 0.0; ph < lag; ph += 0.25)
        {
            double sum = 0.0;
            for (double x = ph; x < frames - 1; x += lag) sum += on[(size_t) std::lround (x)];
            if (sum > bestSum) { bestSum = sum; bestPhase = ph; }
        }
        // ajuste fino: media (pesada pela forca) de onde os picos reais caem perto de cada batida prevista
        {
            double sumOff = 0.0, sumW = 0.0;
            for (double x = bestPhase; x < frames - 4; x += lag)
            {
                const int c = (int) std::lround (x);
                int peak = c; float pv = -1.0f;
                for (int k = juce::jmax (1, c - 3); k <= juce::jmin (frames - 2, c + 3); ++k)
                    if (on[(size_t) k] > pv) { pv = on[(size_t) k]; peak = k; }
                if (pv <= 0.0f) continue;
                // posicao sub-quadro do pico (parabola)
                const double a = on[(size_t) peak - 1], b = on[(size_t) peak], cc = on[(size_t) peak + 1];
                const double den = a - 2.0 * b + cc;
                const double sub = std::abs (den) > 1e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - cc) / den) : 0.0;
                sumOff += pv * (peak + sub - x);
                sumW += pv;
            }
            if (sumW > 0.0) bestPhase += sumOff / sumW;
        }
        t.bpm = (float) (60.0 * frameRate / lag);
        t.firstBeat = (bestPhase * hop + N * 0.5) / sr;
        t.bpmConfidence = (float) (best / (sumScore / juce::jmax (1, count)));
    }

    /** Guitarra da gravacao: em mixagens de rock as guitarras costumam ficar abertas para os lados,
        e voz, baixo, bumbo e caixa no centro. Mascara por frequencia (STFT) que pega o que esta
        aberto (|pan| > ~0,3) na faixa da guitarra. Mixagem mono: sobra quase nada (e avisa). */
    static void estimateGuitar (Track& t)
    {
        const double sr = t.sampleRate;
        constexpr int order = 11, N = 1 << order, hop = N / 4;
        const int len = t.audio.getNumSamples();
        t.guitar.setSize (2, len);
        t.guitar.clear();
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), xl ((size_t) N * 2), xr ((size_t) N * 2), mask ((size_t) N / 2 + 1);
        for (int i = 0; i < N; ++i) win[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) N));
        const int lo = (int) (150.0 * N / sr), hi = (int) (7000.0 * N / sr);
        const float* L = t.audio.getReadPointer (0);
        const float* R = t.audio.getReadPointer (1);
        float* GL = t.guitar.getWritePointer (0);
        float* GR = t.guitar.getWritePointer (1);

        for (int start = -N + hop; start < len; start += hop)
        {
            std::fill (xl.begin(), xl.end(), 0.0f);
            std::fill (xr.begin(), xr.end(), 0.0f);
            for (int i = 0; i < N; ++i)
            {
                const int j = start + i;
                if (j < 0 || j >= len) continue;
                xl[(size_t) i] = L[j] * win[(size_t) i];
                xr[(size_t) i] = R[j] * win[(size_t) i];
            }
            fft.performRealOnlyForwardTransform (xl.data());
            fft.performRealOnlyForwardTransform (xr.data());
            for (int k = 0; k <= N / 2; ++k)
            {
                float m = 0.0f;
                if (k >= lo && k <= hi)
                {
                    const float ml = std::hypot (xl[(size_t) 2 * k], xl[(size_t) 2 * k + 1]);
                    const float mr = std::hypot (xr[(size_t) 2 * k], xr[(size_t) 2 * k + 1]);
                    const float pan = std::abs (mr - ml) / (ml + mr + 1e-9f);
                    const float x = juce::jlimit (0.0f, 1.0f, (pan - 0.3f) / 0.4f);
                    m = x * x * (3.0f - 2.0f * x);
                }
                mask[(size_t) k] = m;
            }
            for (int k = 0; k < N; ++k)
            {
                const float m = mask[(size_t) (k <= N / 2 ? k : N - k)];
                xl[(size_t) 2 * k] *= m; xl[(size_t) 2 * k + 1] *= m;
                xr[(size_t) 2 * k] *= m; xr[(size_t) 2 * k + 1] *= m;
            }
            fft.performRealOnlyInverseTransform (xl.data());
            fft.performRealOnlyInverseTransform (xr.data());
            for (int i = 0; i < N; ++i)
            {
                const int j = start + i;
                if (j < 0 || j >= len) continue;
                GL[j] += xl[(size_t) i] * win[(size_t) i] * 0.5f;
                GR[j] += xr[(size_t) i] * win[(size_t) i] * 0.5f;
            }
        }
        double eg = 0.0, ea = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < len; i += 4)
            {
                eg += (double) t.guitar.getSample (c, i) * t.guitar.getSample (c, i);
                ea += (double) t.audio.getSample (c, i) * t.audio.getSample (c, i);
            }
        t.guitarShare = ea > 0.0 ? (float) (eg / ea) : 0.0f;
    }

    void setTrack (std::shared_ptr<Track> t)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        track = std::move (t);
        trackBpm = track != nullptr ? track->bpm : 0.0f;
        trackFirstBeat = track != nullptr ? track->firstBeat : 0.0;
        resetPosition (0.0);
        playing = false;
        loopA = loopB = -1.0;
    }
    std::shared_ptr<Track> getTrack() const { const juce::SpinLock::ScopedLockType sl (lock); return track; }
    void clear() { setTrack ({}); }

    void setPlaying (bool p)
    {
        const bool start = p && ! playing.load() && getTrack() != nullptr;
        if (start && countInMode.load() > 0) countInRequest = true;
        playing = p && getTrack() != nullptr;
    }
    bool isPlaying() const { return playing.load(); }
    void setSpeed (float s) { speed = juce::jlimit (0.5f, 1.25f, s); }
    float getSpeed() const { return speed.load(); }
    void setVolumeDb (float db) { gainTarget = juce::Decibels::decibelsToGain (db, -60.0f); }
    /** Tom em semitons (-6..+6, aceita fracao para afinar com a gravacao). */
    void setPitchSemitones (float st) { pitchSemis = juce::jlimit (-6.0f, 6.0f, st); }
    float getPitchSemitones() const { return pitchSemis.load(); }
    /** Quanto da guitarra estimada sai da musica (0..1). */
    void setGuitarCut (float amount) { guitarCut = juce::jlimit (0.0f, 1.0f, amount); }
    float getGuitarCut() const { return guitarCut.load(); }
    /** Posicao exata (sem o "degrau" dos graos), para sincronizar a bateria. */
    double getPrecisePositionSeconds() const { return precisePosition.load(); }
    /** Andamento detectado da musica carregada (0 = nao detectado) e onde cai a 1a batida. */
    float getTrackBpm() const { return trackBpm.load(); }
    double getTrackFirstBeat() const { return trackFirstBeat.load(); }
    void setTrackBpm (float b) { trackBpm = b; }
    void seek (double seconds) { seekRequest = juce::jmax (0.0, seconds); }
    double getPositionSeconds() const { return position.load(); }
    double getLengthSeconds() const { auto t = getTrack(); return t != nullptr ? t->audio.getNumSamples() / t->sampleRate : 0.0; }
    void setLoop (double a, double b) { loopA = a; loopB = b; loopPasses = 0; }

    /** Contagem antes de tocar: um compasso (4 tempos) de clique no andamento da musica, ja com a
        velocidade (75 BPM se o andamento nao foi detectado), para dar tempo de por a mao na guitarra.
        0 = sem contagem, 1 = ao dar Play, 2 = tambem antes de cada volta do loop. */
    void setCountIn (int mode) { countInMode = juce::jlimit (0, 2, mode); }
    int getCountIn() const { return countInMode.load(); }
    /** 1..4 durante a contagem, 0 fora dela. */
    int getCountInBeat() const { return countInBeat.load(); }
    /** Voltas completas do loop desde o ultimo setLoop (o treino de velocidade usa). */
    int getLoopPasses() const { return loopPasses.load(); }
    double getLoopA() const { return loopA.load(); }
    double getLoopB() const { return loopB.load(); }

    //==============================================================================
    // Thread de audio
    void prepare (double sr)
    {
        sampleRate = sr;
        W = 2 * (int) std::lround (sr * 0.023);    // ~46 ms
        Hs = W / 2;
        tolerance = (int) (sr * 0.012);
        window.resize ((size_t) W);
        for (int i = 0; i < W; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) W);
        acc.assign ((size_t) (2 * W), 0.0f);
        accR.assign ((size_t) (2 * W), 0.0f);
        resetPosition (0.0);
    }

    /** Proxima amostra do WSOLA (antes da mudanca de tom). */
    void nextStretched (const Track& t, int total, float& l, float& r)
    {
        if (outPos >= Hs) makeGrain (t, total);
        l = acc[(size_t) outPos];
        r = accR[(size_t) outPos];
        ++outPos;
    }

    static float hermite (const float* h, juce::int64 i, float x) noexcept
    {
        const float y0 = h[(i - 1) & 7], y1 = h[i & 7], y2 = h[(i + 1) & 7], y3 = h[(i + 2) & 7];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * x + c2) * x + c1) * x + y1;
    }

    /** Soma a musica em outL/outR (n amostras). */
    void process (float* outL, float* outR, int n)
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked() || track == nullptr) return;
        const auto& audio = track->audio;
        const int total = audio.getNumSamples();

        if (const double s = seekRequest.exchange (-1.0); s >= 0.0) { countInResume = pendingCountInAt = -1.0; cancelCountIn(); resetPosition (s * track->sampleRate); }

        const bool on = playing.load();
        pitchRatio = std::pow (2.0, (double) pitchSemis.load() / 12.0);
        if (on && countInRequest.exchange (false)) startCountIn (-1.0);
        for (int i = 0; i < n; ++i)
        {
            if (countInLeft > 0)
            {
                if (! on) { cancelCountIn(); continue; }   // pausou no meio da contagem
                const float c = clickSample();
                outL[i] += c;
                if (outR != nullptr) outR[i] += c;
                if (--countInLeft == 0) cancelCountIn();
                continue;
            }
            gain += ((on ? gainTarget.load() : 0.0f) - gain) * 0.002f;
            if (gain < 1.0e-4f && ! on) { continue; }

            // reamostra a saida do WSOLA: le pitchRatio amostras por saida (tom), o WSOLA
            // compensa avancando speed/pitchRatio, entao a velocidade final continua "speed"
            const auto base = (juce::int64) std::floor (rsPos);
            while (produced <= base + 2)
            {
                float l, r;
                nextStretched (*track, total, l, r);
                histL[produced & 7] = l;
                histR[produced & 7] = r;
                ++produced;
            }
            const float frac = (float) (rsPos - (double) base);
            const float l = frac == 0.0f ? histL[base & 7] : hermite (histL, base, frac);
            const float r = frac == 0.0f ? histR[base & 7] : hermite (histR, base, frac);
            rsPos += pitchRatio;
            outL[i] += l * gain;
            if (outR != nullptr) outR[i] += r * gain;
        }
        position = juce::jlimit (0.0, (double) total, srcPos) / track->sampleRate;
        precisePosition = juce::jlimit (0.0, (double) total, grainTarget + (double) outPos * speed.load() / pitchRatio) / track->sampleRate;
    }

private:
    /** Comeca a contagem; resumeAt >= 0: depois dela a musica volta desse ponto (em amostras). */
    void startCountIn (double resumeAt)
    {
        const float bpm = trackBpm.load() > 0.0f ? trackBpm.load() * speed.load() : 75.0f;
        countInBeatLen = juce::jmax (1, (int) std::lround (60.0 / juce::jlimit (30.0, 300.0, (double) bpm) * sampleRate));
        countInLeft = 4 * countInBeatLen;
        countInPos = 0;
        countInResume = resumeAt;
        countInBeat = 1;
    }

    void cancelCountIn()
    {
        countInLeft = 0;
        countInBeat = 0;
        if (countInResume >= 0.0) { resetPosition (countInResume); countInResume = -1.0; }
    }

    /** Clique da contagem: 1o tempo mais agudo; ~40 ms, no volume da musica. */
    float clickSample()
    {
        const int beat = countInPos / countInBeatLen, t = countInPos % countInBeatLen;
        ++countInPos;
        countInBeat = juce::jmin (4, beat + 1);
        const double secs = t / sampleRate;
        if (secs > 0.04) return 0.0f;
        const double f = beat == 0 ? 1600.0 : 1100.0;
        return (float) (0.5 * gainTarget.load() * std::exp (-secs / 0.008) * std::sin (2.0 * juce::MathConstants<double>::pi * f * secs));
    }

    void resetPosition (double samplePos)
    {
        srcPos = samplePos;
        prevStart = (int) samplePos - Hs;
        std::fill (acc.begin(), acc.end(), 0.0f);
        std::fill (accR.begin(), accR.end(), 0.0f);
        outPos = Hs;   // forca um grao novo na proxima amostra
        position = samplePos / juce::jmax (1.0, sampleRate);
        precisePosition = position.load();
        grainTarget = samplePos;
        rsPos = 0.0;
        produced = 0;
        std::fill (std::begin (histL), std::end (histL), 0.0f);
        std::fill (std::begin (histR), std::end (histR), 0.0f);
    }

    /** Gera o proximo grao: escolhe o inicio perto de srcPos que melhor continua o grao anterior. */
    void makeGrain (const Track& t, int total)
    {
        const auto& audio = t.audio;
        if (pendingCountInAt >= 0.0)
        {
            // o fim do loop ja saiu (com a queda suave do ultimo grao): agora a contagem; depois, do ponto A
            startCountIn (pendingCountInAt);
            pendingCountInAt = -1.0;
            std::fill (acc.begin(), acc.end(), 0.0f);
            std::fill (accR.begin(), accR.end(), 0.0f);
            outPos = 0;
            return;
        }
        // desloca o acumulador: as primeiras Hs amostras ja sairam
        std::copy (acc.begin() + Hs, acc.end(), acc.begin());
        std::fill (acc.end() - Hs, acc.end(), 0.0f);
        std::copy (accR.begin() + Hs, accR.end(), accR.begin());
        std::fill (accR.end() - Hs, accR.end(), 0.0f);
        outPos = 0;

        // loop A-B e fim da musica
        const double a = loopA.load() * sampleRate, b = loopB.load() * sampleRate;
        bool wrap = a >= 0.0 && b > a + Hs && srcPos >= b;
        if (srcPos >= total - W)
        {
            if (a >= 0.0 && b > a) wrap = true;
            else { srcPos = 0.0; playing = false; }
        }
        if (wrap)
        {
            ++loopPasses;
            if (countInMode.load() == 2)
            {
                // nao poe grao novo: o que sobrou no acumulador e a metade que cai do ultimo grao
                pendingCountInAt = a;
                return;
            }
            srcPos = a;
        }

        const int target = (int) srcPos;
        const int natural = prevStart + Hs;
        int best = target;
        if (natural != target && natural >= 0 && natural + W < total)
        {
            // semelhanca entre o inicio do candidato e a continuacao natural do grao anterior
            const float* L = audio.getReadPointer (0);
            const float* R = audio.getReadPointer (1);
            double bestScore = -2.0;
            const int len = Hs, step = 4;
            for (int cand = juce::jmax (0, target - tolerance); cand <= juce::jmin (total - W - 1, target + tolerance); cand += 2)
            {
                double c = 0.0, e = 0.0;
                for (int j = 0; j < len; j += step)
                {
                    const float x = L[cand + j] + R[cand + j], y = L[natural + j] + R[natural + j];
                    c += (double) x * y; e += (double) x * x;
                }
                const double score = c / std::sqrt (e + 1.0e-9);
                if (score > bestScore) { bestScore = score; best = cand; }
            }
        }
        else if (natural == target) best = natural;
        best = juce::jlimit (0, juce::jmax (0, total - W - 1), best);

        const float* L = audio.getReadPointer (0);
        const float* R = audio.getReadPointer (1);
        const float cut = t.guitar.getNumSamples() == total ? guitarCut.load() : 0.0f;
        if (cut > 0.0f)
        {
            const float* GL = t.guitar.getReadPointer (0);
            const float* GR = t.guitar.getReadPointer (1);
            for (int j = 0; j < W; ++j)
            {
                acc[(size_t) j]  += (L[best + j] - cut * GL[best + j]) * window[(size_t) j];
                accR[(size_t) j] += (R[best + j] - cut * GR[best + j]) * window[(size_t) j];
            }
        }
        else
        {
            for (int j = 0; j < W; ++j)
            {
                acc[(size_t) j]  += L[best + j] * window[(size_t) j];
                accR[(size_t) j] += R[best + j] * window[(size_t) j];
            }
        }
        prevStart = best;
        grainTarget = srcPos;
        srcPos += (double) Hs * (double) speed.load() / pitchRatio;
    }

    mutable juce::SpinLock lock;
    std::shared_ptr<Track> track;
    std::atomic<bool> playing { false };
    std::atomic<float> speed { 1.0f }, gainTarget { 0.7f }, pitchSemis { 0.0f }, guitarCut { 0.0f }, trackBpm { 0.0f };
    std::atomic<double> trackFirstBeat { 0.0 };
    std::atomic<double> loopA { -1.0 }, loopB { -1.0 }, seekRequest { -1.0 }, position { 0.0 }, precisePosition { 0.0 };
    std::atomic<int> countInMode { 0 }, countInBeat { 0 }, loopPasses { 0 };
    std::atomic<bool> countInRequest { false };
    // contagem (thread de audio)
    int countInLeft = 0, countInPos = 0, countInBeatLen = 1;
    double countInResume = -1.0, pendingCountInAt = -1.0;

    double sampleRate = 44100.0, srcPos = 0.0;
    int W = 2048, Hs = 1024, tolerance = 512, prevStart = 0, outPos = 0;
    float gain = 0.0f;
    std::vector<float> window, acc, accR;
    // reamostragem do tom
    double pitchRatio = 1.0, rsPos = 0.0, grainTarget = 0.0;
    juce::int64 produced = 0;
    float histL[8] {}, histR[8] {};
};
} // namespace timbre
