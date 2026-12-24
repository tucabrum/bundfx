#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include <array>
#include <atomic>

namespace timbre
{
/** Controle por MIDI: cada CC (0-127, qualquer canal) pode comandar um parametro (knob, liga/desliga
    de bloco) ou uma acao (proximo preset, looper...). "MIDI learn": escolhe o alvo e mexe no
    controle/pedal; o primeiro CC que chegar fica ligado a ele.

    Thread de audio: handle() le a tabela (atomicos) e muda parametros na hora. Acoes que mexem
    na interface (trocar preset, abrir o modo palco) viram bits em pendingActions, lidos pela tela.
    O mapa e global (vale para todos os presets) e fica em Documentos/BundFx/midi-map.xml. */
class MidiMap
{
public:
    enum class Action { nextPreset = 0, prevPreset, looperRecDub, looperPlayStop, looperUndo, tuner, stage, metronome, playAlong,
                        scene1, scene2, scene3, scene4, nextScene, count };
    static constexpr int kActionBase = 10000;

    static juce::String actionName (Action a)
    {
        switch (a)
        {
            case Action::nextPreset:     return "Next preset";
            case Action::prevPreset:     return "Previous preset";
            case Action::looperRecDub:   return "Looper Rec / Dub";
            case Action::looperPlayStop: return "Looper Play / Stop";
            case Action::looperUndo:     return "Looper Undo";
            case Action::tuner:          return "Tuner on/off";
            case Action::stage:          return "Stage mode on/off";
            case Action::metronome:      return "Metronome start/stop";
            case Action::playAlong:      return "Play-along play/pause";
            case Action::scene1:         return "Scene 1";
            case Action::scene2:         return "Scene 2";
            case Action::scene3:         return "Scene 3";
            case Action::scene4:         return "Scene 4";
            case Action::nextScene:      return "Next scene";
            default: break;
        }
        return {};
    }
    static juce::String actionKey (Action a)
    {
        const char* keys[] = { "nextPreset", "prevPreset", "looperRecDub", "looperPlayStop", "looperUndo", "tuner", "stage", "metronome", "playAlong",
                               "scene1", "scene2", "scene3", "scene4", "nextScene" };
        return keys[(int) a];
    }

    explicit MidiMap (juce::AudioProcessor& p) : processor (p)
    {
        for (auto& t : ccTarget) t = -1;
        lastOnSample.fill (-1'000'000'000);
    }

    //==============================================================================
    // Thread de audio
    void handle (const juce::MidiBuffer& midi, double sampleRate, juce::int64 blockStartSample)
    {
        for (const auto meta : midi)
        {
            const auto msg = meta.getMessage();
            if (msg.isController())
                handleCc (msg.getControllerNumber(), msg.getControllerValue(), sampleRate, blockStartSample + meta.samplePosition);
            else if (msg.isProgramChange())
            {
                pendingProgram = msg.getProgramChangeNumber();
                ++messageCount;
            }
        }
    }

    //==============================================================================
    // Thread de mensagens
    /** Proximo CC recebido sera ligado a este alvo (indice de parametro, ou kActionBase + acao). */
    void startLearn (int target) { learnTarget = target; }
    void cancelLearn() { learnTarget = -1; }
    int  getLearnTarget() const { return learnTarget.load(); }

    static int actionTarget (Action a) { return kActionBase + (int) a; }
    int paramTarget (const juce::String& paramId) const
    {
        const auto& params = processor.getParameters();
        for (int i = 0; i < params.size(); ++i)
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (params[i]))
                if (r->getParameterID() == paramId) return i;
        return -1;
    }

    /** CC ligado ao alvo, ou -1. */
    int ccFor (int target) const
    {
        if (target < 0) return -1;
        for (int cc = 0; cc < 128; ++cc)
            if (ccTarget[(size_t) cc].load() == target) return cc;
        return -1;
    }
    void clearTarget (int target)
    {
        for (auto& t : ccTarget) if (t.load() == target) t = -1;
        changed = true;
    }
    void clearAll() { for (auto& t : ccTarget) t = -1; changed = true; }

    juce::String targetName (int target) const
    {
        if (target >= kActionBase) return actionName ((Action) (target - kActionBase));
        const auto& params = processor.getParameters();
        if (juce::isPositiveAndBelow (target, params.size()))
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (params[target]))
            {
                const auto id = r->getParameterID();
                if (id.endsWith ("_on") && blockNameForParamId (id).isNotEmpty()) return blockNameForParamId (id) + " on/off";
                return r->getName (64);
            }
        return "?";
    }

