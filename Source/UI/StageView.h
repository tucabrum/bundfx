#pragma once

#include "ChainView.h"
#include "TunerPanel.h"
#include "SceneBar.h"
#include "PickupBadge.h"

namespace timbre
{
//==============================================================================
/** Setlist: lista de musicas do show, cada uma com um preset e uma anotacao curta ("Capo 2").
    Fica em Documentos/BundFx/Setlists/<nome>.setlist (XML simples). */
struct Setlist
{
    struct Song { juce::String preset, note; };
    juce::String name;
    std::vector<Song> songs;

    static juce::File folder() { return PresetManager::getSetlistFolder(); }
    juce::File file() const { return folder().getChildFile (juce::File::createLegalFileName (name) + ".setlist"); }

    static juce::StringArray names()
    {
        juce::StringArray out;
        for (const auto& f : folder().findChildFiles (juce::File::findFiles, false, "*.setlist"))
            out.add (f.getFileNameWithoutExtension());
        out.sortNatural();
        return out;
    }

    static Setlist load (const juce::String& name)
    {
        Setlist s;
        s.name = name;
        if (auto xml = juce::XmlDocument::parse (s.file()))
            for (auto* e : xml->getChildWithTagNameIterator ("SONG"))
                s.songs.push_back ({ e->getStringAttribute ("preset"), e->getStringAttribute ("note") });
        return s;
    }

    bool save() const
    {
        if (name.isEmpty()) return false;
        juce::XmlElement root ("SETLIST");
        root.setAttribute ("name", name);
        for (const auto& song : songs)
        {
            auto* e = root.createNewChildElement ("SONG");
            e->setAttribute ("preset", song.preset);
            if (song.note.isNotEmpty()) e->setAttribute ("note", song.note);
        }
        folder().createDirectory();
        return root.writeTo (file());
    }
};

//==============================================================================
/** Editor de setlists: escolhe/cria/renomeia/apaga, adiciona presets como musicas,
    reordena e escreve a anotacao de cada musica. Salva a cada mudanca. */
class SetlistEditor : public juce::Component, private juce::ListBoxModel
{
public:
    SetlistEditor (juce::StringArray allPresets, const juce::String& startWith, std::function<void()> onChanged)
        : presets (std::move (allPresets)), changed (std::move (onChanged))
    {
        addAndMakeVisible (setlistBox);
        setlistBox.onChange = [this] { open (setlistBox.getText()); };
        for (auto* b : { &newButton, &renameButton, &deleteButton, &addButton, &upButton, &downButton, &removeButton })
            addAndMakeVisible (b);
        newButton.onClick = [this] { askName ("New setlist", {}, [this] (const juce::String& n) { current = { n, {} }; current.save(); refreshSetlists(); }); };
        renameButton.onClick = [this]
        {
            if (current.name.isEmpty()) return;
            askName ("Rename setlist", current.name, [this] (const juce::String& n)
            {
                current.file().deleteFile();
                current.name = n;
                current.save();
                refreshSetlists();
            });
        };
        deleteButton.onClick = [this]
        {
            if (current.name.isEmpty()) return;
            current.file().moveToTrash();
            current = {};
            refreshSetlists();
        };
        addButton.onClick = [this] { addSelected(); };
        upButton.onClick = [this] { move (-1); };
        downButton.onClick = [this] { move (1); };
        removeButton.onClick = [this]
        {
            const int row = songList.getSelectedRow();
            if (! juce::isPositiveAndBelow (row, (int) current.songs.size())) return;
            current.songs.erase (current.songs.begin() + row);
            commit();
            songList.selectRow (juce::jmin (row, (int) current.songs.size() - 1));
        };

        presetModel.owner = this;   // antes do setModel: a lista ja pergunta o numero de linhas
        presetList.setModel (&presetModel);
        songList.setModel (this);
        for (auto* l : { &presetList, &songList })
        {
            l->setColour (juce::ListBox::backgroundColourId, colours::well);
            l->setRowHeight (28);
            addAndMakeVisible (l);
        }
        presetList.setMultipleSelectionEnabled (true);

        note.setTextToShowWhenEmpty ("Note shown on stage (e.g. Capo 2, drop D)", colours::textFaint);
        note.onTextChange = [this]
        {
            const int row = songList.getSelectedRow();
            if (! juce::isPositiveAndBelow (row, (int) current.songs.size())) return;
            current.songs[(size_t) row].note = note.getText();
            current.save();
            songList.repaintRow (row);
            if (changed) changed();
        };
        addAndMakeVisible (note);

        refreshSetlists (startWith);
        setSize (780, 540);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::panel);
        g.setColour (colours::textFaint);
        g.setFont (fonts::caps (10.5f));
        g.drawText ("PRESETS", presetsTitle, juce::Justification::bottomLeft);
        g.drawText ("SONGS IN THIS SETLIST (IN SHOW ORDER)", songsTitle, juce::Justification::bottomLeft);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText ("Double-click a preset to add it. On stage, Left/Right (or a footswitch) step through the songs.",
                    hintArea, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (20, 14);
        auto top = b.removeFromTop (32);
        setlistBox.setBounds (top.removeFromLeft (280));
        top.removeFromLeft (10);
        newButton.setBounds (top.removeFromLeft (70)); top.removeFromLeft (6);
        renameButton.setBounds (top.removeFromLeft (80)); top.removeFromLeft (6);
        deleteButton.setBounds (top.removeFromLeft (70));
        hintArea = b.removeFromBottom (26);
        b.removeFromTop (12);

        auto left = b.removeFromLeft (290);
        presetsTitle = left.removeFromTop (20);
        left.removeFromTop (4);
        addButton.setBounds (left.removeFromBottom (32));
        left.removeFromBottom (8);
        presetList.setBounds (left);

        b.removeFromLeft (16);
        songsTitle = b.removeFromTop (20);
        b.removeFromTop (4);
        note.setBounds (b.removeFromBottom (30));
        b.removeFromBottom (8);
        auto buttons = b.removeFromBottom (32);
        upButton.setBounds (buttons.removeFromLeft (70)); buttons.removeFromLeft (6);
        downButton.setBounds (buttons.removeFromLeft (70)); buttons.removeFromLeft (6);
        removeButton.setBounds (buttons.removeFromLeft (80));
        b.removeFromBottom (8);
        songList.setBounds (b);
    }

