#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"

namespace timbre
{
/** Janela de MIDI: entradas MIDI (no app), ultima mensagem recebida, acoes (pedais) com Learn,
    e a lista de knobs/blocos ligados a controles. */
class MidiPanel : public juce::Component, private juce::Timer
{
public:
    /** deviceManager nulo no plugin (a DAW cuida das entradas MIDI). */
    MidiPanel (GuitarProcessor& p, juce::AudioDeviceManager* dm, juce::PropertiesFile& s, std::function<void()> onMapChanged)
        : processor (p), deviceManager (dm), settings (s), mapChanged (std::move (onMapChanged))
    {
        pcToggle.setButtonText ("Program Change selects presets (PC 1 = first preset, or first song on stage)");
        pcToggle.setToggleState (settings.getBoolValue ("midiProgramChange", false), juce::dontSendNotification);
        pcToggle.onClick = [this] { settings.setValue ("midiProgramChange", pcToggle.getToggleState()); };
        pcToggle.setColour (juce::ToggleButton::textColourId, colours::textDim);
        addAndMakeVisible (pcToggle);

        clearAll.onClick = [this] { processor.midiMap.clearAll(); };
        addAndMakeVisible (clearAll);

        for (int a = 0; a < (int) MidiMap::Action::count; ++a)
        {
            auto row = std::make_unique<Row>();
            row->target = MidiMap::actionTarget ((MidiMap::Action) a);
            row->name = MidiMap::actionName ((MidiMap::Action) a);
            setupRow (*row);
            actionRows.push_back (std::move (row));
        }

        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&paramList, false);
        viewport.setScrollBarsShown (true, false);

        rebuild();
        startTimerHz (15);
        setSize (640, 640);
    }

    ~MidiPanel() override { processor.midiMap.cancelLearn(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::panel);
        auto section = [&g] (juce::Rectangle<int> r, const juce::String& text)
        {
            g.setColour (colours::textFaint);
            g.setFont (fonts::caps (10.5f));
            g.drawText (text, r, juce::Justification::bottomLeft);
        };
        section (inputsTitle, "MIDI INPUTS");
        section (actionsTitle, "FOOTSWITCH ACTIONS");
        section (paramsTitle, "KNOBS AND BLOCKS");

        g.setFont (juce::FontOptions (13.0f));
        if (deviceManager == nullptr)
        {
            g.setColour (colours::textDim);
            g.drawText ("In the plugin, route MIDI to the BundFx track in your DAW.", inputsArea, juce::Justification::topLeft);
        }
        else if (inputToggles.isEmpty())
        {
            g.setColour (colours::textDim);
            g.drawFittedText ("No MIDI device found. Connect a MIDI controller or footswitch (USB) - it shows up here.",
                              inputsArea, juce::Justification::topLeft, 2);
        }

        // ultima mensagem
        g.setColour (colours::textDim);
        g.setFont (juce::FontOptions (13.0f));
        const int cc = processor.midiMap.lastCcReceived();
        const auto last = cc >= 0 ? "Last received: CC " + juce::String (cc) + " = " + juce::String (processor.midiMap.lastValueReceived())
                                  : juce::String ("Last received: nothing yet");
        g.drawText (last, lastArea.withTrimmedLeft (18), juce::Justification::centredLeft);
        const bool blink = juce::Time::getMillisecondCounter() - lastBlinkMs < 180;
        if (blink) draw::glowDot (g, { (float) lastArea.getX() + 6.0f, (float) lastArea.getCentreY() }, 4.0f, colours::good);
        else { g.setColour (juce::Colour (0xff2a2e35)); g.fillEllipse ((float) lastArea.getX() + 2.0f, (float) lastArea.getCentreY() - 4.0f, 8.0f, 8.0f); }

        if (paramList.getNumChildComponents() == 0)
        {
            g.setColour (colours::textFaint);
            g.drawFittedText ("Nothing assigned yet. Right-click any knob, or a block in the chain, and choose \"MIDI learn\".",
                              viewport.getBounds().reduced (4, 6), juce::Justification::topLeft, 2);
        }
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (20, 14);
        inputsTitle = b.removeFromTop (20);
        b.removeFromTop (4);
        const int inputsH = deviceManager == nullptr ? 22 : juce::jmax (22, inputToggles.size() * 26);
        inputsArea = b.removeFromTop (inputsH);
        auto ia = inputsArea;
        for (auto* t : inputToggles) t->setBounds (ia.removeFromTop (26));
        b.removeFromTop (6);
        lastArea = b.removeFromTop (22);
        pcToggle.setBounds (b.removeFromTop (26));

        b.removeFromTop (10);
        actionsTitle = b.removeFromTop (20);
        b.removeFromTop (4);
        // acoes em duas colunas
        const int colW = (b.getWidth() - 16) / 2;
        const int rows = ((int) actionRows.size() + 1) / 2;
        auto grid = b.removeFromTop (rows * 32);
        for (size_t i = 0; i < actionRows.size(); ++i)
        {
            const int col = (int) i / rows, row = (int) i % rows;
            layoutRow (*actionRows[i], { grid.getX() + col * (colW + 16), grid.getY() + row * 32, colW, 28 });
        }

        b.removeFromTop (10);
        auto titleRow = b.removeFromTop (24);
        clearAll.setBounds (titleRow.removeFromRight (90));
        paramsTitle = titleRow;
        b.removeFromTop (6);
        viewport.setBounds (b);
        paramList.setSize (b.getWidth() - 10, juce::jmax (10, (int) paramRows.size() * 32));
        for (size_t i = 0; i < paramRows.size(); ++i)
            layoutRow (*paramRows[i], { 0, (int) i * 32, paramList.getWidth(), 28 });
    }

private:
    struct Row
    {
        int target = -1;
        juce::String name;
        juce::Label nameLabel, ccLabel;
        juce::TextButton learn { "Learn" }, clear { "Clear" };
    };

