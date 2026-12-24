#pragma once

#include "LooperStrip.h"

namespace timbre
{
//==============================================================================
/** Botao pequeno "In rec": decide se a musica/bateria entra na gravacao. */
inline void styleSmallToggle (juce::ToggleButton& t, const juce::String& tip)
{
    t.setWantsKeyboardFocus (false);
    t.setTooltip (tip);
    t.setColour (juce::ToggleButton::textColourId, colours::textDim);
}

/** Slider horizontal fino com o mesmo visual do volume do looper. */
inline void styleStripSlider (juce::Slider& s, double lo, double hi, double step, double value, juce::Colour c)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    s.setRange (lo, hi, step);
    s.setValue (value, juce::dontSendNotification);
    s.setDoubleClickReturnValue (true, value);
    s.setColour (juce::Slider::trackColourId, c);
    s.setWantsKeyboardFocus (false);
}

//==============================================================================
/** Ferramentas do Play along (janelinha do botao "Tools"): tom, abaixar a guitarra e andamento. */
class PlayAlongTools : public juce::Component, private juce::Timer
{
public:
    PlayAlongTools (GuitarProcessor& p, juce::PropertiesFile& s) : processor (p), settings (s)
    {
        styleStripSlider (key, -6.0, 6.0, 0.5, processor.playAlong.getPitchSemitones(), juce::Colour (0xff9b8cff));
        key.setDoubleClickReturnValue (true, 0.0);
        key.onValueChange = [this] { processor.playAlong.setPitchSemitones ((float) key.getValue()); repaint(); };
        addAndMakeVisible (key);

        styleStripSlider (cut, 0.0, 100.0, 1.0, processor.playAlong.getGuitarCut() * 100.0, colours::record);
        cut.setDoubleClickReturnValue (true, 0.0);
        cut.onValueChange = [this]
        {
            processor.playAlong.setGuitarCut ((float) cut.getValue() / 100.0f);
            settings.setValue ("playAlongGuitarCut", cut.getValue());
            repaint();
        };
        addAndMakeVisible (cut);

        for (auto* b : { &half, &twice })
        {
            addAndMakeVisible (b);
            b->setWantsKeyboardFocus (false);
        }
        half.setTooltip ("Detected tempo is double the real one: halve it");
        twice.setTooltip ("Detected tempo is half the real one: double it");
        half.onClick = [this] { scaleBpm (0.5f); };
        twice.onClick = [this] { scaleBpm (2.0f); };

        follow.setButtonText ("Drums follow the song");
        follow.setToggleState (processor.drumSync.load(), juce::dontSendNotification);
        follow.setColour (juce::ToggleButton::textColourId, colours::textDim);
        follow.setTooltip ("The Drums tab plays at the song's tempo (with the speed you chose), in time with it, and starts/stops with the song.");
        follow.onClick = [this] { processor.drumSync = follow.getToggleState(); settings.setValue ("drumSync", follow.getToggleState()); };
        addAndMakeVisible (follow);

        setSize (380, 252);
        startTimerHz (4);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (16, 12);
        auto label = [&g] (juce::Rectangle<int> area, const juce::String& title, const juce::String& value)
        {
            g.setFont (fonts::caps (10.5f));
            g.setColour (colours::textFaint);
            g.drawText (title, area, juce::Justification::centredLeft);
            g.setFont (fonts::heading (14.0f));
            g.setColour (colours::text);
            g.drawText (value, area, juce::Justification::centredRight);
        };
        const float st = (float) key.getValue();
        label (r.removeFromTop (20), "KEY", st == 0.0f ? juce::String ("Original") : (st > 0 ? "+" : "") + juce::String (st, st == std::floor (st) ? 0 : 1) + " st");
        r.removeFromTop (30 + 14);
        auto track = processor.playAlong.getTrack();
        label (r.removeFromTop (20), "GUITAR CUT", cut.getValue() < 0.5 ? juce::String ("Off") : "-" + juce::String (juce::roundToInt (cut.getValue())) + "%");
        r.removeFromTop (30);
        g.setFont (juce::FontOptions (11.5f));
        g.setColour (colours::textFaint);
        juce::String info = "Open a song first.";
        if (track != nullptr)
            info = track->guitar.getNumSamples() == 0 ? juce::String ("Song too long for guitar cut (max 10 min).")
                 : track->guitarShare < 0.03f ? juce::String ("This mix is mostly centered: little guitar to remove.")
                 : juce::String ("Removes sounds panned to the sides (150 Hz-7 kHz): ~") + juce::String (juce::roundToInt (track->guitarShare * 100.0f)) + "% of this mix.";
        g.drawText (info, r.removeFromTop (16), juce::Justification::centredLeft);
        r.removeFromTop (14);
        const float bpm = processor.playAlong.getTrackBpm();
        label (r.removeFromTop (20), "TEMPO", bpm > 0.0f ? juce::String (bpm, 1) + " BPM" : juce::String ("-"));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 12);
        r.removeFromTop (24);
        key.setBounds (r.removeFromTop (26));
        r.removeFromTop (14 + 24);
        cut.setBounds (r.removeFromTop (26));
        r.removeFromTop (16 + 14 + 24);
        auto row = r.removeFromTop (28);
        half.setBounds (row.removeFromLeft (40));
        row.removeFromLeft (6);
        twice.setBounds (row.removeFromLeft (40));
        row.removeFromLeft (12);
        follow.setBounds (row);
    }

private:
    void scaleBpm (float k)
    {
        const float bpm = processor.playAlong.getTrackBpm();
        if (bpm <= 0.0f) return;
        processor.playAlong.setTrackBpm (juce::jlimit (30.0f, 300.0f, bpm * k));
        repaint();
    }

    void timerCallback() override
    {
        auto track = processor.playAlong.getTrack();
        const bool has = track != nullptr;
        cut.setEnabled (has && track->guitar.getNumSamples() > 0);
        half.setEnabled (has && processor.playAlong.getTrackBpm() > 0.0f);
        twice.setEnabled (half.isEnabled());
        repaint();
    }

    GuitarProcessor& processor;
    juce::PropertiesFile& settings;
    juce::Slider key, cut;
    juce::TextButton half { "1/2" }, twice { "x2" };
    juce::ToggleButton follow;
};