    juce::String getCurrentName() const { return current.name; }

private:
    // ---- lista de musicas (modelo principal) ----
    int getNumRows() override { return (int) current.songs.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) current.songs.size())) return;
        const auto& song = current.songs[(size_t) row];
        if (selected) { g.setColour (juce::Colour (0xff2c3038)); g.fillRect (0, 0, w, h); }
        const bool missing = ! presets.contains (song.preset);
        g.setColour (colours::textFaint);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String (row + 1) + ".", 8, 0, 28, h, juce::Justification::centredRight);
        g.setColour (missing ? colours::record : colours::text);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (song.preset + (missing ? "  (preset not found)" : ""), 44, 0, w - 200, h, juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (song.note, w - 190, 0, 182, h, juce::Justification::centredRight);
    }
    void selectedRowsChanged (int row) override
    {
        const bool ok = juce::isPositiveAndBelow (row, (int) current.songs.size());
        note.setEnabled (ok);
        note.setText (ok ? current.songs[(size_t) row].note : juce::String(), juce::dontSendNotification);
    }

    // ---- lista de presets ----
    struct PresetModel : juce::ListBoxModel
    {
        SetlistEditor* owner = nullptr;
        int getNumRows() override { return owner != nullptr ? owner->presets.size() : 0; }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (selected) { g.setColour (juce::Colour (0xff2c3038)); g.fillRect (0, 0, w, h); }
            g.setColour (colours::text);
            g.setFont (juce::FontOptions (14.0f));
            g.drawText (owner->presets[row], 12, 0, w - 16, h, juce::Justification::centredLeft);
        }
        void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { owner->addSelected(); }
    };

    void addSelected()
    {
        if (current.name.isEmpty())
        {
            askName ("New setlist", "My show", [this] (const juce::String& n) { current = { n, {} }; current.save(); refreshSetlists(); addSelected(); });
            return;
        }
        const auto rows = presetList.getSelectedRows();
        for (int i = 0; i < rows.size(); ++i)
            current.songs.push_back ({ presets[rows[i]], {} });
        commit();
        songList.selectRow ((int) current.songs.size() - 1);
    }

    void move (int delta)
    {
        const int row = songList.getSelectedRow();
        const int to = row + delta;
        if (! juce::isPositiveAndBelow (row, (int) current.songs.size()) || ! juce::isPositiveAndBelow (to, (int) current.songs.size())) return;
        std::swap (current.songs[(size_t) row], current.songs[(size_t) to]);
        commit();
        songList.selectRow (to);
    }

    void commit()
    {
        current.save();
        songList.updateContent();
        songList.repaint();
        if (changed) changed();
    }

    void open (const juce::String& name)
    {
        current = name.isNotEmpty() ? Setlist::load (name) : Setlist {};
        songList.updateContent();
        songList.deselectAllRows();
        selectedRowsChanged (-1);
        songList.repaint();
        const bool has = current.name.isNotEmpty();
        renameButton.setEnabled (has);
        deleteButton.setEnabled (has);
    }

    void refreshSetlists (const juce::String& select = {})
    {
        const auto names = Setlist::names();
        setlistBox.clear (juce::dontSendNotification);
        setlistBox.addItemList (names, 1);
        setlistBox.setTextWhenNoChoicesAvailable ("No setlists yet - click New");
        setlistBox.setTextWhenNothingSelected (names.isEmpty() ? "No setlists yet - click New" : "Choose a setlist");
        const auto want = select.isNotEmpty() ? select : current.name;
        const int idx = names.indexOf (want);
        setlistBox.setSelectedItemIndex (idx >= 0 ? idx : 0, juce::dontSendNotification);
        open (names.isEmpty() ? juce::String() : setlistBox.getText());
        if (changed) changed();
    }

    void askName (const juce::String& title, const juce::String& initial, std::function<void (const juce::String&)> done)
    {
        auto* w = new juce::AlertWindow (title, "Name:", juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", initial);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SetlistEditor> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, done] (int result)
        {
            if (safe == nullptr || result != 1) return;
            const auto n = juce::File::createLegalFileName (w->getTextEditorContents ("name").trim());
            if (n.isNotEmpty()) done (n);
        }), true);
    }

    juce::StringArray presets;
    std::function<void()> changed;
    Setlist current;
    juce::ComboBox setlistBox;
    juce::TextButton newButton { "New" }, renameButton { "Rename" }, deleteButton { "Delete" },
                     addButton { "Add to setlist  >" }, upButton { "Up" }, downButton { "Down" }, removeButton { "Remove" };
    juce::ListBox presetList, songList;
    PresetModel presetModel;
    juce::TextEditor note;
    juce::Rectangle<int> presetsTitle, songsTitle, hintArea;
};

