#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"
#include "../Engine/MidiMap.h"

namespace timbre
{
/** Os 4 botoes de cena. Clique troca; clique direito: renomear, copiar a cena atual para esta,
    esvaziar, MIDI learn. Usado no editor (compacto, no cabecalho da cadeia) e no palco (grande). */
class SceneBar : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    SceneBar (GuitarProcessor& p, bool largeStyle) : processor (p), large (largeStyle)
    {
        startTimerHz (10);
        setRepaintsOnMouseActivity (true);
        if (! large) setTooltip (juce::String ("Scenes: up to 4 versions of this preset (blocks on/off and knobs), switched without a gap. "
                                                         "F1-F4 or a MIDI footswitch. Right-click a scene for more."));
    }

    std::function<void (int)> onSelect;
    std::function<void (int)> onMidiLearn;   // alvo MIDI (acao "Scene N")
    std::function<void (const juce::String&)> onMessage;

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        if (! large)
        {
            g.setColour (colours::textFaint);
            g.setFont (fonts::caps (10.5f));
            g.drawText ("SCENES", r.removeFromLeft (58.0f), juce::Justification::centredLeft);
        }
        const int cur = processor.getCurrentScene();
        const auto mouse = getMouseXYRelative().toFloat();
        const bool over = isMouseOver();
        for (int i = 0; i < GuitarProcessor::kNumScenes; ++i)
        {
            const auto s = slot (i);
            const bool active = i == cur;
            const bool used = processor.isSceneUsed (i) || active;
            const bool hot = over && s.contains (mouse);
            const float radius = large ? 12.0f : 7.0f;

            g.setColour (active ? colours::scene.withAlpha (large ? 0.32f : 0.26f)
                                : juce::Colour (hot ? 0xff2b2f36 : 0xff202328));
            g.fillRoundedRectangle (s, radius);
            g.setColour (active ? colours::scene : juce::Colour (hot ? 0xff4a4f58 : 0xff32363d));
            g.drawRoundedRectangle (s.reduced (0.5f), radius, active ? 1.6f : 1.0f);

            auto inner = s.reduced (large ? 16.0f : 9.0f, 0.0f);
            // numero da cena (e a tecla F1-F4)
            g.setFont (fonts::heading (large ? 15.0f : 11.5f));
            g.setColour (active ? colours::scene : colours::textFaint);
            const auto numArea = large ? inner.removeFromTop (s.getHeight() * 0.42f).withTrimmedTop (8.0f) : inner.removeFromLeft (14.0f);
            g.drawText (juce::String (i + 1), numArea, large ? juce::Justification::bottomLeft : juce::Justification::centredLeft);

            g.setColour (active ? colours::text : (used ? colours::textDim : colours::textFaint.withAlpha (0.7f)));
            g.setFont (large ? juce::Font (fonts::heading (24.0f)) : juce::Font (juce::FontOptions (12.5f)));
            const auto name = used ? processor.getSceneName (i) : juce::String ("empty");
            g.drawFittedText (name, (large ? inner.withTrimmedBottom (10.0f) : inner).toNearestInt(),
                              large ? juce::Justification::topLeft : juce::Justification::centredLeft, 1, 0.8f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < GuitarProcessor::kNumScenes; ++i)
            if (slot (i).contains (e.position))
            {
                if (e.mods.isPopupMenu()) showMenu (i);
                else if (onSelect) onSelect (i);
                return;
            }
    }

private:
    juce::Rectangle<float> slot (int i) const
    {
        auto r = getLocalBounds().toFloat();
        if (! large) r.removeFromLeft (58.0f);
        const float gap = large ? 14.0f : 6.0f;
        const float w = (r.getWidth() - gap * (float) (GuitarProcessor::kNumScenes - 1)) / (float) GuitarProcessor::kNumScenes;
        return { r.getX() + (float) i * (w + gap), r.getY(), w, r.getHeight() };
    }

    void showMenu (int i)
    {
        const int cur = processor.getCurrentScene();
        juce::PopupMenu m;
        m.addSectionHeader ("Scene " + juce::String (i + 1) + (processor.isSceneUsed (i) ? ": " + processor.getSceneName (i) : juce::String()));
        m.addItem (1, "Rename...");
        m.addItem (2, "Copy the current scene here", i != cur);
        m.addItem (3, "Clear (becomes a copy next time)", i != cur && processor.isSceneUsed (i));
        m.addSeparator();
        m.addItem (4, "MIDI learn: footswitch for this scene");
        juce::Component::SafePointer<SceneBar> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (slot (i).toNearestInt())),
                         [safe, i] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& proc = safe->processor;
            if (r == 1) safe->rename (i);
            if (r == 2) { proc.copyCurrentSceneTo (i); if (safe->onMessage) safe->onMessage ("Copied to scene " + juce::String (i + 1)); }
            if (r == 3) proc.clearScene (i);
            if (r == 4 && safe->onMidiLearn) safe->onMidiLearn (MidiMap::actionTarget ((MidiMap::Action) ((int) MidiMap::Action::scene1 + i)));
            safe->repaint();
        });
    }

    void rename (int i)
    {
        auto* w = new juce::AlertWindow ("Rename scene", "Name for scene " + juce::String (i + 1) + " (e.g. Rhythm, Solo, Clean):",
                                         juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", processor.isSceneUsed (i) ? processor.getSceneName (i) : juce::String());
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SceneBar> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, i] (int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->processor.setSceneName (i, w->getTextEditorContents ("name").substring (0, 24));
            safe->repaint();
        }), true);
    }

    void timerCallback() override
    {
        // muda por MIDI, desfazer, troca de preset...: so redesenha quando algo mudou
        juce::String sig (processor.getCurrentScene());
        for (int i = 0; i < GuitarProcessor::kNumScenes; ++i)
            sig << "|" << (processor.isSceneUsed (i) ? processor.getSceneName (i) : juce::String ("-"));
        if (sig != lastSig) { lastSig = sig; repaint(); }
    }

    GuitarProcessor& processor;
    bool large;
    juce::String lastSig;
};

} // namespace timbre