//==============================================================================
/** Treino de solo (janelinha do botao "Trainer"): contagem antes de tocar e speed trainer
    (a velocidade sobe sozinha a cada N voltas do loop, ate o alvo). Tudo fica nas preferencias. */
class PracticeTrainer : public juce::Component
{
public:
    std::function<void()> onChange;

    PracticeTrainer (juce::PropertiesFile& s) : settings (s)
    {
        countIn.addItem ("Off", 1);
        countIn.addItem ("Before playing", 2);
        countIn.addItem ("Before every loop pass", 3);
        countIn.setSelectedId (settings.getIntValue ("countInMode", 0) + 1, juce::dontSendNotification);
        countIn.setWantsKeyboardFocus (false);
        countIn.setTooltip ("One bar of clicks at the song's tempo (with your speed) before the song starts, to get your hands ready.");
        countIn.onChange = [this] { settings.setValue ("countInMode", countIn.getSelectedId() - 1); changed(); };
        addAndMakeVisible (countIn);

        enable.setButtonText ("Speed trainer: start slow, speed up as you go");
        enable.setColour (juce::ToggleButton::textColourId, colours::text);
        enable.setToggleState (settings.getBoolValue ("trainerOn", false), juce::dontSendNotification);
        enable.setWantsKeyboardFocus (false);
        enable.setTooltip ("Works while a loop is on: the loop starts at Start speed and goes up by Step every few passes, until Up to.");
        enable.onClick = [this] { settings.setValue ("trainerOn", enable.getToggleState()); changed(); };
        addAndMakeVisible (enable);

        auto setup = [this] (juce::Slider& sl, const char* key, double lo, double hi, double step, double def)
        {
            styleStripSlider (sl, lo, hi, step, settings.getDoubleValue (key, def), juce::Colour (0xff9b8cff));
            sl.setDoubleClickReturnValue (true, def);
            sl.onValueChange = [this, &sl, key]
            {
                settings.setValue (key, sl.getValue());
                if (&sl == &from && to.getValue() < from.getValue()) to.setValue (from.getValue());
                if (&sl == &to && from.getValue() > to.getValue()) from.setValue (to.getValue());
                changed();
            };
            addAndMakeVisible (sl);
        };
        setup (from, "trainerFrom", 50.0, 100.0, 5.0, 70.0);
        setup (step, "trainerStep", 1.0, 10.0, 1.0, 5.0);
        setup (every, "trainerEvery", 1.0, 8.0, 1.0, 2.0);
        setup (to, "trainerTo", 55.0, 125.0, 5.0, 100.0);
        for (auto* sl : { &from, &step, &every, &to }) sl->setEnabled (enable.getToggleState());
        setSize (380, 330);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (16, 12);
        float alpha = 1.0f;
        auto label = [&g, &alpha] (juce::Rectangle<int> area, const juce::String& title, const juce::String& value)
        {
            g.setFont (fonts::caps (10.5f));
            g.setColour (colours::textFaint.withMultipliedAlpha (alpha));
            g.drawText (title, area, juce::Justification::centredLeft);
            g.setFont (fonts::heading (14.0f));
            g.setColour (colours::text.withMultipliedAlpha (alpha));
            g.drawText (value, area, juce::Justification::centredRight);
        };
        label (r.removeFromTop (20), "COUNT-IN", {});
        r.removeFromTop (30 + 16 + 28 + 8);
        alpha = enable.getToggleState() ? 1.0f : 0.45f;
        auto pct = [] (const juce::Slider& sl) { return juce::String (juce::roundToInt (sl.getValue())) + "%"; };
        label (r.removeFromTop (20), "START AT", pct (from));          r.removeFromTop (30);
        label (r.removeFromTop (20), "STEP", "+" + pct (step));        r.removeFromTop (30);
        const int n = juce::roundToInt (every.getValue());
        label (r.removeFromTop (20), "EVERY", juce::String (n) + (n == 1 ? " pass" : " passes"));  r.removeFromTop (30);
        label (r.removeFromTop (20), "UP TO", pct (to));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 12);
        countIn.setBounds (r.removeFromTop (20).removeFromRight (200).withHeight (26).translated (0, -3));
        r.removeFromTop (30 + 16);
        enable.setBounds (r.removeFromTop (28));
        r.removeFromTop (8);
        for (auto* sl : { &from, &step, &every, &to })
        {
            r.removeFromTop (20);
            sl->setBounds (r.removeFromTop (26));
            r.removeFromTop (4);
        }
    }

private:
    void changed()
    {
        for (auto* sl : { &from, &step, &every, &to }) sl->setEnabled (enable.getToggleState());
        repaint();
        if (onChange) onChange();
    }

    juce::PropertiesFile& settings;
    juce::ComboBox countIn;
    juce::ToggleButton enable;
    juce::Slider from, step, every, to;
};

//==============================================================================
/** Tocar junto: abre uma musica, toca com velocidade ajustavel (sem mudar o tom) e loop A-B.
    Na onda: clique = pular para o ponto; arrastar = marcar o trecho do loop; duplo clique = tirar o loop. */
