#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"

namespace timbre
{
/** Afinador cromatico (YIN). Fica sobre o painel de parametros enquanto ativo. */
class TunerPanel : public juce::Component, private juce::Timer
{
public:
    explicit TunerPanel (GuitarProcessor& p) : processor (p)
    {
        muteButton.setClickingTogglesState (true);
        muteButton.setToggleState (true, juce::dontSendNotification);
        muteButton.setColour (juce::TextButton::buttonOnColourId, colours::record.withAlpha (0.85f));
        muteButton.onClick = [this] { processor.setTunerMute (isVisible() && muteButton.getToggleState()); updateMuteText(); };
        updateMuteText();
        addAndMakeVisible (muteButton);

        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeButton);
    }

    std::function<void()> onClose;

    void visibilityChanged() override
    {
        if (isVisible())
        {
            processor.setTunerMute (muteButton.getToggleState());
            startTimerHz (25);
        }
        else
        {
            processor.setTunerMute (false);
            stopTimer();
            hasNote = false;
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::surface);
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (r.reduced (0.5f), 14.0f, 1.0f);

        auto b = getLocalBounds().reduced (24, 18);
        auto header = b.removeFromTop (34);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
        g.drawText ("Tuner", header, juce::Justification::centredLeft);

        b.removeFromTop (8);
        const bool inTune = hasNote && std::abs (displayCents) < 3.0f;
        const auto noteCol = ! hasNote ? colours::textFaint : (inTune ? colours::good : colours::text);

        auto noteArea = b.removeFromTop (juce::jmin (110, b.getHeight() / 2));
        g.setColour (noteCol);
        g.setFont (juce::FontOptions ((float) noteArea.getHeight() * 0.85f, juce::Font::bold));
        g.drawText (hasNote ? noteName : juce::String ("--"), noteArea, juce::Justification::centred);

        // escala de cents
        auto scale = b.removeFromTop (46).withSizeKeepingCentre (juce::jmin (620, b.getWidth() - 40), 46).toFloat();
        const float cx = scale.getCentreX();
        for (int c = -50; c <= 50; c += 10)
        {
            const float x = cx + (float) c / 50.0f * scale.getWidth() * 0.5f;
            const float h = c == 0 ? 26.0f : (c % 50 == 0 ? 18.0f : 12.0f);
            g.setColour (c == 0 ? colours::good : colours::outline);
            g.fillRect (juce::Rectangle<float> (x - 1.0f, scale.getCentreY() - h * 0.5f, 2.0f, h));
        }
        if (hasNote)
        {
            const float x = cx + juce::jlimit (-50.0f, 50.0f, displayCents) / 50.0f * scale.getWidth() * 0.5f;
            g.setColour (inTune ? colours::good : juce::Colour (0xfff2a33a));
            g.fillRoundedRectangle (juce::Rectangle<float> (x - 4.0f, scale.getY(), 8.0f, scale.getHeight()), 4.0f);
        }

        g.setColour (colours::textDim);
        g.setFont (juce::FontOptions (15.0f));
        const juce::String info = hasNote ? juce::String (displayFreq, 1) + " Hz   " + (displayCents >= 0 ? "+" : "")
                                                + juce::String (juce::roundToInt (displayCents)) + " cents"
                                          : juce::String ("Play an open string");
        g.drawText (info, b.removeFromTop (30), juce::Justification::centred);
    }

    void resized() override
    {
        auto header = getLocalBounds().reduced (24, 18).removeFromTop (34);
        closeButton.setBounds (header.removeFromRight (90).reduced (0, 1));
        header.removeFromRight (10);
        muteButton.setBounds (header.removeFromRight (150).reduced (0, 1));
    }

private:
    void updateMuteText() { muteButton.setButtonText (muteButton.getToggleState() ? "Output muted" : "Output on"); }

    void timerCallback() override
    {
        processor.getTunerRing().copyLatest (window.data(), PitchDetector::kWindow);
        const auto res = detector.detect (window.data(), processor.getCurrentSampleRate());

        if (res.frequency > 0.0f && res.confidence > 0.8f)
        {
            const float midi = 69.0f + 12.0f * std::log2 (res.frequency / 440.0f);
            const int nearest = juce::roundToInt (midi);
            const float cents = (midi - (float) nearest) * 100.0f;

            if (! hasNote || nearest != lastNote)
            {
                displayCents = cents;
                displayFreq = res.frequency;
            }
            else
            {
                displayCents += 0.35f * (cents - displayCents);
                displayFreq  += 0.35f * (res.frequency - displayFreq);
            }

            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            noteName = juce::String (names[((nearest % 12) + 12) % 12]) + juce::String (nearest / 12 - 1);
            lastNote = nearest;
            hasNote = true;
            silentFrames = 0;
        }
        else if (++silentFrames > 12)
        {
            hasNote = false;
        }
        repaint();
    }

    GuitarProcessor& processor;
    PitchDetector detector;
    std::array<float, PitchDetector::kWindow> window {};
    juce::TextButton muteButton, closeButton { "Close" };
    juce::String noteName;
    bool hasNote = false;
    int lastNote = -1, silentFrames = 0;
    float displayCents = 0.0f, displayFreq = 0.0f;
};
} // namespace timbre
