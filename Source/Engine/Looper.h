#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <array>
#include <vector>

namespace timbre
{
/** Looper estereo de ate 60 s, no fim da cadeia (grava o som ja processado).

    Botao Rec/Dub:  vazio -> grava | gravando -> fecha o loop e toca | tocando -> sobrepoe (overdub)
                    | sobrepondo -> volta a so tocar | parado -> toca e sobrepoe.
    Botao Play/Stop: gravando -> fecha o loop e toca | tocando ou sobrepondo -> para | parado -> toca do inicio.
    Undo desfaz a ultima camada de overdub (ou descarta a gravacao em andamento). Clear apaga tudo.

    Os comandos chegam da interface por uma fila sem trava e sao aplicados na thread de audio.
    O desfazer guarda so o trecho que a camada alterou, copiado enquanto a cabeca passa. */
class Looper
{
public:
    enum class State { empty = 0, recording, playing, overdubbing, stopped };
    enum class Command { recDub = 0, playStop, undo, clear };

    static constexpr double kMaxSeconds = 60.0;

    void prepare (double sr)
    {
        const auto size = (size_t) (kMaxSeconds * sr);
        if (size != loop[0].size())
        {
            for (auto* v : { &loop[0], &loop[1], &undoBuf[0], &undoBuf[1] }) v->assign (size, 0.0f);
            clearNow();
        }
        sampleRate = sr;
        fadeLen = (int) (0.003 * sr);
        levelSm.reset (sr, 0.05);
    }

    void send (Command c)
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (1, s1, n1, s2, n2);
        if (n1 > 0) commands[(size_t) s1] = c;
        else if (n2 > 0) commands[(size_t) s2] = c;
        fifo.finishedWrite (n1 + n2);
    }

    void setLevelDb (float db) { levelSm.setTargetValue (juce::Decibels::decibelsToGain (db)); }

    // estado para a interface
    State getState() const noexcept       { return state.load(); }
    double getLengthSeconds() const noexcept { return (double) length.load() / sampleRate; }
    double getPositionSeconds() const noexcept { return (double) playPos.load() / sampleRate; }
    double getRecordedSeconds() const noexcept { return state.load() == State::recording ? (double) length.load() / sampleRate : 0.0; }
    bool canUndo() const noexcept { return undoAvailable.load() || state.load() == State::recording; }

    /** Grava o que entra (L/R) conforme o estado e soma o loop tocando por cima. */
    void process (float* L, float* R, int n)
    {
        handleCommands();
        const auto st = state.load();
        if (st == State::empty || st == State::stopped) { for (int i = 0; i < n; ++i) levelSm.getNextValue(); return; }

        auto& a = loop[0];
        auto& b = loop[1];
        int pos = playPos.load(), len = length.load();

        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R != nullptr ? R[i] : inL;
            const float g = levelSm.getNextValue();

            if (st == State::recording)
            {
                a[(size_t) len] = inL; b[(size_t) len] = inR;
                if (++len >= (int) a.size()) { closeLoop (len); pos = 0; state = State::playing; break; }
                continue;
            }

            L[i] += a[(size_t) pos] * g;
            if (R != nullptr) R[i] += b[(size_t) pos] * g;

            if (st == State::overdubbing)
            {
                if (savedCount < len)
                {
                    undoBuf[0][(size_t) pos] = a[(size_t) pos];
                    undoBuf[1][(size_t) pos] = b[(size_t) pos];
                    ++savedCount;
                }
                a[(size_t) pos] += inL; b[(size_t) pos] += inR;
            }
            if (++pos >= len) pos = 0;
        }
        playPos = pos;
        if (state.load() == State::recording) length = len;
    }

private:
    void handleCommands()
    {
        int s1, n1, s2, n2;
        fifo.prepareToRead (fifo.getNumReady(), s1, n1, s2, n2);
        for (int k = 0; k < n1; ++k) apply (commands[(size_t) (s1 + k)]);
        for (int k = 0; k < n2; ++k) apply (commands[(size_t) (s2 + k)]);
        fifo.finishedRead (n1 + n2);
    }

    void apply (Command c)
    {
        const auto st = state.load();
        switch (c)
        {
            case Command::recDub:
                if (st == State::empty)            { length = 0; playPos = 0; state = State::recording; }
                else if (st == State::recording)   { closeLoop (length.load()); playPos = 0; state = State::playing; }
                else if (st == State::playing)     { startDub(); }
                else if (st == State::overdubbing) { state = State::playing; }
                else if (st == State::stopped)     { playPos = 0; startDub(); }
                break;
            case Command::playStop:
                if (st == State::recording)                                { closeLoop (length.load()); playPos = 0; state = State::playing; }
                else if (st == State::playing || st == State::overdubbing) { state = State::stopped; playPos = 0; }
                else if (st == State::stopped)                             { playPos = 0; state = State::playing; }
                break;
            case Command::undo:
                if (st == State::recording) { clearNow(); }
                else if (undoAvailable.load())
                {
                    // devolve o trecho que a ultima camada alterou (copiado durante o overdub)
                    const int len = length.load();
                    for (int k = 0; k < savedCount; ++k)
                    {
                        const auto p = (size_t) ((dubStart + k) % len);
                        loop[0][p] = undoBuf[0][p];
                        loop[1][p] = undoBuf[1][p];
                    }
                    undoAvailable = false;
                    savedCount = 0;
                    if (st == State::overdubbing) state = State::playing;
                }
                break;
            case Command::clear:
                clearNow();
                break;
        }
    }

    void startDub()
    {
        dubStart = playPos.load();
        savedCount = 0;
        undoAvailable = true;
        state = State::overdubbing;
    }

    /** Fecha o loop com fades curtos nas pontas, para a emenda nao estalar. */
    void closeLoop (int len)
    {
        len = std::max (len, 1);
        length = len;
        const int f = std::min (fadeLen, len / 2);
        for (int k = 0; k < f; ++k)
        {
            const float g = (float) k / (float) f;
            for (auto& ch : loop)
            {
                ch[(size_t) k] *= g;
                ch[(size_t) (len - 1 - k)] *= g;
            }
        }
        undoAvailable = false;
    }

    void clearNow()
    {
        state = State::empty;
        length = 0; playPos = 0; savedCount = 0;
        undoAvailable = false;
    }

    double sampleRate = 48000.0;
    int fadeLen = 144, dubStart = 0, savedCount = 0;
    std::array<std::vector<float>, 2> loop, undoBuf;
    std::atomic<State> state { State::empty };
    std::atomic<int> length { 0 }, playPos { 0 };
    std::atomic<bool> undoAvailable { false };
    juce::SmoothedValue<float> levelSm { 1.0f };

    juce::AbstractFifo fifo { 32 };
    std::array<Command, 32> commands {};
};
} // namespace timbre