class PlayAlongStrip : public juce::Component, private juce::Timer
{
public:
    PlayAlongStrip (GuitarProcessor& p, juce::PropertiesFile& s) : processor (p), settings (s)
    {
        for (auto* b : { &openButton, &playButton, &loopButton, &sectionsButton, &trainerButton, &toolsButton })
        {
            addAndMakeVisible (b);
            b->setWantsKeyboardFocus (false);
        }
        loopButton.setConnectedEdges (juce::Button::ConnectedOnRight);
        sectionsButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
        sectionsButton.setTooltip ("Saved sections of this song (e.g. Solo, Bridge): pick one to loop it, or save the marked loop");
        sectionsButton.onClick = [this] { showSectionsMenu(); };
        trainerButton.setTooltip ("Solo practice: count-in before playing and a speed trainer that speeds the loop up as you go");
        trainerButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff9b8cff));
        trainerButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0e0b1a));
        trainerButton.onClick = [this]
        {
            auto t = std::make_unique<PracticeTrainer> (settings);
            juce::Component::SafePointer<PlayAlongStrip> safe (this);
            t->onChange = [safe] { if (safe != nullptr) safe->loadTrainerSettings (true); };
            juce::CallOutBox::launchAsynchronously (std::move (t), trainerButton.getScreenBounds(), nullptr);
        };
        openButton.setTooltip ("Open a song (WAV, MP3, FLAC, OGG, AIFF). You can also drag a file onto the window.");
        playButton.setTooltip ("Play / pause the song");
        loopButton.setTooltip ("Loop the marked section. Drag on the waveform to mark it; double-click the waveform to clear it.");
        openButton.onClick = [this] { chooseFile(); };
        playButton.onClick = [this] { processor.playAlong.setPlaying (! processor.playAlong.isPlaying()); refresh(); };
        loopButton.setClickingTogglesState (true);
        loopButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3fb6e0));
        loopButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff08121a));
        loopButton.onClick = [this] { applyLoop(); };
        toolsButton.setTooltip ("Key change, guitar cut and tempo (drums can follow the song)");
        toolsButton.onClick = [this]
        {
            auto tools = std::make_unique<PlayAlongTools> (processor, settings);
            juce::CallOutBox::launchAsynchronously (std::move (tools), toolsButton.getScreenBounds(), nullptr);
        };
        processor.playAlong.setGuitarCut ((float) settings.getDoubleValue ("playAlongGuitarCut", 0.0) / 100.0f);
        processor.drumSync = settings.getBoolValue ("drumSync", false);

        styleStripSlider (speed, 50.0, 125.0, 5.0, settings.getDoubleValue ("playAlongSpeed", 100.0), juce::Colour (0xff9b8cff));
        speed.setDoubleClickReturnValue (true, 100.0);
        speed.onValueChange = [this]
        {
            processor.playAlong.setSpeed ((float) speed.getValue() / 100.0f);
            settings.setValue ("playAlongSpeed", speed.getValue());
            repaint();
        };
        styleStripSlider (volume, -40.0, 0.0, 0.5, settings.getDoubleValue ("playAlongVolume", -6.0), colours::good);
        volume.setDoubleClickReturnValue (true, -6.0);
        volume.onValueChange = [this]
        {
            processor.playAlong.setVolumeDb ((float) volume.getValue());
            settings.setValue ("playAlongVolume", volume.getValue());
            repaint();
        };
        addAndMakeVisible (speed);
        addAndMakeVisible (volume);
        processor.playAlong.setSpeed ((float) speed.getValue() / 100.0f);
        processor.playAlong.setVolumeDb ((float) volume.getValue());

        styleSmallToggle (inRec, "Include the song in recordings (Record button). Off = only your guitar is recorded.");
        inRec.setToggleState (settings.getBoolValue ("playAlongInRec", true), juce::dontSendNotification);
        inRec.onClick = [this] { processor.playAlongInRecording = inRec.getToggleState(); settings.setValue ("playAlongInRec", inRec.getToggleState()); };
        processor.playAlongInRecording = inRec.getToggleState();
        addAndMakeVisible (inRec);
        loadTrainerSettings (false);

        startTimerHz (20);
        refresh();
    }

    /** Carrega a musica numa thread separada (pode levar ~1 s). */
    void loadFile (const juce::File& f, double resumeAt = 0.0)
    {
        if (! f.existsAsFile()) return;
        loading = true;
        loadError.clear();
        pendingName = f.getFileNameWithoutExtension();
        file = f;
        repaint();
        const double rate = processor.getCurrentSampleRate();
        juce::Component::SafePointer<PlayAlongStrip> safe (this);
        juce::Thread::launch ([safe, f, rate, resumeAt]
        {
            juce::String error;
            auto track = PlayAlong::readFile (f, rate, error);
            juce::MessageManager::callAsync ([safe, track, error, resumeAt]
            {
                if (safe == nullptr) return;
                safe->loading = false;
                safe->loadError = error;
                if (track != nullptr)
                {
                    safe->processor.playAlong.setTrack (track);
                    if (resumeAt <= 0.0) safe->processor.playAlong.setPitchSemitones (0.0f);   // musica nova: tom original
                    if (resumeAt > 0.0) safe->processor.playAlong.seek (resumeAt);
                    safe->loopButton.setToggleState (false, juce::dontSendNotification);
                    safe->selA = safe->selB = -1.0;
                }
                safe->refresh();
                safe->repaint();
            });
        });
    }

    static bool isAudioFile (const juce::String& path)
    {
        return juce::File (path).hasFileExtension ("wav;mp3;flac;ogg;aif;aiff");
    }

    void paint (juce::Graphics& g) override
    {
        // onda
        g.setColour (colours::well);
        g.fillRoundedRectangle (waveArea, 6.0f);
        auto track = processor.playAlong.getTrack();
        auto inner = waveArea.reduced (6.0f, 4.0f);

        if (loading || track == nullptr)
        {
            g.setColour (loadError.isNotEmpty() ? colours::record : colours::textFaint);
            g.setFont (juce::FontOptions (12.0f));
            const auto msg = loading ? "Loading \"" + pendingName + "\"..."
                                     : (loadError.isNotEmpty() ? loadError : juce::String ("Open a song (or drag it here) and play along. Speed changes keep the pitch."));
            g.drawText (msg, waveArea.reduced (12.0f, 0.0f), juce::Justification::centredLeft);
        }
        else
        {
            const double len = processor.playAlong.getLengthSeconds();
            const auto& peaks = track->peaks;
            const double a = processor.playAlong.getLoopA(), b = processor.playAlong.getLoopB();
            auto xFor = [&] (double secs) { return inner.getX() + (float) (secs / len) * inner.getWidth(); };

            // trecho marcado
            const double sa = dragging ? juce::jmin (selA, selB) : selA, sb = dragging ? juce::jmax (selA, selB) : selB;
            if (sa >= 0.0 && sb > sa)
            {
                const bool active = a >= 0.0 && b > a;
                g.setColour (juce::Colour (0xff3fb6e0).withAlpha (active ? 0.22f : 0.10f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (sa), waveArea.getY() + 1.0f, xFor (sb), waveArea.getBottom() - 1.0f));
                g.setColour (juce::Colour (0xff3fb6e0).withAlpha (active ? 0.9f : 0.45f));
                g.fillRect (xFor (sa) - 0.5f, waveArea.getY() + 1.0f, 1.5f, waveArea.getHeight() - 2.0f);
                g.fillRect (xFor (sb) - 1.0f, waveArea.getY() + 1.0f, 1.5f, waveArea.getHeight() - 2.0f);
            }

            const double pos = processor.playAlong.getPositionSeconds();
            const float playX = xFor (pos);
            const int cols = juce::jmax (1, (int) inner.getWidth() / 2);
            const float cy = inner.getCentreY(), half = inner.getHeight() * 0.5f;
            for (int c = 0; c < cols; ++c)
            {
                const int i0 = (int) ((size_t) c * peaks.size() / (size_t) cols);
                const int i1 = juce::jmax (i0 + 1, (int) ((size_t) (c + 1) * peaks.size() / (size_t) cols));
                float pk = 0.0f;
                for (int i = i0; i < i1 && i < (int) peaks.size(); ++i) pk = std::max (pk, peaks[(size_t) i]);
                const float x = inner.getX() + (float) c * 2.0f;
                g.setColour (x <= playX ? juce::Colour (0xff9b8cff).withAlpha (0.9f) : juce::Colour (0xff5a606b));
                const float h = juce::jmax (1.0f, pk * half);
                g.fillRect (x, cy - h, 1.2f, 2.0f * h);
            }
            g.setColour (colours::text);
            g.fillRect (playX - 0.75f, waveArea.getY() + 2.0f, 1.5f, waveArea.getHeight() - 4.0f);

            // ferramentas ativas (a direita) e o nome da musica no que sobrar
            juce::StringArray tags;
            if (const auto t = trainerText(); t.isNotEmpty()) tags.add (t);
            const float st = processor.playAlong.getPitchSemitones();
            if (st != 0.0f) tags.add ("Key " + juce::String (st > 0 ? "+" : "") + juce::String (st, st == std::floor (st) ? 0 : 1));
            if (processor.playAlong.getGuitarCut() > 0.005f) tags.add ("Guitar -" + juce::String (juce::roundToInt (processor.playAlong.getGuitarCut() * 100.0f)) + "%");
            if (processor.playAlong.getTrackBpm() > 0.0f) tags.add (juce::String (juce::roundToInt (processor.playAlong.getTrackBpm())) + " BPM" + (processor.drumSync.load() ? " + drums" : ""));
            const juce::Font small (juce::FontOptions (11.5f));
            auto top = waveArea.reduced (10.0f, 3.0f).removeFromTop (14.0f);
            // onda estreita: o andamento sai primeiro, o trainer fica
            while (tags.size() > 1 && juce::GlyphArrangement::getStringWidth (small, tags.joinIntoString ("  |  ")) > top.getWidth() * 0.7f)
                tags.remove (tags.size() - 1);
            const auto tagText = tags.joinIntoString ("  |  ");
            const float tagW = juce::jmin (top.getWidth(), juce::GlyphArrangement::getStringWidth (small, tagText) + 2.0f);
            g.setFont (small);
            g.setColour (juce::Colour (0xff9b8cff));
            g.drawText (tagText, top.removeFromRight (tagW), juce::Justification::topRight, true);
            top.removeFromRight (10.0f);
            g.setColour (colours::text.withAlpha (0.85f));
            if (top.getWidth() > 30.0f) g.drawText (track->name, top, juce::Justification::topLeft, true);

            // contagem: 1 2 3 4 no meio da onda, por cima de tudo
            if (const int beat = processor.playAlong.getCountInBeat(); beat > 0)
            {
                auto row = waveArea.withSizeKeepingCentre (160.0f, waveArea.getHeight());
                g.setColour (colours::well.withAlpha (0.9f));
                g.fillRoundedRectangle (row.reduced (0.0f, 2.0f), 6.0f);
                g.setFont (fonts::heading (22.0f));
                for (int k = 1; k <= 4; ++k)
                {
                    g.setColour (k == beat ? colours::text : colours::textFaint.withAlpha (0.6f));
                    g.drawText (juce::String (k), row.removeFromLeft (40.0f), juce::Justification::centred);
                }
            }
        }

        g.setColour (colours::neutral);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (timeText(), timeArea, juce::Justification::centred);

        g.setFont (juce::FontOptions (12.0f));
        g.setColour (colours::textFaint);
        g.drawText ("Speed", speedLabel, juce::Justification::centredRight);
        g.drawText ("Vol", volLabel, juce::Justification::centredRight);
        g.setColour (colours::neutral);
        g.drawText (juce::String (juce::roundToInt (speed.getValue())) + "%", speedValue, juce::Justification::centredLeft);
        g.drawText (juce::String (juce::roundToInt (volume.getValue())) + " dB", volValue, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (0, 10).withTrimmedRight (16);
        openButton.setBounds (b.removeFromLeft (70));  b.removeFromLeft (8);
        playButton.setBounds (b.removeFromLeft (70));  b.removeFromLeft (8);
        loopButton.setBounds (b.removeFromLeft (56));
        sectionsButton.setBounds (b.removeFromLeft (24));  b.removeFromLeft (8);
        trainerButton.setBounds (b.removeFromLeft (66));  b.removeFromLeft (8);
        toolsButton.setBounds (b.removeFromLeft (56));  b.removeFromLeft (12);

        inRec.setBounds (b.removeFromRight (74));
        b.removeFromRight (10);
        auto vol = b.removeFromRight (150);
        volLabel = vol.removeFromLeft (28).toFloat();
        vol.removeFromLeft (6);
        volValue = vol.removeFromRight (50).toFloat().withTrimmedLeft (6.0f);
        volume.setBounds (vol);
        b.removeFromRight (10);
        auto sp = b.removeFromRight (166);
        speedLabel = sp.removeFromLeft (40).toFloat();
        sp.removeFromLeft (6);
        speedValue = sp.removeFromRight (44).toFloat().withTrimmedLeft (6.0f);
        speed.setBounds (sp);

        b.removeFromRight (8);
        timeArea = b.removeFromRight (96).toFloat();
        b.removeFromRight (6);
        waveArea = b.toFloat();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! waveArea.contains (e.position) || processor.playAlong.getTrack() == nullptr) return;
        dragStart = secondsAt (e.position.x);
        dragging = false;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragStart < 0.0) return;
        if (! dragging && e.getDistanceFromDragStartX() * e.getDistanceFromDragStartX() < 25) return;
        dragging = true;
        selA = dragStart;
        selB = secondsAt (e.position.x);
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragStart < 0.0) return;
        if (dragging)
        {
            const double a = juce::jmin (selA, selB), b = juce::jmax (selA, selB);
            selA = a; selB = b;
            dragging = false;
            if (b - a > 0.5)
            {
                loopButton.setToggleState (true, juce::dontSendNotification);
                applyLoop();
                processor.playAlong.seek (a);
            }
            else selA = selB = -1.0;
        }
        else if (e.getNumberOfClicks() == 1)
            processor.playAlong.seek (dragStart);
        dragStart = -1.0;
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! waveArea.contains (e.position)) return;
        selA = selB = -1.0;
        loopButton.setToggleState (false, juce::dontSendNotification);
        applyLoop();
    }

