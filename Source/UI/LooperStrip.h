#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"

namespace timbre
{
/** Faixa do looper: um botao estilo pedal (grava -> fecha o loop -> sobrepoe), Play/Stop,
    desfazer a ultima camada, apagar, barra de posicao e volume do loop.
    Atalhos (na janela principal): R = Rec/Dub, P = Play/Stop. */
class LooperStrip : public juce::Component, private juce::Timer
{
public:
    explicit LooperStrip (GuitarProcessor& p) : processor (p)
    {
        for (auto* b : { &recButton, &playButton, &undoButton, &clearButton })
        {
            addAndMakeVisible (b);
            b->setWantsKeyboardFocus (false);
        }
        recButton.setTooltip ("Record / overdub (shortcut: R)");
        playButton.setTooltip ("Play / stop the loop (shortcut: P)");
        undoButton.setTooltip ("Undo the last layer");
        clearButton.setTooltip ("Erase the loop");

        recButton.onClick   = [this] { processor.looper.send (Looper::Command::recDub); };
        playButton.onClick  = [this] { processor.looper.send (Looper::Command::playStop); };
        undoButton.onClick  = [this] { processor.looper.send (Looper::Command::undo); };
        clearButton.onClick = [this] { processor.looper.send (Looper::Command::clear); };

        level.setSliderStyle (juce::Slider::LinearHorizontal);
        level.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        level.setRange (-30.0, 6.0, 0.1);
        level.setValue (0.0, juce::dontSendNotification);
        level.setDoubleClickReturnValue (true, 0.0);
        level.setColour (juce::Slider::trackColourId, colours::good);
        level.setWantsKeyboardFocus (false);
        level.onValueChange = [this] { processor.looper.setLevelDb ((float) level.getValue()); repaint(); };
        addAndMakeVisible (level);

        startTimerHz (30);
        refresh();
    }