//==============================================================================
/** Modo palco: nome do preset bem grande, anterior/proximo, setlist com anotacoes, pedais grandes
    (liga/desliga os blocos mais usados ao vivo), looper e afinador. Pensado para ler de longe e
    clicar sem precisao. Teclas: Esquerda/Direita (ou PgUp/PgDn) trocam, 1-8 os pedais, F1-F4 as cenas,
    R/P o looper, T o afinador, F11 tela cheia, Esc sai. */
class StageView : public juce::Component, private juce::Timer
{
public:
    explicit StageView (GuitarProcessor& p) : processor (p), tuner (p), scenes (p, true)
    {
        addAndMakeVisible (scenes);
        scenes.onSelect = [this] (int i) { if (onScene) onScene (i); };
        scenes.onMidiLearn = [this] (int t) { if (onSceneMidiLearn) onSceneMidiLearn (t); };
        for (auto* b : { &exitButton, &fullButton, &editButton, &recButton, &playButton, &tunerButton })
        {
            addAndMakeVisible (b);
            b->setWantsKeyboardFocus (false);
        }
        setlistBox.setWantsKeyboardFocus (false);
        addAndMakeVisible (setlistBox);
        addChildComponent (tuner);
        tuner.onClose = [this] { setTunerVisible (false); };

        exitButton.onClick = [this] { if (onExit) onExit(); };
        fullButton.onClick = [this] { if (onFullScreen) onFullScreen(); };
        editButton.onClick = [this] { if (onEditSetlists) onEditSetlists(); };
        recButton.onClick = [this] { processor.looper.send (Looper::Command::recDub); };
        playButton.onClick = [this] { processor.looper.send (Looper::Command::playStop); };
        tunerButton.onClick = [this] { setTunerVisible (! tuner.isVisible()); };
        setlistBox.onChange = [this] { if (onSetlistChosen) onSetlistChosen (setlistBox.getSelectedId() <= 1 ? juce::String() : setlistBox.getText()); };
        exitButton.setTooltip ("Back to the editor (Esc)");
        fullButton.setTooltip ("Full screen on/off (F11)");
        setWantsKeyboardFocus (true);
    }