private:
    double secondsAt (float x) const
    {
        const auto inner = waveArea.reduced (6.0f, 4.0f);
        return juce::jlimit (0.0, processor.playAlong.getLengthSeconds(),
                             (double) ((x - inner.getX()) / inner.getWidth()) * processor.playAlong.getLengthSeconds());
    }

    void applyLoop()
    {
        if (loopButton.getToggleState() && selA >= 0.0 && selB > selA)
        {
            processor.playAlong.setLoop (selA, selB);
            startTrainer();
        }
        else
        {
            processor.playAlong.setLoop (-1.0, -1.0);
            if (loopButton.getToggleState() && selA < 0.0) loopButton.setToggleState (false, juce::dontSendNotification);
        }
        repaint();
    }

    void chooseFile()
    {
        const auto start = file.existsAsFile() ? file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Open a song to play along", start, "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff");
        juce::Component::SafePointer<PlayAlongStrip> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe != nullptr && fc.getResult().existsAsFile()) safe->loadFile (fc.getResult());
                              });
    }

    static juce::String fmt (double secs)
    {
        const int s = (int) secs;
        return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }

    juce::String timeText() const
    {
        const double len = processor.playAlong.getLengthSeconds();
        if (len <= 0.0) return "0:00";
        return fmt (processor.playAlong.getPositionSeconds()) + " / " + fmt (len);
    }

    void timerCallback() override
    {
        // a taxa do audio mudou: relê a musica na taxa nova, no mesmo ponto
        auto track = processor.playAlong.getTrack();
        if (track != nullptr && ! loading && std::abs (track->sampleRate - processor.getCurrentSampleRate()) > 1.0)
            loadFile (file, processor.playAlong.getPositionSeconds());
        refresh();
        stepTrainer();
        if (processor.playAlong.isPlaying() || loading) repaint();
    }

    //==============================================================================
    // Speed trainer
    bool loopActive() const { return processor.playAlong.getLoopA() >= 0.0 && processor.playAlong.getLoopB() > processor.playAlong.getLoopA(); }

    void loadTrainerSettings (bool restart)
    {
        processor.playAlong.setCountIn (settings.getIntValue ("countInMode", 0));
        const bool wasOn = trainerOn;
        trainerOn = settings.getBoolValue ("trainerOn", false);
        trainerFrom = settings.getDoubleValue ("trainerFrom", 70.0);
        trainerStep = settings.getDoubleValue ("trainerStep", 5.0);
        trainerEvery = juce::jmax (1, settings.getIntValue ("trainerEvery", 2));
        trainerTo = juce::jmax (trainerFrom, settings.getDoubleValue ("trainerTo", 100.0));
        trainerButton.setToggleState (trainerOn || settings.getIntValue ("countInMode", 0) > 0, juce::dontSendNotification);
        // ligou agora (ou mudou o comeco) com um loop marcado: recomeca do Start
        if (restart && trainerOn && (! wasOn || speed.getValue() < trainerFrom)) startTrainer();
        repaint();
    }

    void startTrainer()
    {
        if (! trainerOn || ! loopActive()) return;
        trainerMark = processor.playAlong.getLoopPasses();
        speed.setValue (trainerFrom, juce::sendNotificationSync);
    }

    /** A cada trainerEvery voltas completas, +trainerStep, ate trainerTo. Respeita ajustes a mao no meio. */
    void stepTrainer()
    {
        if (! trainerOn || ! loopActive()) return;
        const int passes = processor.playAlong.getLoopPasses();
        if (passes < trainerMark) trainerMark = passes;   // loop novo (zerou)
        if (passes - trainerMark < trainerEvery || speed.getValue() >= trainerTo) return;
        trainerMark = passes;
        speed.setValue (juce::jmin (trainerTo, speed.getValue() + trainerStep), juce::sendNotificationSync);
    }

    juce::String trainerText() const
    {
        if (! trainerOn || ! loopActive()) return {};
        const int now = juce::roundToInt (speed.getValue()), target = juce::roundToInt (trainerTo);
        if (now >= target) return "Trainer: " + juce::String (target) + "% reached";
        const int left = juce::jmax (1, trainerEvery - (processor.playAlong.getLoopPasses() - trainerMark));
        return "Trainer " + juce::String (now) + juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92")) + juce::String (target)
             + "% (+" + juce::String (juce::roundToInt (trainerStep)) + "% in " + juce::String (left) + ")";
    }

    //==============================================================================
    // Trechos salvos (por musica: nome do arquivo + duracao, para valer mesmo se mudar de pasta)
    struct Section { juce::String name; double a = 0, b = 0; };

    juce::String songKey() const
    {
        return file.getFileName() + "|" + juce::String (juce::roundToInt (processor.playAlong.getLengthSeconds() * 10.0));
    }

    std::vector<Section> loadSections() const
    {
        std::vector<Section> list;
        if (auto xml = settings.getXmlValue ("playAlongSections"))
            if (auto* song = xml->getChildByAttribute ("key", songKey()))
                for (auto* e : song->getChildIterator())
                    list.push_back ({ e->getStringAttribute ("name"), e->getDoubleAttribute ("a"), e->getDoubleAttribute ("b") });
        return list;
    }

    void saveSections (const std::vector<Section>& list)
    {
        auto xml = settings.getXmlValue ("playAlongSections");
        if (xml == nullptr) xml = std::make_unique<juce::XmlElement> ("SECTIONS");
        if (auto* old = xml->getChildByAttribute ("key", songKey())) xml->removeChildElement (old, true);
        if (! list.empty())
        {
            auto* song = xml->createNewChildElement ("SONG");
            song->setAttribute ("key", songKey());
            for (const auto& s : list)
            {
                auto* e = song->createNewChildElement ("SECTION");
                e->setAttribute ("name", s.name);
                e->setAttribute ("a", s.a);
                e->setAttribute ("b", s.b);
            }
        }
        settings.setValue ("playAlongSections", xml.get());
        settings.saveIfNeeded();
    }

    void showSectionsMenu()
    {
        if (processor.playAlong.getTrack() == nullptr) return;
        const auto list = loadSections();
        const bool marked = selA >= 0.0 && selB > selA;
        juce::PopupMenu m, del;
        m.addSectionHeader ("Sections of this song");
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const auto& s = list[(size_t) i];
            const bool current = marked && std::abs (s.a - selA) < 0.01 && std::abs (s.b - selB) < 0.01;
            m.addItem (100 + i, s.name + "   " + fmt (s.a) + "-" + fmt (s.b), true, current && loopButton.getToggleState());
            del.addItem (200 + i, s.name);
        }
        if (list.empty()) m.addItem (-1, "None yet: drag on the waveform to mark a loop, then save it", false, false);
        m.addSeparator();
        m.addItem (1, "Save the marked loop as...", marked);
        if (! list.empty()) m.addSubMenu ("Delete", del);

        juce::Component::SafePointer<PlayAlongStrip> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sectionsButton), [safe, list] (int id)
        {
            if (safe == nullptr || id <= 0) return;
            if (id == 1) { safe->askSectionName(); return; }
            if (id >= 200)
            {
                auto copy = list;
                copy.erase (copy.begin() + (id - 200));
                safe->saveSections (copy);
                return;
            }
            const auto& s = list[(size_t) (id - 100)];
            safe->selA = s.a;
            safe->selB = s.b;
            safe->loopButton.setToggleState (true, juce::dontSendNotification);
            safe->applyLoop();
            safe->processor.playAlong.seek (s.a);
        });
    }

    void askSectionName()
    {
        const auto list = loadSections();
        auto* w = new juce::AlertWindow ("Save section", "Name for " + fmt (selA) + "-" + fmt (selB) + " (e.g. Solo, Intro riff):",
                                         juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", list.empty() ? juce::String ("Solo") : "Section " + juce::String ((int) list.size() + 1));
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<PlayAlongStrip> safe (this);
        const double a = selA, b = selB;
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, a, b] (int result)
        {
            if (safe == nullptr || result != 1) return;
            const auto name = w->getTextEditorContents ("name").trim();
            if (name.isEmpty()) return;
            auto list = safe->loadSections();
            // mesmo nome: substitui (remarcar o solo sem criar outro)
            list.erase (std::remove_if (list.begin(), list.end(), [&name] (const Section& s) { return s.name == name; }), list.end());
            list.push_back ({ name, a, b });
            std::sort (list.begin(), list.end(), [] (const Section& x, const Section& y) { return x.a < y.a; });
            safe->saveSections (list);
        }), true);
    }

    void refresh()
    {
        const bool has = processor.playAlong.getTrack() != nullptr;
        playButton.setEnabled (has);
        loopButton.setEnabled (has);
        sectionsButton.setEnabled (has);
        toolsButton.setEnabled (has);
        const bool playing = processor.playAlong.isPlaying();
        if (playing != wasPlaying || ! has)
        {
            wasPlaying = playing;
            playButton.setButtonText (playing ? "Pause" : "Play");
            playButton.setColour (juce::TextButton::buttonOnColourId, colours::good);
            playButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff08120d));
            playButton.setToggleState (playing, juce::dontSendNotification);
            repaint();
        }
    }

    GuitarProcessor& processor;
    juce::PropertiesFile& settings;
    juce::TextButton openButton { "Open" }, playButton { "Play" }, loopButton { "Loop" }, toolsButton { "Tools" },
                     sectionsButton { juce::String::charToString ((juce::juce_wchar) 0x25BE) }, trainerButton { "Trainer" };
    juce::Slider speed, volume;
    juce::ToggleButton inRec { "In rec" };
    bool trainerOn = false;
    double trainerFrom = 70.0, trainerStep = 5.0, trainerTo = 100.0;
    int trainerEvery = 2, trainerMark = 0;
    juce::Rectangle<float> waveArea, timeArea, speedLabel, speedValue, volLabel, volValue;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File file;
    juce::String pendingName, loadError;
    bool loading = false, wasPlaying = true, dragging = false;
    double dragStart = -1.0, selA = -1.0, selB = -1.0;
};

