#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"

namespace timbre
{
//==============================================================================
/** Curva de resposta do EQ, atualizada enquanto os knobs mudam. */
class EqCurve : public juce::Component, private juce::Timer
{
public:
    EqCurve (juce::AudioProcessorValueTreeState& s, juce::Colour c, ModuleId block = ModuleId::eq)
        : state (s), accent (c), module (block) { startTimerHz (25); timerCallback(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::well.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colour (0xff2a2e35));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        auto plot = r.reduced (36.0f, 10.0f).withTrimmedBottom (14.0f);
        const auto xOf = [plot] (double f) { return plot.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * plot.getWidth(); };
        const auto yOf = [plot] (double db) { return plot.getCentreY() - (float) (db / 15.0) * plot.getHeight() * 0.5f; };

        g.setFont (juce::FontOptions (11.0f));
        for (double db : { -12.0, -6.0, 0.0, 6.0, 12.0 })
        {
            g.setColour (db == 0.0 ? juce::Colour (0xff3a3f48) : juce::Colour (0xff23262c));
            g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
            g.setColour (colours::textFaint);
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (r.getX() + 2.0f, yOf (db) - 7.0f, 30.0f, 14.0f),
                        juce::Justification::centredRight);
        }
        for (double f : { 100.0, 1000.0, 10000.0 })
        {
            g.setColour (juce::Colour (0xff23262c));
            g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
            g.setColour (colours::textFaint);
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f),
                        juce::Rectangle<float> (xOf (f) - 20.0f, plot.getBottom() + 1.0f, 40.0f, 13.0f), juce::Justification::centred);
        }

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());  // a curva dos cortes sai por baixo do grafico
        juce::Path p;
        constexpr int points = 220;
        for (int i = 0; i < points; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, (double) i / (points - 1));
            const double db = juce::jlimit (-40.0, 40.0, EqModule::responseDb (settings, f));
            if (i == 0) p.startNewSubPath (xOf (f), yOf (db)); else p.lineTo (xOf (f), yOf (db));
        }
        juce::Path fill (p);
        fill.lineTo (plot.getRight(), yOf (0.0));
        fill.lineTo (plot.getX(), yOf (0.0));
        fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.22f), 0, plot.getY(), accent.withAlpha (0.02f), 0, plot.getBottom(), false));
        g.fillPath (fill);
        draw::glowStroke (g, p, accent, 2.0f, 1.3f);
        g.setColour (accent);
        g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.restoreState();
    }

private:
    void timerCallback() override
    {
        auto v = [this] (const juce::String& id) { return state.getRawParameterValue (paramFor (module, id))->load(); };
        EqModule::Settings s;
        s.low = v (ids::eqLow); s.lowMid = v (ids::eqLowMid); s.mid = v (ids::eqMid); s.highMid = v (ids::eqHighMid);
        s.high = v (ids::eqHigh); s.lowCut = v (ids::eqLowCut); s.highCut = v (ids::eqHighCut); s.levelDb = v (ids::eqLevel);
        if (std::memcmp (&s, &settings, sizeof (s)) != 0) { settings = s; repaint(); }
    }

    juce::AudioProcessorValueTreeState& state;
    juce::Colour accent;
    ModuleId module;
    EqModule::Settings settings { 99.0f };
};

//==============================================================================
/** Curva do Match (x Amount): o que o bloco faz com o timbre. Sem referencia mostra um convite. */
class MatchCurveView : public juce::Component, private juce::Timer
{
public:
    MatchCurveView (GuitarProcessor& p, juce::Colour c) : processor (p), accent (c) { startTimerHz (10); timerCallback(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::well.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colour (0xff2a2e35));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        auto plot = r.reduced (36.0f, 10.0f).withTrimmedBottom (14.0f);
        const auto xOf = [plot] (double f) { return plot.getX() + (float) (std::log (f / 30.0) / std::log (16000.0 / 30.0)) * plot.getWidth(); };
        const auto yOf = [plot] (double db) { return plot.getCentreY() - (float) (db / 15.0) * plot.getHeight() * 0.5f; };

        g.setFont (juce::FontOptions (11.0f));
        for (double db : { -12.0, -6.0, 0.0, 6.0, 12.0 })
        {
            g.setColour (db == 0.0 ? juce::Colour (0xff3a3f48) : juce::Colour (0xff23262c));
            g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
            g.setColour (colours::textFaint);
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (r.getX() + 2.0f, yOf (db) - 7.0f, 30.0f, 14.0f),
                        juce::Justification::centredRight);
        }
        for (double f : { 100.0, 1000.0, 10000.0 })
        {
            g.setColour (juce::Colour (0xff23262c));
            g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
            g.setColour (colours::textFaint);
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f),
                        juce::Rectangle<float> (xOf (f) - 20.0f, plot.getBottom() + 1.0f, 40.0f, 13.0f), juce::Justification::centred);
        }

        if (! hasCurve)
        {
            g.setColour (colours::textFaint);
            g.setFont (juce::FontOptions (14.0f));
            g.drawFittedText ("No reference yet: click \"Match to reference...\"", plot.toNearestInt(), juce::Justification::centred, 2);
            return;
        }

        juce::Path full, p;
        constexpr int points = 220;
        for (int i = 0; i < points; ++i)
        {
            const double f = 30.0 * std::pow (16000.0 / 30.0, (double) i / (points - 1));
            const double db = tonematch::curveAt (curve, f);
            const auto x = xOf (f);
            if (i == 0) { full.startNewSubPath (x, yOf (db)); p.startNewSubPath (x, yOf (db * amount)); }
            else        { full.lineTo (x, yOf (db));          p.lineTo (x, yOf (db * amount)); }
        }
        // a curva inteira (100%) fica de fundo; a cheia e a que esta valendo com o Amount atual
        g.setColour (accent.withAlpha (0.28f));
        g.strokePath (full, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path fill (p);
        fill.lineTo (plot.getRight(), yOf (0.0));
        fill.lineTo (plot.getX(), yOf (0.0));
        fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.22f), 0, plot.getY(), accent.withAlpha (0.02f), 0, plot.getBottom(), false));
        g.fillPath (fill);
        draw::glowStroke (g, p, accent, 2.0f, 1.3f);
        g.setColour (accent);
        g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