    std::function<void()> onExit, onFullScreen, onEditSetlists;
    std::function<void (int)> onStep;
    std::function<void (int)> onScene, onSceneMidiLearn;
    std::function<void (const juce::String&)> onSetlistChosen;

    /** Textos do centro: atual, anterior, proximo, posicao ("Song 3 of 12") e anotacao. */
    void setInfo (const juce::String& current, const juce::String& prev, const juce::String& next,
                  const juce::String& position, const juce::String& songNote)
    {
        currentName = current; prevName = prev; nextName = next; positionText = position; note = songNote;
        repaint();
    }

    /** Captador recomendado: icone maior e o nome embaixo do preset (nada quando nao ha). */
    void setPickup (const Pickup& p, const GuitarLayout* guitar)
    {
        Pickup shown = p;
        juce::String label = p.describe();
        if (guitar != nullptr && p.isSet())
        {
            const auto s = guitar->suggest (p);
            shown = s.sounds;
            label = s.text;
        }
        if (shown.toString() == pickup.toString() && label == pickupLabel) return;
        pickup = shown;
        pickupLabel = label;
        repaint();
    }

    void setSetlists (const juce::StringArray& names, const juce::String& active)
    {
        setlistBox.clear (juce::dontSendNotification);
        setlistBox.addItem ("All presets (no setlist)", 1);
        for (int i = 0; i < names.size(); ++i) setlistBox.addItem (names[i], i + 2);
        const int idx = names.indexOf (active);
        setlistBox.setSelectedId (idx >= 0 ? idx + 2 : 1, juce::dontSendNotification);
    }

    void setFullScreenState (bool on) { fullButton.setButtonText (on ? "Exit full screen" : "Full screen"); }
    void setTunerVisible (bool v) { tuner.setVisible (v); tunerButton.setToggleState (v, juce::dontSendNotification); repaint(); }
    bool isTunerVisible() const { return tuner.isVisible(); }

    void visibilityChanged() override
    {
        if (isVisible()) { refreshPedals(); startTimerHz (20); grabKeyboardFocus(); }
        else { stopTimer(); setTunerVisible (false); }
    }

    /** Pedais do palco: os blocos que o preset usa (ligados agora ou em alguma cena), na ordem da
        cadeia, ate 12 (teclas 1-9, 0, - e =). Com menos de 8 em uso, completa com os 8 de sempre
        (Pitch, Comp, Wah, Overdrive, Distortion, Mod, Delay, Reverb) para dar para ligar na hora. */
    static constexpr int kMaxPedals = 12;
    const std::vector<ModuleId>& pedals() const { return pedalList; }

    static std::vector<ModuleId> choosePedals (const GuitarProcessor& p)
    {
        static const ModuleId classic[] = { ModuleId::pitch, ModuleId::comp, ModuleId::wah, ModuleId::od, ModuleId::drive,
                                            ModuleId::mod, ModuleId::delay, ModuleId::reverb };
        std::vector<ModuleId> chosen;
        auto pick = [&chosen] (ModuleId m)
        {
            if (m == ModuleId::amp || m == ModuleId::cab || m == ModuleId::match) return;   // sempre ligados / nao sao pedal
            if (std::find (chosen.begin(), chosen.end(), m) == chosen.end() && (int) chosen.size() < kMaxPedals) chosen.push_back (m);
        };
        const auto order = p.getOrder();
        for (const auto m : order) if (p.isModuleUsed (m)) pick (m);
        for (const auto m : classic) if (chosen.size() < 8) pick (m);
        // na ordem da cadeia
        std::sort (chosen.begin(), chosen.end(), [&order] (ModuleId a, ModuleId b)
        {
            return std::find (order.begin(), order.end(), a) < std::find (order.begin(), order.end(), b);
        });
        return chosen;
    }

