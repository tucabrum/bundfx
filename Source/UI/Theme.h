#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/Params.h"

namespace timbre
{
namespace colours
{
    // Visual "premium escuro": superficies em degrade com relevo, cor so onde ha sinal.
    const juce::Colour background { 0xff121418 };
    const juce::Colour bgGlow     { 0xff262a31 };
    const juce::Colour bgEdge     { 0xff0d0e11 };
    const juce::Colour surface    { 0xff1b1d22 };
    const juce::Colour panel      { 0xff1f2228 };
    const juce::Colour raised     { 0xff2a2e35 };
    const juce::Colour outline    { 0xff34383f };
    const juce::Colour track      { 0xff2c3038 };
    const juce::Colour well       { 0xff0f1114 };
    const juce::Colour text       { 0xffe9eaec };
    const juce::Colour textDim    { 0xff9aa0aa };
    const juce::Colour textFaint  { 0xff6c717a };
    const juce::Colour neutral    { 0xffaab0ba };
    const juce::Colour record     { 0xffff5b4d };
    const juce::Colour good       { 0xff3ecf8e };
    const juce::Colour abOn       { 0xffe5533d };
    const juce::Colour scene      { 0xffb18cff };

    inline juce::Colour forModule (ModuleId m)
    {
        switch (m)
        {
            case ModuleId::pitch:  return juce::Colour (0xff4fd1c5);
            case ModuleId::comp:   return juce::Colour (0xff6f8dff);
            case ModuleId::wah:    return juce::Colour (0xffb4e05a);
            case ModuleId::od:     return juce::Colour (0xfff2c94c);
            case ModuleId::drive:  return juce::Colour (0xffff7a3d);
            case ModuleId::amp:    return juce::Colour (0xffe5533d);
            case ModuleId::cab:    return juce::Colour (0xff9b8cff);
            case ModuleId::eq:     return juce::Colour (0xffd2d65c);
            case ModuleId::mod:    return juce::Colour (0xffe36fb4);
            case ModuleId::delay:  return juce::Colour (0xff3fb6e0);
            case ModuleId::reverb: return juce::Colour (0xff3ecf8e);
            case ModuleId::match:  return juce::Colour (0xfff08a5d);
            case ModuleId::special: return juce::Colour (0xffb39ddb);
            // segundas copias: a cor do original, mais clara (da para ver qual e qual na cadeia)
            case ModuleId::delay2: case ModuleId::mod2: case ModuleId::eq2:
                return forModule (baseModule (m)).interpolatedWith (juce::Colours::white, 0.35f);
            default: break;
        }
        return neutral;
    }

    /** Gradiente da marca (o mesmo do logo antigo): laranja, vermelho, roxo, rosa, azul, verde. */
    inline juce::ColourGradient brand (float x1, float x2, float y = 0.0f, float alpha = 1.0f)
    {
        const juce::uint32 stops[] = { 0xfff2a33a, 0xffe8604c, 0xff9b87f5, 0xffe36fb4, 0xff3db7dc, 0xff4cc38a };
        juce::ColourGradient g (juce::Colour (stops[0]).withMultipliedAlpha (alpha), x1, y, juce::Colour (stops[5]).withMultipliedAlpha (alpha), x2, y, false);
        for (int i = 1; i < 5; ++i) g.addColour ((double) i / 5.0, juce::Colour (stops[i]).withMultipliedAlpha (alpha));
        return g;
    }
}

namespace fonts
{
    /** Titulos e logo: Bahnschrift (vem com o Windows 10/11); sem ela, a fonte padrao. */
    inline juce::FontOptions heading (float size, bool bold = true)
    {
        return juce::FontOptions ("Bahnschrift", size, bold ? juce::Font::bold : juce::Font::plain);
    }
    inline juce::FontOptions caps (float size) { return juce::FontOptions (size, juce::Font::bold).withKerningFactor (0.14f); }
}

namespace draw
{
    /** Sombra suave embaixo de um retangulo arredondado (camadas translucidas, sem imagem). */
    inline void shadow (juce::Graphics& g, juce::Rectangle<float> r, float radius, float dy = 6.0f, float spread = 10.0f, float strength = 0.5f)
    {
        constexpr int layers = 5;
        for (int i = layers; i >= 1; --i)
        {
            const float t = (float) i / (float) layers;
            g.setColour (juce::Colours::black.withAlpha (strength * 0.16f * (1.0f - t * 0.7f)));
            g.fillRoundedRectangle (r.translated (0.0f, dy * t).expanded (spread * t), radius + spread * t);
        }
    }