//==============================================================================
/** Metronomo / bateria: Start, padrao, andamento (com Tap), compasso do clique e volume. */
class DrumStrip : public juce::Component, private juce::Timer
{
public:
    DrumStrip (GuitarProcessor& p, juce::PropertiesFile& s) : processor (p), settings (s)
    {
        for (auto* b : { &startButton, &tapButton })
        {
            addAndMakeVisible (b);
            b->setWantsKeyboardFocus (false);
        }
        startButton.setTooltip ("Start / stop the drums");
        tapButton.setTooltip ("Tap the tempo: click 3 or more times on the beat");
        startButton.onClick = [this] { processor.drums.setRunning (! processor.drums.isRunning()); refresh(); };
        tapButton.onClick = [this] { tap(); };

        pattern.addItemList (DrumMachine::patternNames(), 1);
        pattern.setSelectedItemIndex (juce::jlimit (0, (int) DrumMachine::Pattern::count - 1, settings.getIntValue ("drumPattern", 1)), juce::dontSendNotification);
        pattern.onChange = [this]
        {
            processor.drums.setPattern ((DrumMachine::Pattern) pattern.getSelectedItemIndex());
            settings.setValue ("drumPattern", pattern.getSelectedItemIndex());
            beats.setEnabled (pattern.getSelectedItemIndex() == 0);
            repaint();
        };
        pattern.setWantsKeyboardFocus (false);
        pattern.setTooltip ("Click = metronome. The drum patterns are in 4/4.");
        addAndMakeVisible (pattern);

        for (int i = 2; i <= 7; ++i) beats.addItem (juce::String (i) + "/4", i);
        beats.setSelectedId (juce::jlimit (2, 7, settings.getIntValue ("drumBeats", 4)), juce::dontSendNotification);
        beats.onChange = [this]
        {
            processor.drums.setBeatsPerBar (beats.getSelectedId());
            settings.setValue ("drumBeats", beats.getSelectedId());
            repaint();
        };
        beats.setWantsKeyboardFocus (false);
        beats.setTooltip ("Beats per bar for the Click pattern");
        addAndMakeVisible (beats);

        styleStripSlider (bpm, 40.0, 240.0, 1.0, settings.getDoubleValue ("drumBpm", 100.0), juce::Colour (0xfff5a623));
        bpm.setDoubleClickReturnValue (true, 100.0);
        bpm.onValueChange = [this]
        {
            processor.drums.setBpm (bpm.getValue());
            settings.setValue ("drumBpm", bpm.getValue());
            repaint();
        };
        addAndMakeVisible (bpm);

        styleStripSlider (volume, -40.0, 0.0, 0.5, settings.getDoubleValue ("drumVolume", -8.0), colours::good);
        volume.setDoubleClickReturnValue (true, -8.0);
        volume.onValueChange = [this]
        {
            processor.drums.setVolumeDb ((float) volume.getValue());
            settings.setValue ("drumVolume", volume.getValue());
            repaint();
        };
        addAndMakeVisible (volume);

        styleSmallToggle (inRec, "Include the drums in recordings (Record button). Off = only your guitar is recorded.");
        inRec.setToggleState (settings.getBoolValue ("drumsInRec", false), juce::dontSendNotification);
        inRec.onClick = [this] { processor.drumsInRecording = inRec.getToggleState(); settings.setValue ("drumsInRec", inRec.getToggleState()); };
        addAndMakeVisible (inRec);

        processor.drums.setPattern ((DrumMachine::Pattern) pattern.getSelectedItemIndex());
        processor.drums.setBeatsPerBar (beats.getSelectedId());
        processor.drums.setBpm (bpm.getValue());
        processor.drums.setVolumeDb ((float) volume.getValue());
        processor.drumsInRecording = inRec.getToggleState();
        beats.setEnabled (pattern.getSelectedItemIndex() == 0);

        startTimerHz (30);
        refresh();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::textFaint);
        g.setFont (juce::FontOptions (12.0f));
        const bool synced = processor.drumSync.load() && processor.playAlong.getTrackBpm() > 0.0f;
        g.drawText (synced ? "Song" : "Tempo", bpmLabel, juce::Justification::centredRight);
        g.drawText ("Vol", volLabel, juce::Justification::centredRight);
        g.setColour (colours::neutral);
        g.drawText (juce::String (juce::roundToInt (volume.getValue())) + " dB", volValue, juce::Justification::centredLeft);
        g.setColour (synced ? juce::Colour (0xff9b8cff) : colours::text);
        g.setFont (fonts::heading (16.0f));
        const double shown = synced ? processor.playAlong.getTrackBpm() * processor.playAlong.getSpeed() : bpm.getValue();
        g.drawText (juce::String (juce::roundToInt (shown)) + " BPM", bpmValue, juce::Justification::centredLeft);