    /** Tecla do pedal i: 1-9, 0, -, = */
    static juce::juce_wchar pedalKey (int i) { return i < 9 ? (juce::juce_wchar) ('1' + i) : i == 9 ? '0' : i == 10 ? '-' : '='; }
    static int pedalForKey (juce::juce_wchar c)
    {
        for (int i = 0; i < kMaxPedals; ++i) if (pedalKey (i) == c) return i;
        return -1;
    }

    void refreshPedals()
    {
        auto next = choosePedals (processor);
        if (next != pedalList) { pedalList = std::move (next); hover = -1; repaint(); }
    }

    void togglePedal (int index)
    {
        if (! juce::isPositiveAndBelow (index, (int) pedals().size())) return;
        if (auto* param = processor.apvts.getParameter (bypassParamId (pedals()[(size_t) index])))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
            param->endChangeGesture();
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        juce::ColourGradient bg (juce::Colour (0xff1c1f24), bounds.getCentreX(), bounds.getHeight() * 0.3f,
                                 colours::bgEdge, bounds.getCentreX(), bounds.getBottom() * 1.1f, true);
        g.setGradientFill (bg);
        g.fillAll();

        // topo
        draw::logo (g, juce::Rectangle<float> (20.0f, 12.0f, 44.0f, 32.0f), 2.8f);
        g.setColour (colours::textFaint);
        g.setFont (fonts::caps (11.0f));
        g.drawText ("STAGE", juce::Rectangle<float> (74.0f, 18.0f, 80.0f, 22.0f), juce::Justification::centredLeft);

        if (tuner.isVisible()) return;

        // centro: preset atual enorme, anterior e proximo
        g.setColour (colours::textFaint);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (positionText, nameArea.withHeight (30.0f).translated (0.0f, -6.0f), juce::Justification::centredTop);

        g.setColour (colours::text);
        float size = juce::jmin (120.0f, nameArea.getHeight() * 0.62f);
        g.setFont (fonts::heading (size));
        while (size > 28.0f && juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), currentName) > nameArea.getWidth() - 40.0f)
            g.setFont (fonts::heading (size -= 4.0f));
        g.drawText (currentName.isEmpty() ? juce::String ("No preset") : currentName, nameArea, juce::Justification::centred);

        if (pickup.isSet())
        {
            // icone de 26 px + "BRIDGE HUMBUCKER", centrados
            const auto label = pickupLabel.toUpperCase();
            const juce::Font font (fonts::caps (14.0f));
            const float textW = juce::GlyphArrangement::getStringWidth (font, label);
            auto row = pickupArea.withSizeKeepingCentre (juce::jmin (pickupArea.getWidth(), 26.0f + 12.0f + textW), 26.0f);
            draw::pickup (g, row.removeFromLeft (26.0f), pickup, colours::textDim, colours::textFaint.withAlpha (0.6f));
            row.removeFromLeft (12.0f);
            g.setColour (colours::textDim);
            g.setFont (font);
            g.drawText (label, row, juce::Justification::centredLeft, true);
        }

        const auto harmony = harmonyText();
        if (harmony.isNotEmpty())
        {
            // Harmonist: tom e intervalo em uma pilula na cor do Pitch (apagada com o bloco desligado)
            const bool on = processor.apvts.getRawParameterValue (bypassParamId (ModuleId::pitch))->load() > 0.5f;
            const auto c = colours::forModule (ModuleId::pitch);
            const juce::Font font (fonts::caps (14.0f));
            const float textW = juce::GlyphArrangement::getStringWidth (font, harmony);
            auto pill = harmonyArea.withSizeKeepingCentre (juce::jmin (harmonyArea.getWidth(), textW + 44.0f), 28.0f);
            g.setColour (c.withAlpha (on ? 0.16f : 0.05f));
            g.fillRoundedRectangle (pill, 14.0f);
            g.setColour (c.withAlpha (on ? 0.7f : 0.25f));
            g.drawRoundedRectangle (pill.reduced (0.5f), 14.0f, 1.0f);
            auto inner = pill.reduced (14.0f, 0.0f);
            g.fillEllipse (inner.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 8.0f));
            inner.removeFromLeft (8.0f);
            g.setColour (on ? colours::text : colours::textFaint);
            g.setFont (font);
            g.drawText (harmony, inner, juce::Justification::centredLeft, true);
        }

        if (note.isNotEmpty())
        {
            g.setColour (juce::Colour (0xfff5a623));
            g.setFont (fonts::heading (26.0f));
            g.drawText (note, noteArea, juce::Justification::centred);
        }

        auto side = [&g] (juce::Rectangle<float> r, const juce::String& arrow, const juce::String& name, bool hot, bool left)
        {
            if (hot) { g.setColour (juce::Colours::white.withAlpha (0.04f)); g.fillRoundedRectangle (r, 16.0f); }
            g.setColour (hot ? colours::text : colours::textDim);
            g.setFont (fonts::heading (64.0f));
            g.drawText (arrow, r.withTrimmedBottom (r.getHeight() * 0.25f), juce::Justification::centred);
            g.setColour (colours::textFaint);
            g.setFont (juce::FontOptions (14.0f));
            g.drawFittedText (name, r.removeFromBottom (r.getHeight() * 0.32f).reduced (8.0f, 0.0f).toNearestInt(),
                              left ? juce::Justification::centredTop : juce::Justification::centredTop, 2);
        };
        side (prevArea, "<", prevName, hover == -2, true);
        side (nextArea, ">", nextName, hover == -3, false);

        // pedais
        for (size_t i = 0; i < pedals().size(); ++i)
            drawPedal (g, pedalRect ((int) i), pedals()[i], (int) i, hover == (int) i);

        // looper
        const auto st = processor.looper.getState();
        g.setColour (colours::textFaint);
        g.setFont (fonts::caps (11.0f));
        g.drawText ("LOOPER", looperTitle, juce::Justification::centredLeft);
        g.setColour (colours::well);
        g.fillRoundedRectangle (looperBar, 6.0f);
        const double len = processor.looper.getLengthSeconds();
        if (st == Looper::State::recording)
        {
            g.setColour (colours::record.withAlpha (0.6f));
            g.drawRoundedRectangle (looperBar.reduced (0.5f), 6.0f, 1.5f);
        }
        else if (len > 0.0)
        {
            const float frac = (float) juce::jlimit (0.0, 1.0, processor.looper.getPositionSeconds() / len);
            g.setColour (st == Looper::State::overdubbing ? juce::Colour (0xfff5a623) : colours::good);
            g.fillRoundedRectangle (looperBar.reduced (2.0f).withWidth ((looperBar.getWidth() - 4.0f) * frac), 4.0f);
        }
    }

    void resized() override
    {
        auto b = getLocalBounds();
        auto top = b.removeFromTop (58).reduced (20, 12);
        exitButton.setBounds (top.removeFromRight (110)); top.removeFromRight (8);
        fullButton.setBounds (top.removeFromRight (130)); top.removeFromRight (24);
        editButton.setBounds (top.removeFromRight (120)); top.removeFromRight (8);
        setlistBox.setBounds (top.removeFromRight (280));

        auto bottom = b.removeFromBottom (86).reduced (24, 16);
        tunerButton.setBounds (bottom.removeFromRight (130));
        bottom.removeFromRight (24);
        looperTitle = bottom.removeFromLeft (80).toFloat();
        recButton.setBounds (bottom.removeFromLeft (130)); bottom.removeFromLeft (10);
        playButton.setBounds (bottom.removeFromLeft (130)); bottom.removeFromLeft (18);
        looperBar = bottom.toFloat().withSizeKeepingCentre ((float) bottom.getWidth(), 16.0f);

        pedalArea = b.removeFromBottom (juce::jlimit (120, 190, b.getHeight() / 3)).reduced (24, 10).toFloat();
        scenes.setBounds (b.removeFromBottom (juce::jlimit (64, 96, b.getHeight() / 5)).reduced (24, 6));
        auto centre = b.reduced (24, 6).toFloat();
        prevArea = centre.removeFromLeft (juce::jmin (220.0f, centre.getWidth() * 0.18f));
        nextArea = centre.removeFromRight (prevArea.getWidth());
        noteArea = centre.removeFromBottom (44.0f);
        harmonyArea = centre.removeFromBottom (36.0f);
        pickupArea = centre.removeFromBottom (34.0f);
        nameArea = centre.withTrimmedTop (24.0f);
        tuner.setBounds (getLocalBounds().withTrimmedTop (58).withTrimmedBottom (86).reduced (60, 20));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (tuner.isVisible()) return;
        if (prevArea.contains (e.position)) { if (onStep) onStep (-1); return; }
        if (nextArea.contains (e.position)) { if (onStep) onStep (1); return; }
        for (int i = 0; i < (int) pedals().size(); ++i)
            if (pedalRect (i).contains (e.position)) { togglePedal (i); return; }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        int h = -1;
        if (! tuner.isVisible())
        {
            if (prevArea.contains (e.position)) h = -2;
            else if (nextArea.contains (e.position)) h = -3;
            for (int i = 0; i < (int) pedals().size(); ++i) if (pedalRect (i).contains (e.position)) h = i;
        }
        if (h != hover) { hover = h; repaint(); }
        setMouseCursor (h != -1 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { if (hover != -1) { hover = -1; repaint(); } }

private:
    juce::Rectangle<float> pedalRect (int i) const
    {
        const int n = (int) pedals().size();
        const float gap = 14.0f;
        const float w = (pedalArea.getWidth() - gap * (float) (n - 1)) / (float) n;
        return { pedalArea.getX() + (float) i * (w + gap), pedalArea.getY(), w, pedalArea.getHeight() };
    }

    void drawPedal (juce::Graphics& g, juce::Rectangle<float> r, ModuleId m, int index, bool hot)
    {
        const bool on = processor.apvts.getRawParameterValue (bypassParamId (m))->load() > 0.5f;
        const auto c = colours::forModule (m);
        draw::shadow (g, r, 16.0f, 10.0f, 6.0f, 0.8f);
        draw::raisedSurface (g, r, 16.0f, on ? c.withMultipliedBrightness (0.42f).withMultipliedSaturation (0.9f) : juce::Colour (0xff23262c),
                             on ? c.withMultipliedBrightness (0.25f) : juce::Colour (0xff1a1c20), on ? c.withAlpha (0.8f) : juce::Colour (0xff32363d));
        if (on)
        {
            for (int k = 3; k >= 1; --k)
            {
                g.setColour (c.withAlpha (0.07f * (float) (4 - k)));
                g.drawRoundedRectangle (r.expanded ((float) k * 2.0f), 16.0f + (float) k * 2.0f, 2.0f);
            }
        }
        if (hot) { g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (r, 16.0f); }

        auto inner = r.reduced (16.0f, 12.0f);
        auto head = inner.removeFromTop (22.0f);
        g.setColour (on ? colours::text.withAlpha (0.7f) : colours::textFaint);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (juce::String::charToString (pedalKey (index)), head, juce::Justification::centredLeft);
        if (on) draw::glowDot (g, { head.getRight() - 6.0f, head.getCentreY() }, 6.0f, c);
        else { g.setColour (juce::Colour (0xff3a3e46)); g.fillEllipse (head.getRight() - 12.0f, head.getCentreY() - 6.0f, 12.0f, 12.0f); }

        g.setColour (on ? colours::text : colours::textDim);
        const auto nameArea = inner.removeFromTop (inner.getHeight() * 0.55f);
        auto nameFont = juce::Font (fonts::heading (juce::jlimit (18.0f, 30.0f, r.getHeight() * 0.2f)));
        const float nameW = juce::GlyphArrangement::getStringWidth (nameFont, moduleName (m));
        if (nameW > nameArea.getWidth())
            nameFont = nameFont.withHeight (juce::jmax (13.0f, nameFont.getHeight() * nameArea.getWidth() / nameW));
        g.setFont (nameFont);
        g.drawText (moduleName (m), nameArea, juce::Justification::centredLeft);
        g.setColour (on ? colours::text.withAlpha (0.75f) : colours::textFaint);
        g.setFont (juce::FontOptions (14.0f));
        g.drawFittedText (on ? moduleSubtitle (processor, m) : juce::String ("Off"), inner.toNearestInt(), juce::Justification::topLeft, 2);
    }

public:
    /** "HARMONY  A MINOR  ·  3RD UP" quando o Pitch esta no Harmonist (vazio nos outros modos).
        Le os parametros ao vivo, entao acompanha a troca de cena e de preset. */
    juce::String harmonyText() const
    {
        auto v = [this] (const juce::String& id) { return processor.apvts.getRawParameterValue (id)->load(); };
        if ((int) v (ids::pitMode) != 3) return {};
        const int iv = juce::jlimit (0, PitchModule::intervalNames().size() - 1, (int) v (ids::pitInterval));
        const auto interval = PitchModule::intervalNames()[iv].replace (" (any key)", "").toUpperCase();
        if (PitchModule::intervalIgnoresKey (iv)) return "HARMONY  " + interval + juce::String::fromUTF8 ("  \xc2\xb7  ANY KEY");
        static const char* keys[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return juce::String ("HARMONY  ") + keys[juce::jlimit (0, 11, (int) v (ids::pitKey))]
             + (v (ids::pitScale) > 0.5f ? " MINOR" : " MAJOR") + juce::String::fromUTF8 ("  \xc2\xb7  ") + interval;
    }

private:

    static juce::String moduleName (ModuleId m)
    {
        switch (m)
        {
            case ModuleId::pitch: return "Pitch";   case ModuleId::comp: return "Comp";    case ModuleId::wah: return "Wah";
            case ModuleId::od: return "Overdrive";  case ModuleId::drive: return "Distortion";  case ModuleId::mod: return "Mod";      case ModuleId::delay: return "Delay";
            case ModuleId::reverb: return "Reverb"; case ModuleId::match: return "Match";
            case ModuleId::special: return "Special";
            case ModuleId::eq: return "EQ";         case ModuleId::eq2: return "EQ 2";     case ModuleId::mod2: return "Mod 2";
            case ModuleId::delay2: return "Delay 2"; default: break;
        }
        return {};
    }

    void timerCallback() override
    {
        if (++pedalTick % 10 == 0 || pedalList.empty()) refreshPedals();   // preset ou cena trocados
        const auto st = processor.looper.getState();
        const bool rec = st == Looper::State::recording || st == Looper::State::overdubbing;
        const bool playing = st == Looper::State::playing || st == Looper::State::overdubbing;
        recButton.setButtonText (st == Looper::State::empty ? "Rec" : (st == Looper::State::recording ? "Loop it" : "Dub"));
        recButton.setColour (juce::TextButton::buttonOnColourId, st == Looper::State::overdubbing ? juce::Colour (0xfff5a623) : colours::record);
        recButton.setToggleState (rec, juce::dontSendNotification);
        playButton.setButtonText (playing ? "Stop" : "Play");
        playButton.setColour (juce::TextButton::buttonOnColourId, colours::good);
        playButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff08120d));
        playButton.setToggleState (playing, juce::dontSendNotification);
        playButton.setEnabled (st != Looper::State::empty);
        repaint();   // pedais (MIDI/teclas podem ligar blocos) e barra do looper
    }

    GuitarProcessor& processor;
    TunerPanel tuner;
    juce::TextButton exitButton { "Exit stage" }, fullButton { "Full screen" }, editButton { "Edit setlists" },
                     recButton { "Rec" }, playButton { "Play" }, tunerButton { "Tuner" };
    SceneBar scenes;
    juce::ComboBox setlistBox;
    juce::String currentName, prevName, nextName, positionText, note;
    Pickup pickup;
    juce::String pickupLabel;
    juce::Rectangle<float> pickupArea, harmonyArea;
    juce::Rectangle<float> nameArea, noteArea, prevArea, nextArea, pedalArea, looperTitle, looperBar;
    std::vector<ModuleId> pedalList;
    int hover = -1, pedalTick = 0;
};
} // namespace timbre