    void paint (juce::Graphics& g) override
    {
        // barra de posicao
        g.setColour (colours::well);
        g.fillRoundedRectangle (barArea, 6.0f);
        const auto st = processor.looper.getState();
        const double len = processor.looper.getLengthSeconds();
        if (st == Looper::State::recording)
        {
            // gravando: barra vermelha pulsando (o tamanho do loop ainda nao existe)
            const float pulse = 0.55f + 0.45f * std::sin ((float) juce::Time::getMillisecondCounter() * 0.008f);
            g.setColour (colours::record.withAlpha (0.18f * pulse));
            g.fillRoundedRectangle (barArea, 6.0f);
            g.setColour (colours::record.withAlpha (0.8f));
            g.drawRoundedRectangle (barArea.reduced (0.5f), 6.0f, 1.2f);
        }
        else if (len > 0.0)
        {
            const float frac = (float) juce::jlimit (0.0, 1.0, processor.looper.getPositionSeconds() / len);
            auto fill = barArea.reduced (2.0f).withWidth ((barArea.getWidth() - 4.0f) * frac);
            const bool playing = st == Looper::State::playing || st == Looper::State::overdubbing;
            const auto c1 = st == Looper::State::overdubbing ? juce::Colour (0xfff5a623) : colours::good;
            const auto c2 = st == Looper::State::overdubbing ? colours::record : juce::Colour (0xff3fb6e0);
            if (! playing) g.beginTransparencyLayer (0.45f);
            g.setColour (c1.withAlpha (0.18f));
            g.fillRoundedRectangle (fill.expanded (2.0f, 3.0f), 7.0f);
            g.setGradientFill (juce::ColourGradient (c1, barArea.getX(), 0, c2, barArea.getRight(), 0, false));
            g.fillRoundedRectangle (fill, 4.0f);
            if (! playing) g.endTransparencyLayer();
        }
        else
        {
            g.setColour (colours::textFaint);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("Press Rec, play a phrase, press again to loop it", barArea.reduced (12.0f, 0.0f), juce::Justification::centredLeft);
        }

        g.setColour (colours::neutral);
        g.setFont (juce::FontOptions (13.0f).withStyle ("Regular"));
        g.drawText (timeText(), timeArea, juce::Justification::centred);

        g.setColour (colours::textFaint);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Level", levelLabel, juce::Justification::centredRight);
        g.setColour (colours::neutral);
        g.drawText (juce::String (level.getValue(), 1) + " dB", levelValue, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (0, 10).withTrimmedRight (16);
        recButton.setBounds (b.removeFromLeft (82));   b.removeFromLeft (8);
        playButton.setBounds (b.removeFromLeft (78));  b.removeFromLeft (8);
        undoButton.setBounds (b.removeFromLeft (66));  b.removeFromLeft (8);
        clearButton.setBounds (b.removeFromLeft (66)); b.removeFromLeft (16);

        auto right = b.removeFromRight (250);
        levelLabel = right.removeFromLeft (44).toFloat();
        right.removeFromLeft (10);
        levelValue = right.removeFromRight (60).toFloat().withTrimmedLeft (8.0f);
        level.setBounds (right);

        b.removeFromRight (12);
        timeArea = b.removeFromRight (128).toFloat();
        b.removeFromRight (8);
        barArea = b.toFloat().withSizeKeepingCentre ((float) b.getWidth(), 14.0f);
    }

private:
    static juce::String fmt (double secs)
    {
        const int tenths = (int) std::floor (secs * 10.0);
        return juce::String (tenths / 600) + ":" + juce::String ((tenths / 10) % 60).paddedLeft ('0', 2) + "." + juce::String (tenths % 10);
    }

    juce::String timeText() const
    {
        const auto st = processor.looper.getState();
        if (st == Looper::State::recording) return "REC  " + fmt (processor.looper.getRecordedSeconds());
        const double len = processor.looper.getLengthSeconds();
        if (len <= 0.0) return "0:00.0";
        return fmt (processor.looper.getPositionSeconds()) + " / " + fmt (len);
    }

    void timerCallback() override { refresh(); }

    void refresh()
    {
        const auto st = processor.looper.getState();
        if (st != lastState || processor.looper.canUndo() != lastCanUndo)
        {
            lastState = st;
            lastCanUndo = processor.looper.canUndo();
            const bool rec = st == Looper::State::recording || st == Looper::State::overdubbing;
            const bool playing = st == Looper::State::playing || st == Looper::State::overdubbing;
            recButton.setButtonText (st == Looper::State::empty ? "Rec" : (st == Looper::State::recording ? "Loop it" : "Dub"));
            recButton.setColour (juce::TextButton::buttonOnColourId, st == Looper::State::overdubbing ? juce::Colour (0xfff5a623) : colours::record);
            recButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            recButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffff7b6e));
            recButton.setToggleState (rec, juce::dontSendNotification);
            playButton.setButtonText (playing ? "Stop" : "Play");
            playButton.setColour (juce::TextButton::buttonOnColourId, colours::good);
            playButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff08120d));
            playButton.setToggleState (playing, juce::dontSendNotification);
            playButton.setEnabled (st != Looper::State::empty);
            undoButton.setEnabled (lastCanUndo);
            clearButton.setEnabled (st != Looper::State::empty);
        }
        const auto active = st != Looper::State::empty && st != Looper::State::stopped;
        if (active || st != paintedState) { paintedState = st; repaint(); }
    }

    GuitarProcessor& processor;
    juce::TextButton recButton { "Rec" }, playButton { "Play" }, undoButton { "Undo" }, clearButton { "Clear" };
    juce::Slider level;
    juce::Rectangle<float> titleArea, barArea, timeArea, levelLabel, levelValue;
    Looper::State lastState = (Looper::State) -1, paintedState = (Looper::State) -1;
    bool lastCanUndo = true;
};
} // namespace timbre