        // luzes dos tempos
        const int count = pattern.getSelectedItemIndex() == 0 ? beats.getSelectedId() : 4;
        const int current = processor.drums.getCurrentBeat();
        const float d = 12.0f, gap = 8.0f;
        float x = lightsArea.getX();
        for (int i = 0; i < count; ++i, x += d + gap)
        {
            const auto r = juce::Rectangle<float> (x, lightsArea.getCentreY() - d * 0.5f, d, d);
            const bool lit = i == current;
            const auto c = i == 0 ? juce::Colour (0xfff5a623) : colours::good;
            if (lit) draw::glowDot (g, r.getCentre(), d * 0.5f, c);
            else
            {
                g.setColour (juce::Colour (0xff2a2e35));
                g.fillEllipse (r);
                g.setColour (c.withAlpha (0.35f));
                g.drawEllipse (r.reduced (0.5f), 1.0f);
            }
        }
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (0, 10).withTrimmedRight (16);
        startButton.setBounds (b.removeFromLeft (70)); b.removeFromLeft (8);
        pattern.setBounds (b.removeFromLeft (124));    b.removeFromLeft (8);
        beats.setBounds (b.removeFromLeft (70));       b.removeFromLeft (18);

        inRec.setBounds (b.removeFromRight (74));
        b.removeFromRight (10);
        auto vol = b.removeFromRight (176);
        volLabel = vol.removeFromLeft (28).toFloat();
        vol.removeFromLeft (6);
        volValue = vol.removeFromRight (50).toFloat().withTrimmedLeft (6.0f);
        volume.setBounds (vol);
        b.removeFromRight (18);