    void setupRow (Row& r)
    {
        r.nameLabel.setText (r.name, juce::dontSendNotification);
        r.nameLabel.setColour (juce::Label::textColourId, colours::text);
        r.nameLabel.setFont (juce::FontOptions (13.5f));
        r.ccLabel.setColour (juce::Label::textColourId, colours::neutral);
        r.ccLabel.setFont (juce::FontOptions (13.0f));
        r.ccLabel.setJustificationType (juce::Justification::centred);
        r.learn.setClickingTogglesState (false);
        r.learn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xfff5a623));
        r.learn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1a1206));
        const int t = r.target;
        r.learn.onClick = [this, t]
        {
            if (processor.midiMap.getLearnTarget() == t) processor.midiMap.cancelLearn();
            else processor.midiMap.startLearn (t);
            refreshRows();
        };
        // a lista e refeita pelo timer (nao apaga o botao dentro do proprio clique)
        r.clear.onClick = [this, t] { processor.midiMap.clearTarget (t); };
        const bool isAction = t >= MidiMap::kActionBase;
        auto& parent = isAction ? static_cast<juce::Component&> (*this) : static_cast<juce::Component&> (paramList);
        for (juce::Component* c : { (juce::Component*) &r.nameLabel, (juce::Component*) &r.ccLabel, (juce::Component*) &r.learn, (juce::Component*) &r.clear })
            parent.addAndMakeVisible (c);
    }

    static void layoutRow (Row& r, juce::Rectangle<int> b)
    {
        r.clear.setBounds (b.removeFromRight (56));
        b.removeFromRight (6);
        r.learn.setBounds (b.removeFromRight (64));
        b.removeFromRight (6);
        r.ccLabel.setBounds (b.removeFromRight (62));
        r.nameLabel.setBounds (b);
    }

    void refreshRows()
    {
        const int learning = processor.midiMap.getLearnTarget();
        auto update = [&] (Row& r)
        {
            const int cc = processor.midiMap.ccFor (r.target);
            r.ccLabel.setText (cc >= 0 ? "CC " + juce::String (cc) : juce::String ("-"), juce::dontSendNotification);
            const bool isLearning = learning == r.target;
            r.learn.setToggleState (isLearning, juce::dontSendNotification);
            r.learn.setButtonText (isLearning ? "Move..." : "Learn");
            r.clear.setEnabled (cc >= 0);
        };
        for (auto& r : actionRows) update (*r);
        for (auto& r : paramRows) update (*r);
    }

    /** Recria a lista de knobs/blocos mapeados e as entradas MIDI. */
    void rebuild()
    {
        paramRows.clear();
        for (const auto& [cc, t] : processor.midiMap.mappings())
        {
            if (t >= MidiMap::kActionBase) continue;
            auto row = std::make_unique<Row>();
            row->target = t;
            row->name = processor.midiMap.targetName (t);
            setupRow (*row);
            paramRows.push_back (std::move (row));
        }
        lastMappings = processor.midiMap.mappings();

        if (deviceManager != nullptr)
        {
            const auto devices = juce::MidiInput::getAvailableDevices();
            juce::StringArray ids;
            for (const auto& d : devices) ids.add (d.identifier);
            if (ids != deviceIds)
            {
                deviceIds = ids;
                inputToggles.clear();
                for (const auto& d : devices)
                {
                    auto* t = inputToggles.add (new juce::ToggleButton (d.name));
                    t->setColour (juce::ToggleButton::textColourId, colours::text);
                    t->setToggleState (deviceManager->isMidiInputDeviceEnabled (d.identifier), juce::dontSendNotification);
                    const auto id = d.identifier;
                    t->onClick = [this, t, id]
                    {
                        deviceManager->setMidiInputDeviceEnabled (id, t->getToggleState());
                        // lembra quais o usuario desligou (as novas entram ligadas)
                        auto off = juce::StringArray::fromTokens (settings.getValue ("midiDisabled"), "\n", "");
                        off.removeString (id);
                        if (! t->getToggleState()) off.add (id);
                        settings.setValue ("midiDisabled", off.joinIntoString ("\n"));
                    };
                    addAndMakeVisible (t);
                }
            }
        }
        refreshRows();
        resized();
        repaint();
    }

    void timerCallback() override
    {
        if (processor.midiMap.mappings() != lastMappings) { if (mapChanged) mapChanged(); rebuild(); }
        else refreshRows();
        const int count = processor.midiMap.getMessageCount();
        if (count != lastCount) { lastCount = count; lastBlinkMs = juce::Time::getMillisecondCounter(); }
        if (deviceManager != nullptr && ++deviceTick % 30 == 0)
        {
            juce::StringArray ids;
            for (const auto& d : juce::MidiInput::getAvailableDevices()) ids.add (d.identifier);
            if (ids != deviceIds) rebuild();
        }
        repaint (lastArea.expanded (4));
    }

    GuitarProcessor& processor;
    juce::AudioDeviceManager* deviceManager;
    juce::PropertiesFile& settings;
    std::function<void()> mapChanged;

    juce::ToggleButton pcToggle;
    juce::TextButton clearAll { "Clear all" };
    juce::OwnedArray<juce::ToggleButton> inputToggles;
    juce::StringArray deviceIds;
    std::vector<std::unique_ptr<Row>> actionRows, paramRows;
    juce::Component paramList;
    juce::Viewport viewport;
    juce::Rectangle<int> inputsTitle, inputsArea, lastArea, actionsTitle, paramsTitle;
    std::vector<std::pair<int, int>> lastMappings;
    int lastCount = 0, deviceTick = 0;
    juce::uint32 lastBlinkMs = 0;
};
} // namespace timbre