    /** Lista (cc, alvo) para mostrar na tela. */
    std::vector<std::pair<int, int>> mappings() const
    {
        std::vector<std::pair<int, int>> out;
        for (int cc = 0; cc < 128; ++cc)
            if (const int t = ccTarget[(size_t) cc].load(); t >= 0) out.push_back ({ cc, t });
        return out;
    }

    uint32_t takePendingActions() { return pendingActions.exchange (0); }
    int takePendingProgram() { return pendingProgram.exchange (-1); }
    bool takeChanged() { return changed.exchange (false); }
    int lastCcReceived() const { return lastCc.load(); }
    int lastValueReceived() const { return lastValue.load(); }
    /** Conta mensagens recebidas (a tela pisca um indicador quando muda). */
    int getMessageCount() const { return messageCount.load(); }

    void save (const juce::File& f) const
    {
        juce::XmlElement root ("MIDIMAP");
        const auto& params = processor.getParameters();
        for (const auto& [cc, t] : mappings())
        {
            juce::String target;
            if (t >= kActionBase) target = "action:" + actionKey ((Action) (t - kActionBase));
            else if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (params[t])) target = "param:" + r->getParameterID();
            if (target.isEmpty()) continue;
            auto* e = root.createNewChildElement ("CC");
            e->setAttribute ("number", cc);
            e->setAttribute ("target", target);
        }
        f.getParentDirectory().createDirectory();
        root.writeTo (f);
    }

    void load (const juce::File& f)
    {
        for (auto& t : ccTarget) t = -1;
        auto xml = juce::XmlDocument::parse (f);
        if (xml == nullptr) return;
        for (auto* e : xml->getChildWithTagNameIterator ("CC"))
        {
            const int cc = e->getIntAttribute ("number", -1);
            const auto target = e->getStringAttribute ("target");
            if (! juce::isPositiveAndBelow (cc, 128)) continue;
            int t = -1;
            if (target.startsWith ("param:")) t = paramTarget (target.fromFirstOccurrenceOf (":", false, false));
            else if (target.startsWith ("action:"))
                for (int a = 0; a < (int) Action::count; ++a)
                    if (actionKey ((Action) a) == target.fromFirstOccurrenceOf (":", false, false)) t = actionTarget ((Action) a);
            ccTarget[(size_t) cc] = t;
        }
    }

private:
    void handleCc (int cc, int value, double sampleRate, juce::int64 samplePos)
    {
        if (! juce::isPositiveAndBelow (cc, 128)) return;
        lastCc = cc;
        lastValue = value;
        ++messageCount;
        const bool high = value >= 64;

        if (const int learn = learnTarget.load(); learn >= 0)
        {
            for (auto& t : ccTarget) if (t.load() == learn) t = -1;
            ccTarget[(size_t) cc] = learn;
            learnTarget = -1;
            changed = true;
            wasHigh[(size_t) cc] = high;
            if (high) lastOnSample[(size_t) cc] = samplePos;
            return;   // o movimento que ensinou nao aciona nada
        }

        const int t = ccTarget[(size_t) cc].load();
        if (t < 0) return;

        if (t >= kActionBase)
        {
            // pedal: aciona ao pisar (borda de subida)
            if (high && ! wasHigh[(size_t) cc]) pendingActions |= (1u << (t - kActionBase));
            wasHigh[(size_t) cc] = high;
            return;
        }

        const auto& params = processor.getParameters();
        if (! juce::isPositiveAndBelow (t, params.size())) return;
        auto* param = params[t];

        if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        {
            // Liga/desliga: pedal momentaneo manda 127 ao pisar e 0 ao soltar (alterna so no 127).
            // Pedal com trava manda 127 numa pisada e 0 na outra: um 0 que chega muito depois do
            // ultimo 127 (> 1 s) tambem conta como pisada.
            bool toggle = false;
            if (high) { toggle = ! wasHigh[(size_t) cc] || samplePos - lastOnSample[(size_t) cc] > (juce::int64) sampleRate; lastOnSample[(size_t) cc] = samplePos; }
            else if (wasHigh[(size_t) cc] && samplePos - lastOnSample[(size_t) cc] > (juce::int64) sampleRate) toggle = true;
            wasHigh[(size_t) cc] = high;
            if (toggle) param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
            return;
        }
        param->setValueNotifyingHost ((float) value / 127.0f);
    }

    juce::AudioProcessor& processor;
    std::array<std::atomic<int>, 128> ccTarget;
    std::array<bool, 128> wasHigh {};
    std::array<juce::int64, 128> lastOnSample {};
    std::atomic<int> learnTarget { -1 }, lastCc { -1 }, lastValue { 0 }, pendingProgram { -1 }, messageCount { 0 };
    std::atomic<uint32_t> pendingActions { 0 };
    std::atomic<bool> changed { false };
};
} // namespace timbre