        lightsArea = b.removeFromRight (7 * 20).toFloat();
        b.removeFromRight (18);
        tapButton.setBounds (b.removeFromRight (56));
        b.removeFromRight (10);
        bpmLabel = b.removeFromLeft (48).toFloat();
        b.removeFromLeft (8);
        bpmValue = b.removeFromRight (82).toFloat().withTrimmedLeft (8.0f);
        bpm.setBounds (b);
    }

private:
    void tap()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (! taps.empty() && now - taps.back() > 2000.0) taps.clear();
        taps.push_back (now);
        if (taps.size() > 6) taps.erase (taps.begin());
        if (taps.size() >= 3)
        {
            const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
            bpm.setValue (juce::jlimit (40.0, 240.0, (double) juce::roundToInt (60000.0 / avg)), juce::sendNotificationSync);
        }
    }

    void timerCallback() override
    {
        refresh();
        const int beat = processor.drums.getCurrentBeat();
        if (beat != lastBeat) { lastBeat = beat; repaint (lightsArea.toNearestInt().expanded (8)); }
        const bool synced = processor.drumSync.load() && processor.playAlong.getTrackBpm() > 0.0f;
        bpm.setEnabled (! synced);
        tapButton.setEnabled (! synced);
        if (synced) repaint (bpmValue.toNearestInt().expanded (60, 0));
    }

    void refresh()
    {
        const bool running = processor.drums.isRunning();
        if (running == wasRunning) return;
        wasRunning = running;
        startButton.setButtonText (running ? "Stop" : "Start");
        startButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xfff5a623));
        startButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1a1206));
        startButton.setToggleState (running, juce::dontSendNotification);
    }

    GuitarProcessor& processor;
    juce::PropertiesFile& settings;
    juce::TextButton startButton { "Start" }, tapButton { "Tap" };
    juce::ComboBox pattern, beats;
    juce::Slider bpm, volume;
    juce::ToggleButton inRec { "In rec" };
    juce::Rectangle<float> bpmLabel, bpmValue, volLabel, volValue, lightsArea;
    std::vector<double> taps;
    bool wasRunning = true;
    int lastBeat = -2;
};