private:
    void timerCallback() override
    {
        tonematch::Curve c {};
        const bool has = processor.getMatchCurve (c);
        const float a = processor.apvts.getRawParameterValue (ids::matchAmount)->load() / 100.0f;
        if (has != hasCurve || c != curve || std::abs (a - amount) > 0.001f)
        {
            hasCurve = has; curve = c; amount = a;
            repaint();
        }
    }

    GuitarProcessor& processor;
    juce::Colour accent;
    tonematch::Curve curve {};
    bool hasCurve = false;
    float amount = -1.0f;
};

//==============================================================================
/** Medidor de reducao de ganho do compressor (barra da direita para a esquerda, ate 24 dB). */
class CompMeter : public juce::Component, private juce::Timer
{
public:
    CompMeter (GuitarProcessor& p, juce::Colour c) : processor (p), accent (c) { startTimerHz (30); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::well.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colour (0xff2a2e35));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        auto c = r.reduced (20.0f, 14.0f);
        g.setColour (colours::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Gain reduction", c.removeFromTop (18.0f), juce::Justification::centredLeft);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (shown > 0.05f ? "-" + juce::String (shown, 1) + " dB" : juce::String ("0.0 dB"),
                    c.withHeight (18.0f).translated (0.0f, -18.0f), juce::Justification::centredRight);

        c.removeFromTop (6.0f);
        auto bar = c.removeFromTop (12.0f);
        g.setColour (colours::well);
        g.fillRoundedRectangle (bar, 5.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, shown / 24.0f);
        if (frac > 0.0f)
        {
            const auto fillBar = bar.withTrimmedLeft (bar.getWidth() * (1.0f - frac));
            g.setColour (accent.withAlpha (0.2f));
            g.fillRoundedRectangle (fillBar.expanded (2.0f, 3.0f), 7.0f);
            g.setGradientFill (juce::ColourGradient (accent.brighter (0.3f), fillBar.getX(), 0, accent, fillBar.getRight(), 0, false));
            g.fillRoundedRectangle (fillBar, 5.0f);
        }
        const float holdX = bar.getRight() - bar.getWidth() * juce::jlimit (0.0f, 1.0f, hold / 24.0f);
        g.setColour (colours::text);
        g.fillRect (juce::Rectangle<float> (holdX - 1.0f, bar.getY() - 2.0f, 2.0f, bar.getHeight() + 4.0f));

        g.setColour (colours::textFaint);
        g.setFont (juce::FontOptions (11.0f));
        auto scale = c.removeFromTop (16.0f);
        for (int db : { 24, 18, 12, 6, 0 })
            g.drawText (juce::String (-db), juce::Rectangle<float> (bar.getRight() - bar.getWidth() * (float) db / 24.0f - 15.0f, scale.getY() + 2.0f, 30.0f, 13.0f),
                        juce::Justification::centred);
    }

private:
    void timerCallback() override
    {
        const float gr = processor.getCompGainReductionDb();
        shown = gr > shown ? gr : shown * 0.85f + gr * 0.15f;     // sobe rapido, desce suave (legivel)
        if (gr >= hold) { hold = gr; holdTicks = 45; }
        else if (--holdTicks <= 0) hold = std::max (0.0f, hold - 0.5f);
        repaint();
    }

    GuitarProcessor& processor;
    juce::Colour accent;
    float shown = 0.0f, hold = 0.0f;
    int holdTicks = 0;
};
} // namespace timbre