    /** Brilho (glow) em volta de uma forma: tracos largos e translucidos da mesma cor. */
    inline void glowStroke (juce::Graphics& g, const juce::Path& path, juce::Colour c, float width, float amount = 1.0f)
    {
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (c.withMultipliedAlpha (0.07f * amount * (float) (4 - i)));
            g.strokePath (path, juce::PathStrokeType (width * (1.0f + (float) i * 1.1f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    inline void glowDot (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float spread = 6.0f)
    {
        for (int i = 4; i >= 1; --i)
        {
            g.setColour (c.withAlpha (0.06f * (float) (5 - i)));
            g.fillEllipse (r.expanded (spread * (float) i / 4.0f));
        }
        g.setColour (c);
        g.fillEllipse (r);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillEllipse (r.reduced (r.getWidth() * 0.3f).translated (-r.getWidth() * 0.08f, -r.getHeight() * 0.1f));
    }

    /** Mesmo ponto luminoso, pelo centro e raio. */
    inline void glowDot (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour c)
    {
        glowDot (g, juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), c, radius * 1.2f);
    }

    /** Superficie com relevo: degrade diagonal, borda e um fio de luz no topo. */
    inline void raisedSurface (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour top, juce::Colour bottom,
                               juce::Colour border = colours::outline)
    {
        g.setGradientFill (juce::ColourGradient (top, r.getX(), r.getY(), bottom, r.getRight() * 0.4f + r.getX() * 0.6f, r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);
        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawLine (r.getX() + radius, r.getY() + 1.5f, r.getRight() - radius, r.getY() + 1.5f, 1.0f);
    }

    /** Marca do BundFx: o corpo do gato (o traco com a onda no meio) e, em cima do lado esquerdo,
        o topo da cabeca de um gato persa (orelhas) - versao "Minimo". Os olhos fechados vao em
        logoFeatures(), com traco mais fino. */
    inline const juce::Path& logoMark()
    {
        static const juce::Path p = []
        {
            auto body = juce::Drawable::parseSVGPath (
                "M6,8 C5,40 11,80 44,82 C70,84 86,80 98,72 C106,66 110,46 118,46 C126,46 128,70 136,70 "
                "C144,70 146,50 154,52 C162,54 160,68 172,69 C186,71 205,71 223,69 C251,65 268,50 273,12");
            body.addPath (juce::Drawable::parseSVGPath ("M16,-24 L22,-58 L44,-44 Q62,-50 80,-44 L102,-58 L108,-24"));
            return body;
        }();
        return p;
    }
    inline const juce::Path& logoFeatures()
    {
        static const juce::Path p = juce::Drawable::parseSVGPath ("M39,-24 Q47,-17 55,-24 M69,-24 Q77,-17 85,-24");
        return p;
    }

    inline void logo (juce::Graphics& g, juce::Rectangle<float> area, float strokeWidth, bool glow = true)
    {
        auto path = logoMark();
        auto eyes = logoFeatures();
        const auto fit = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                             .getTransformToFit (path.getBounds(), area.reduced (strokeWidth));
        path.applyTransform (fit);
        eyes.applyTransform (fit);
        const float eyeWidth = strokeWidth * 0.7f;
        const auto b = path.getBounds();
        if (glow)
            for (int i = 3; i >= 1; --i)
            {
                g.setGradientFill (colours::brand (b.getX(), b.getRight(), b.getCentreY(), 0.07f * (float) (4 - i)));
                g.strokePath (path, juce::PathStrokeType (strokeWidth * (1.0f + (float) i), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.strokePath (eyes, juce::PathStrokeType (eyeWidth * (1.0f + (float) i), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        g.setGradientFill (colours::brand (b.getX(), b.getRight(), b.getCentreY()));
        g.strokePath (path, juce::PathStrokeType (strokeWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath (eyes, juce::PathStrokeType (eyeWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

/** Visual premium escuro: knobs metalicos com arco colorido, botoes em relevo, brilho nas cores ativas. */
class BundLookAndFeel : public juce::LookAndFeel_V4
{
public:
    BundLookAndFeel()
    {
        using namespace colours;
        setDefaultSansSerifTypefaceName ("Segoe UI");

        setColour (juce::ResizableWindow::backgroundColourId, background);
        setColour (juce::DocumentWindow::backgroundColourId, background);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextButton::buttonColourId, raised);
        setColour (juce::TextButton::buttonOnColourId, raised.brighter (0.15f));
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, text);
        setColour (juce::ComboBox::backgroundColourId, raised);
        setColour (juce::ComboBox::outlineColourId, outline);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, textDim);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, raised.brighter (0.1f));
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, text);
        setColour (juce::ToggleButton::tickDisabledColourId, textDim);
        setColour (juce::TextEditor::backgroundColourId, surface);
        setColour (juce::TextEditor::outlineColourId, outline);
        setColour (juce::TextEditor::focusedOutlineColourId, neutral);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, outline);
        setColour (juce::ListBox::backgroundColourId, surface);
        setColour (juce::ScrollBar::thumbColourId, outline);
        setColour (juce::Slider::rotarySliderFillColourId, neutral);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);

        auto scheme = getDarkColourScheme();
        scheme.setUIColour (ColourScheme::windowBackground, background);
        scheme.setUIColour (ColourScheme::widgetBackground, raised);
        scheme.setUIColour (ColourScheme::menuBackground, panel);
        scheme.setUIColour (ColourScheme::outline, outline);
        scheme.setUIColour (ColourScheme::defaultText, text);
        scheme.setUIColour (ColourScheme::defaultFill, neutral);
        scheme.setUIColour (ColourScheme::highlightedText, text);
        scheme.setUIColour (ColourScheme::highlightedFill, raised.brighter (0.2f));
        scheme.setUIColour (ColourScheme::menuText, text);
        setColourScheme (scheme);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float lineW = juce::jmax (3.0f, radius * 0.10f);
        const float arcR = radius - lineW * 0.5f;
        const float angle = startAngle + pos * (endAngle - startAngle);
        const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
        const bool enabled = slider.isEnabled();

        // trilho escuro "cavado"
        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (colours::well);
        g.strokePath (track, juce::PathStrokeType (lineW + 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colour (0xff1c1f24));
        g.strokePath (track, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // arco do valor, com brilho
        if (pos > 0.001f)
        {
            juce::Path value;
            value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, angle, true);
            const auto c = enabled ? accent : colours::textFaint;
            if (enabled) draw::glowStroke (g, value, c, lineW, 1.2f);
            g.setColour (c);
            g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // tampa metalica
        const float bodyR = arcR - lineW * 1.9f;
        const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (body.translated (0.0f, 3.0f).expanded (2.0f));
        juce::ColourGradient metal (juce::Colour (0xff5a606b), centre.x - bodyR * 0.35f, centre.y - bodyR * 0.55f,
                                    juce::Colour (0xff15171b), centre.x + bodyR * 0.4f, centre.y + bodyR, true);
        metal.addColour (0.45, juce::Colour (0xff2c3037));
        g.setGradientFill (metal);
        g.fillEllipse (body);
        const bool hot = slider.isMouseOverOrDragging() && enabled;
        g.setColour (hot ? accent.withAlpha (0.55f) : juce::Colour (0xff0b0c0e));
        g.drawEllipse (body, hot ? 1.4f : 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (body.reduced (1.5f), 1.0f);

        // ponteiro
        const juce::Point<float> tip (centre.x + std::sin (angle) * bodyR * 0.80f, centre.y - std::cos (angle) * bodyR * 0.80f);
        const juce::Point<float> inner (centre.x + std::sin (angle) * bodyR * 0.36f, centre.y - std::cos (angle) * bodyR * 0.36f);
        juce::Path pointer;
        pointer.startNewSubPath (inner);
        pointer.lineTo (tip);
        g.setColour (enabled ? juce::Colours::white : colours::textDim);
        g.strokePath (pointer, juce::PathStrokeType (juce::jmax (2.2f, lineW * 0.62f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0, 0, style, slider);
            return;
        }
        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const auto groove = r.withSizeKeepingCentre (r.getWidth(), 5.0f);
        g.setColour (colours::well);
        g.fillRoundedRectangle (groove, 2.5f);
        const auto accent = slider.findColour (juce::Slider::trackColourId);
        auto fill = groove.withRight (sliderPos);
        g.setColour (accent.withAlpha (0.25f));
        g.fillRoundedRectangle (fill.expanded (0.0f, 2.0f), 4.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (fill, 2.5f);
        const auto thumb = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ sliderPos, r.getCentreY() });
        juce::ColourGradient metal (juce::Colour (0xff6a707b), thumb.getX(), thumb.getY(), juce::Colour (0xff1d2025), thumb.getRight(), thumb.getBottom(), false);
        g.setGradientFill (metal);
        g.fillEllipse (thumb);
        g.setColour (juce::Colour (0xff0b0c0e));
        g.drawEllipse (thumb, 1.0f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                               bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const float radius = 8.0f;
        if (b.getToggleState())
        {
            auto c = b.findColour (juce::TextButton::buttonOnColourId).withAlpha (1.0f);
            if (down) c = c.darker (0.1f);
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (c.withAlpha (0.07f * (float) (4 - i)));
                g.fillRoundedRectangle (r.expanded (2.5f * (float) i), radius + 2.5f * (float) i);
            }
            g.setGradientFill (juce::ColourGradient (c.brighter (0.18f), 0, r.getY(), c.darker (0.22f), 0, r.getBottom(), false));
            g.fillRoundedRectangle (r, radius);
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.drawLine (r.getX() + radius, r.getY() + 1.5f, r.getRight() - radius, r.getY() + 1.5f, 1.0f);
            return;
        }

        auto top = juce::Colour (0xff2a2e35), bottom = juce::Colour (0xff1f2228);
        if (bg != colours::raised) { top = bg.brighter (0.12f); bottom = bg.darker (0.15f); }
        if (down)             { top = top.darker (0.1f); bottom = bottom.darker (0.1f); }
        else if (highlighted) { top = top.brighter (0.08f); bottom = bottom.brighter (0.08f); }
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0.0f, 2.0f), radius);
        g.setGradientFill (juce::ColourGradient (top, 0, r.getY(), bottom, 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);
        g.setColour (highlighted ? juce::Colour (0xff474d57) : juce::Colour (0xff363b44));
        g.drawRoundedRectangle (r, radius, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawLine (r.getX() + radius, r.getY() + 1.5f, r.getRight() - radius, r.getY() + 1.5f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::FontOptions (juce::jmin (15.0f, (float) h * 0.5f)); }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.fillRoundedRectangle (r.translated (0.0f, 2.0f), 8.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff23262c), 0, 0, juce::Colour (0xff1a1c21), 0, (float) h, false));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (box.hasKeyboardFocus (false) || box.isMouseOver (true) ? juce::Colour (0xff4a505a) : juce::Colour (0xff363b44));
        g.drawRoundedRectangle (r, 8.0f, 1.0f);

        juce::Path arrow;
        const float ax = (float) w - 18.0f, ay = (float) h * 0.5f;
        arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
        arrow.lineTo (ax, ay + 2.5f);
        arrow.lineTo (ax + 4.0f, ay - 2.0f);
        g.setColour (colours::textDim);
        g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        // "textRightInset": espaco reservado a direita (o icone de captador da caixa de presets)
        const int inset = (int) box.getProperties().getWithDefault ("textRightInset", 0);
        label.setBounds (10, 1, box.getWidth() - 34 - inset, box.getHeight() - 2);
        label.setFont (juce::FontOptions (15.0f));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (15.0f); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions (15.0f); }
};

} // namespace timbre