//==============================================================================
/** Doca inferior: abas LOOPER / PLAY ALONG / DRUMS a esquerda e o conteudo da aba ao lado.
    No plugin (VST3) so existe o looper: a DAW ja toca musica e metronomo. */
class PracticeDock : public juce::Component
{
public:
    PracticeDock (GuitarProcessor& p, juce::PropertiesFile& settings, bool withPractice)
        : looper (p), hasPractice (withPractice)
    {
        addAndMakeVisible (looper);
        if (hasPractice)
        {
            playAlong = std::make_unique<PlayAlongStrip> (p, settings);
            drums = std::make_unique<DrumStrip> (p, settings);
            addChildComponent (*playAlong);
            addChildComponent (*drums);
        }
    }

    enum Tab { looperTab = 0, playAlongTab, drumsTab };

    void showTab (int t)
    {
        tab = hasPractice ? juce::jlimit (0, 2, t) : 0;
        looper.setVisible (tab == looperTab);
        if (playAlong != nullptr) playAlong->setVisible (tab == playAlongTab);
        if (drums != nullptr) drums->setVisible (tab == drumsTab);
        repaint();
    }
    int getTab() const { return tab; }
    PlayAlongStrip* getPlayAlong() { return playAlong.get(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f, 0.0f);
        draw::shadow (g, r, 12.0f, 5.0f, 2.0f, 0.7f);
        draw::raisedSurface (g, r, 12.0f, juce::Colour (0xff1f2227), juce::Colour (0xff17191d), juce::Colour (0xff30343b));

        const char* names[] = { "LOOPER", "PLAY ALONG", "DRUMS" };
        const int count = hasPractice ? 3 : 1;
        for (int i = 0; i < count; ++i)
        {
            const auto t = tabRect (i);
            const bool active = i == tab;
            if (active && hasPractice)
            {
                g.setColour (juce::Colour (0xff2c3038));
                g.fillRoundedRectangle (t.reduced (0.0f, 1.0f), 4.0f);
                draw::glowDot (g, { t.getX() + 9.0f, t.getCentreY() }, 2.6f, i == 0 ? colours::record : (i == 1 ? juce::Colour (0xff9b8cff) : juce::Colour (0xfff5a623)));
            }
            g.setColour (active ? colours::text : (hoverTab == i ? colours::neutral : juce::Colour (0xff6c717a)));
            g.setFont (fonts::caps (hasPractice ? 10.0f : 11.0f));
            g.drawText (names[i], t.withTrimmedLeft (hasPractice ? 18.0f : 0.0f), juce::Justification::centredLeft);
        }
        g.setColour (juce::Colour (0xff2a2e35));
        g.fillRect ((float) contentX() - 12.0f, 10.0f, 1.0f, (float) getHeight() - 20.0f);
    }

    void resized() override
    {
        auto content = getLocalBounds().withTrimmedLeft (contentX());
        looper.setBounds (content);
        if (playAlong != nullptr) playAlong->setBounds (content);
        if (drums != nullptr) drums->setBounds (content);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (hasPractice ? 3 : 0); ++i)
            if (tabRect (i).contains (e.position)) { showTab (i); return; }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        int h = -1;
        for (int i = 0; i < (hasPractice ? 3 : 0); ++i) if (tabRect (i).contains (e.position)) h = i;
        if (h != hoverTab) { hoverTab = h; repaint(); }
        setMouseCursor (h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { if (hoverTab >= 0) { hoverTab = -1; repaint(); } }

private:
    int contentX() const { return hasPractice ? 136 : 94; }
    juce::Rectangle<float> tabRect (int i) const
    {
        if (! hasPractice) return { 16.0f, 0.0f, 70.0f, (float) getHeight() };
        const float h = ((float) getHeight() - 8.0f) / 3.0f;
        return { 10.0f, 4.0f + h * (float) i, 108.0f, h };
    }

    LooperStrip looper;
    std::unique_ptr<PlayAlongStrip> playAlong;
    std::unique_ptr<DrumStrip> drums;
    bool hasPractice;
    int tab = 0, hoverTab = -1;
};
} // namespace timbre
