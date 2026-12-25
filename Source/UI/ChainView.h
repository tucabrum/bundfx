#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"

namespace timbre
{
/** O que esta selecionado na cadeia: entrada, saida ou um dos blocos. */
struct Selection
{
    enum class Kind { input, output, module };
    Kind kind = Kind::module;
    ModuleId module = ModuleId::amp;

    bool operator== (const Selection& o) const { return kind == o.kind && (kind != Kind::module || module == o.module); }
    bool operator!= (const Selection& o) const { return ! (*this == o); }
};

/** Resumo do ajuste de um bloco ("Digital  340 ms"), usado na cadeia e no modo palco. */
inline juce::String moduleSubtitle (GuitarProcessor& processor, ModuleId m)
{
    // Delay 2/Mod 2/EQ 2 leem os seus proprios parametros (dly2_*, ...) com o mesmo codigo do original
    auto choiceText = [&processor, m] (const juce::String& id)
    {
        if (auto* param = processor.apvts.getParameter (paramFor (m, id))) return param->getCurrentValueAsText();
        return juce::String();
    };
    auto value = [&processor, m] (const juce::String& id) { return processor.apvts.getRawParameterValue (paramFor (m, id))->load(); };

    switch (baseModule (m))
    {
        case ModuleId::drive:  return choiceText (ids::drvType);
        case ModuleId::od:     return choiceText (ids::odType);
        case ModuleId::amp:
        {
            if ((int) value (ids::ampChannel) != (int) AmpModule::Channel::capture) return choiceText (ids::ampChannel);
            const auto st = processor.getCaptureStatus();
            if (st.loading) return juce::String ("Loading capture...");
            if (st.loaded) return juce::File (processor.getAmpCapturePath()).getFileNameWithoutExtension();
            return juce::String ("No capture (Crunch)");
        }
        case ModuleId::cab:
        {
            const int model = (int) value (ids::cabModel);
            if (model == CabModule::kUserModel)
            {
                const juce::File f (processor.getCabUserIrPath());
                return f.existsAsFile() ? f.getFileNameWithoutExtension() : juce::String ("User IR");
            }
            return cabModelNames()[model];
        }
        case ModuleId::delay:  return choiceText (ids::dlyMode) + "  " + juce::String (juce::roundToInt (value (ids::dlyTime))) + " ms"
                                      + (value (ids::dlyDuck) >= 0.5f ? juce::String ("  duck") : juce::String());
        case ModuleId::reverb: return choiceText (ids::revType) + "  " + juce::String (value (ids::revDecay), 1) + " s";
        case ModuleId::comp:
        {
            const float gr = processor.getCompGainReductionDb();
            return "Sustain " + juce::String (value (ids::cmpSustain), 1) + (processor.apvts.getRawParameterValue (bypassParamId (m))->load() > 0.5f && gr > 0.5f ? "  -" + juce::String (gr, 0) + " dB" : juce::String());
        }
        case ModuleId::eq:
        {
            // mostra as duas bandas mais alteradas, ou "Flat"
            const std::pair<const char*, juce::String> bands[] = { { "Lo", ids::eqLow }, { "LoMid", ids::eqLowMid }, { "Mid", ids::eqMid },
                                                                 { "HiMid", ids::eqHighMid }, { "Hi", ids::eqHigh } };
            std::vector<std::pair<float, juce::String>> changed;
            for (const auto& [label, id] : bands)
            {
                const float v = value (id);
                if (std::abs (v) >= 0.5f) changed.push_back ({ std::abs (v), juce::String (label) + (v > 0 ? " +" : " ") + juce::String (v, 0) });
            }
            if (changed.empty()) return "Flat";
            std::sort (changed.begin(), changed.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            return changed[0].second + (changed.size() > 1 ? "  " + changed[1].second : juce::String());
        }
        case ModuleId::pitch:
        {
            const int mode = (int) value (ids::pitMode);
            if (mode == 0) return value (ids::pitUp) > 1.0f && value (ids::pitSub) > 1.0f ? juce::String ("Oct -1/+1") : (value (ids::pitUp) > 1.0f ? juce::String ("Oct +1") : juce::String ("Oct -1"));
            if (mode == 1) { const int st = juce::roundToInt (value (ids::pitSemis)); return juce::String (st > 0 ? "+" : "") + juce::String (st) + " st"; }
            if (mode == 4)
            {
                const int to = juce::roundToInt (value (ids::pitBendTo));
                return "Whammy " + juce::String (to > 0 ? "+" : "") + juce::String (to) + "  " + juce::String (juce::roundToInt (value (ids::pitBend))) + "%";
            }
            if (mode == 3)
            {
                if (PitchModule::intervalIgnoresKey ((int) value (ids::pitInterval)))
                    return "Harm " + choiceText (ids::pitInterval).replace (" (any key)", "");
                return "Harm " + choiceText (ids::pitInterval) + "  " + choiceText (ids::pitKey) + (value (ids::pitScale) > 0.5f ? "m" : "");
            }
            return "Detune " + juce::String (value (ids::pitCents), 0) + " c";
        }
        case ModuleId::wah:    return choiceText (ids::wahMode);
        case ModuleId::special:
            switch ((int) value (ids::spcMode))
            {
                case 0:  return "Slow Gear  " + juce::String (juce::roundToInt (value (ids::spcRise))) + " ms";
                case 1:  return "Defretter";
                case 2:  return "Lo-fi  wow " + juce::String (value (ids::spcWow), 1);
                case 3:  return "Acoustic  body " + juce::String (value (ids::spcBody), 1);
                case 4:  return "Sitar  buzz " + juce::String (value (ids::spcBuzz), 1);
                case 6:  return value (ids::spcCarrier) > 0.5f ? "Ring Mod  note x" + juce::String (value (ids::spcRatio), 2)
                                                               : "Ring Mod  " + juce::String (juce::roundToInt (value (ids::spcFreq))) + " Hz";
                default: return "Freeze";
            }
        case ModuleId::match:
        {
            if (processor.isComparing()) return "Hearing reference";
            tonematch::Curve c;
            if (! processor.getMatchCurve (c)) return "No reference";
            const juce::File ref (processor.getMatchInfo().upToFirstOccurrenceOf ("|", false, false));
            return juce::String (juce::roundToInt (value (ids::matchAmount))) + "%  " + ref.getFileNameWithoutExtension();
        }
        case ModuleId::mod:
            if ((int) value (ids::modMode) == 9)   // Pattern tremolo: padrao + BPM
                return choiceText (ids::modPattern) + "  " + juce::String (juce::roundToInt (value (ids::modRate) * 60.0f)) + " BPM";
            return choiceText (ids::modMode).replace (" tremolo", " trem") + "  " + juce::String (value (ids::modRate), value (ids::modRate) < 10.0f ? 1 : 0) + " Hz";
        default: break;
    }
    return {};
}

/** Cadeia de sinal horizontal: [Entrada] -> blocos arrastaveis -> [Saida]. */
class ChainView : public juce::Component
{
public:
    explicit ChainView (GuitarProcessor& p) : processor (p) {}

    std::function<void (Selection)> onSelect;
    std::function<void (bool)> onHideBypassedChanged;
    /** Clique direito num bloco (menu de MIDI learn). */
    std::function<void (ModuleId)> onBlockMenu;

    void setSelection (Selection s) { selection = s; repaint(); }
    Selection getSelection() const { return selection; }

    /** Esconde da cadeia os blocos desligados (o selecionado continua visivel ate escolher outro). */
    void setHideBypassed (bool shouldHide) { hideBypassed = shouldHide; repaint(); }
    bool isHidingBypassed() const { return hideBypassed; }

    void setMeterLevels (float in, float out, bool gateOpen)
    {
        inLevel = in; outLevel = out; gateIsOpen = gateOpen;
        repaint (inRect.toNearestInt().expanded (2));
        repaint (outRect.toNearestInt().expanded (2));

        // o bloco Comp mostra a reducao de ganho ao vivo
        for (size_t slot = 0; slot < shown.size() && slot < slotRects.size(); ++slot)
            if (shown[slot] == ModuleId::comp && ! dragging)
                repaint (slotRects[slot].toNearestInt().expanded (2));
    }

    void paint (juce::Graphics& g) override
    {
        layout();
        const auto vis = visualOrder();
        const int n = (int) vis.size();

        // cabecalho: titulo e o botao de esconder/mostrar blocos desligados
        g.setColour (colours::textFaint);
        g.setFont (fonts::caps (10.0f));
        g.drawText ("SIGNAL CHAIN", headerRect, juce::Justification::centredLeft);
        {
            const bool hot = chipHover;
            g.setColour (hideBypassed ? juce::Colour (0xff2a2e35) : juce::Colour (0xff1d2025));
            g.fillRoundedRectangle (chipRect, chipRect.getHeight() * 0.5f);
            g.setColour (hot ? juce::Colour (0xff5a606b) : juce::Colour (0xff363b44));
            g.drawRoundedRectangle (chipRect.reduced (0.5f), chipRect.getHeight() * 0.5f, 1.0f);
            g.setColour (hot ? colours::text : colours::neutral);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (chipText(), chipRect, juce::Justification::centred);
        }

        // "cabo" do sinal: passa por tras dos blocos com as cores da cadeia, na ordem atual
        const float cy = inRect.getCentreY();
        {
            juce::ColourGradient cable (colours::neutral, inRect.getRight(), cy, colours::neutral, outRect.getX(), cy, false);
            const float span = outRect.getX() - inRect.getRight();
            for (int i = 0; i < n; ++i)
            {
                const auto m = vis[(size_t) i];
                const auto c = isOn (m) ? colours::forModule (m) : colours::textFaint;
                cable.addColour (juce::jlimit (0.001, 0.999, (double) ((slotRects[(size_t) i].getCentreX() - inRect.getRight()) / span)), c);
            }
            juce::Path line;
            line.startNewSubPath (inRect.getRight(), cy);
            line.lineTo (outRect.getX(), cy);
            for (int i = 3; i >= 1; --i)
            {
                auto glow = cable;
                for (int k = 0; k < glow.getNumColours(); ++k) glow.setColour (k, glow.getColour (k).withAlpha (0.06f * (float) (4 - i)));
                g.setGradientFill (glow);
                g.strokePath (line, juce::PathStrokeType (2.0f + 3.0f * (float) i));
            }
            auto core = cable;
            for (int k = 0; k < core.getNumColours(); ++k) core.setColour (k, core.getColour (k).withAlpha (0.6f));
            g.setGradientFill (core);
            g.strokePath (line, juce::PathStrokeType (2.0f));
        }

        drawIoBlock (g, inRect, "INPUT", inLevel, Selection { Selection::Kind::input }, true);
        drawIoBlock (g, outRect, "OUTPUT", outLevel, Selection { Selection::Kind::output }, false);

        if (n == 0)
        {
            g.setColour (colours::textFaint);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText ("All blocks are off. Click \"" + chipText() + "\" to show them.", blockArea, juce::Justification::centred);
        }

        // blocos (o arrastado e desenhado por ultimo, por cima)
        for (int slot = 0; slot < n; ++slot)
        {
            const auto m = vis[(size_t) slot];
            if (dragging && m == dragModule) continue;
            drawModule (g, slotRects[(size_t) slot], m, false);
        }

        if (dragging && n > 0)
        {
            auto r = slotRects[0].withX (dragX - dragGrabOffset).translated (0.0f, -6.0f);
            draw::shadow (g, r, 12.0f, 14.0f, 14.0f, 1.0f);
            drawModule (g, r, dragModule, true);
        }
    }

    void resized() override { layout(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        layout();
        pressedModule.reset();
        const auto pos = e.position;

        if (chipRect.contains (pos))
        {
            hideBypassed = ! hideBypassed;
            repaint();
            if (onHideBypassedChanged) onHideBypassedChanged (hideBypassed);
            return;
        }
        if (inRect.contains (pos))  { select ({ Selection::Kind::input }); return; }
        if (outRect.contains (pos)) { select ({ Selection::Kind::output }); return; }

        for (size_t slot = 0; slot < shown.size(); ++slot)
        {
            const auto r = slotRects[slot];
            if (! r.contains (pos)) continue;

            const auto m = shown[slot];
            if (e.mods.isPopupMenu())
            {
                if (onBlockMenu) onBlockMenu (m);
                return;
            }
            if (powerRect (r).expanded (6.0f).contains (pos))
            {
                toggleBypass (m);
                return;
            }

            pressedModule = m;
            dragGrabOffset = pos.x - r.getX();
            select ({ Selection::Kind::module, m });
            return;
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! pressedModule.has_value()) return;
        if (! dragging && e.getDistanceFromDragStart() < 6) return;

        dragging = true;
        dragModule = *pressedModule;
        dragX = e.position.x;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging)
        {
            // so os blocos visiveis trocam de lugar; os escondidos ficam onde estavam na cadeia
            const auto newVisible = visualOrder();
            auto full = processor.getOrder();
            size_t k = 0;
            for (auto& m : full)
                if (std::find (shown.begin(), shown.end(), m) != shown.end() && k < newVisible.size())
                    m = newVisible[k++];
            processor.setOrder (full);
            dragging = false;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            repaint();
        }
        pressedModule.reset();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        layout();
        bool overPower = false;
        for (auto& r : slotRects)
            if (powerRect (r).expanded (6.0f).contains (e.position)) overPower = true;
        const bool overChip = chipRect.contains (e.position);
        if (overChip != chipHover) { chipHover = overChip; repaint (chipRect.toNearestInt().expanded (2)); }
        setMouseCursor (overPower || overChip ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (chipHover) { chipHover = false; repaint (chipRect.toNearestInt().expanded (2)); }
    }

private:
    void select (Selection s)
    {
        selection = s;
        repaint();
        if (onSelect) onSelect (s);
    }

    bool isOn (ModuleId m) const
    {
        if (auto* v = processor.apvts.getRawParameterValue (bypassParamId (m))) return v->load() > 0.5f;
        return false;
    }

    void toggleBypass (ModuleId m)
    {
        if (auto* param = processor.apvts.getParameter (bypassParamId (m)))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (isOn (m) ? 0.0f : 1.0f);
            param->endChangeGesture();
        }
        repaint();
    }

    juce::String chipText() const
    {
        if (! hideBypassed) return "Hide unused";
        return hiddenCount > 0 ? "Show all  (+" + juce::String (hiddenCount) + ")" : juce::String ("Show all");
    }

    /** Blocos exibidos, na ordem da cadeia: todos, ou so os ligados (mais o selecionado). */
    void computeShown()
    {
        shown.clear();
        for (const auto m : processor.getOrder())
        {
            const bool keep = ! hideBypassed || isOn (m)
                              || (selection.kind == Selection::Kind::module && selection.module == m)
                              || (dragging && m == dragModule);
            if (keep) shown.push_back (m);
        }
        hiddenCount = kNumModules - (int) shown.size();
    }

    /** Ordem exibida: durante o arraste, o bloco arrastado ocupa o slot mais proximo do mouse. */
    std::vector<ModuleId> visualOrder() const
    {
        if (! dragging || shown.empty()) return shown;

        std::vector<ModuleId> rest;
        for (auto m : shown) if (m != dragModule) rest.push_back (m);

        const float centre = dragX - dragGrabOffset + slotRects[0].getWidth() * 0.5f;
        int target = (int) shown.size() - 1;
        for (size_t slot = 0; slot < slotRects.size(); ++slot)
            if (centre < slotRects[slot].getRight() + gap * 0.5f) { target = (int) slot; break; }

        rest.insert (rest.begin() + juce::jlimit (0, (int) rest.size(), target), dragModule);
        return rest;
    }

    void layout()
    {
        computeShown();
        auto b = getLocalBounds().toFloat().reduced (16.0f, 10.0f);
        headerRect = b.removeFromTop (22.0f);
        chipRect = headerRect.withLeft (headerRect.getRight() - 140.0f).reduced (0.0f, 1.0f);
        b.removeFromTop (8.0f);

        const float ioW = 74.0f;
        gap = 10.0f;
        inRect  = b.removeFromLeft (ioW);
        outRect = b.removeFromRight (ioW);
        b.removeFromLeft (gap + 4.0f);
        b.removeFromRight (gap + 4.0f);
        blockArea = b;

        // com poucos blocos visiveis eles ficam mais largos (ate um limite) e centralizados
        const int n = (int) shown.size();
        slotRects.assign ((size_t) n, {});
        if (n == 0) return;
        const float w = juce::jmin (180.0f, (b.getWidth() - gap * (float) (n - 1)) / (float) n);
        const float total = w * (float) n + gap * (float) (n - 1);
        const float x0 = b.getX() + (b.getWidth() - total) * 0.5f;
        for (int i = 0; i < n; ++i)
            slotRects[(size_t) i] = juce::Rectangle<float> (x0 + (float) i * (w + gap), b.getY(), w, b.getHeight());
    }

    static juce::Rectangle<float> powerRect (juce::Rectangle<float> block)
    {
        return { block.getRight() - 24.0f, block.getY() + 17.0f, 12.0f, 12.0f };
    }

    juce::String subtitleFor (ModuleId m) const { return moduleSubtitle (processor, m); }

    void drawModule (juce::Graphics& g, juce::Rectangle<float> r, ModuleId m, bool lifted)
    {
        const bool on = isOn (m);
        const bool selected = selection.kind == Selection::Kind::module && selection.module == m;
        const auto accent = colours::forModule (m);
        constexpr float radius = 12.0f;

        if (! lifted) draw::shadow (g, r, radius, 6.0f, 8.0f, 0.8f);
        if (selected)
            for (int i = 4; i >= 1; --i)
            {
                g.setColour (accent.withAlpha (0.055f * (float) (5 - i)));
                g.fillRoundedRectangle (r.expanded (3.0f * (float) i), radius + 3.0f * (float) i);
            }

        if (! on) g.beginTransparencyLayer (0.6f);
        draw::raisedSurface (g, r, radius, lifted ? juce::Colour (0xff30343c) : juce::Colour (0xff2a2e35), juce::Colour (0xff1a1c21),
                             selected ? accent : colours::outline);
        if (selected)
        {
            g.setColour (accent.withAlpha (0.8f));
            g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.6f);
        }

        // faixa de cor no topo
        auto band = r.reduced (10.0f, 0.0f).withHeight (3.0f).withY (r.getY());
        if (on)
        {
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (accent.withAlpha (0.08f * (float) (4 - i)));
                g.fillRoundedRectangle (band.expanded (0.0f, 1.5f * (float) i).withY (band.getY()), 2.0f);
            }
            g.setColour (accent);
        }
        else g.setColour (juce::Colour (0xff3a3e45));
        g.fillRoundedRectangle (band, 1.5f);

        // LED liga/desliga
        const auto pr = powerRect (r);
        if (on) draw::glowDot (g, pr, accent, 7.0f);
        else
        {
            g.setColour (colours::well);
            g.fillEllipse (pr);
            g.setColour (juce::Colour (0xff555a63));
            g.drawEllipse (pr.reduced (0.75f), 1.5f);
        }

        const bool compact = r.getWidth() < 118.0f;
        auto content = r.reduced (compact ? 11.0f : 13.0f, 15.0f);
        g.setColour (on ? colours::text : juce::Colour (0xff8a8f99));
        // nomes longos ("Distortion") diminuem a fonte ate caber, em vez de virar "Distorti..."
        // com todos os 14 blocos a mostra, nomes longos viram curtos ("Dist") em vez de "Distort..."
        const auto titleArea = content.removeFromTop (20.0f).withTrimmedRight (16.0f);
        auto titleFont = juce::Font (fonts::heading (compact ? 16.0f : 17.0f));
        juce::String title = moduleName (m);
        float textW = juce::GlyphArrangement::getStringWidth (titleFont, title);
        if (textW * 11.5f / titleFont.getHeight() > titleArea.getWidth())
        {
            title = m == ModuleId::od ? "OD" : m == ModuleId::drive ? "Dist" : title;
            textW = juce::GlyphArrangement::getStringWidth (titleFont, title);
        }
        if (textW > titleArea.getWidth())
            titleFont = titleFont.withHeight (juce::jmax (11.5f, titleFont.getHeight() * titleArea.getWidth() / textW));
        g.setFont (titleFont);
        g.drawText (title, titleArea, juce::Justification::centredLeft);
        content.removeFromTop (6.0f);
        g.setColour (colours::textDim);
        g.setFont (juce::FontOptions (compact ? 12.0f : 12.5f));
        g.drawFittedText (subtitleFor (m), content.removeFromTop (32.0f).toNearestInt(), juce::Justification::topLeft, 2, 0.9f);

        // "alca" de arrastar
        auto grip = r.withTrimmedTop (r.getHeight() - 18.0f).withSizeKeepingCentre (20.0f, 4.0f);
        g.setColour (juce::Colour (0xff4a4f58));
        for (int i = 0; i < 3; ++i)
            g.fillEllipse (grip.getX() + (float) i * 8.0f, grip.getY(), 3.0f, 3.0f);

        if (! on)
        {
            g.setColour (colours::textFaint);
            g.setFont (fonts::caps (10.0f));
            g.drawText ("BYPASS", r.reduced (compact ? 11.0f : 13.0f, 0.0f).withTrimmedBottom (26.0f).removeFromBottom (14.0f), juce::Justification::centredLeft);
            g.endTransparencyLayer();
        }
    }

    void drawIoBlock (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, float level,
                      Selection self, bool isInput)
    {
        const bool selected = selection == self;
        draw::shadow (g, r, 12.0f, 6.0f, 8.0f, 0.8f);
        draw::raisedSurface (g, r, 12.0f, juce::Colour (0xff2a2e35), juce::Colour (0xff1a1c21), selected ? colours::neutral : colours::outline);
        if (selected)
        {
            g.setColour (colours::neutral.withAlpha (0.7f));
            g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.6f);
        }

        auto c = r.reduced (10.0f, 12.0f);
        g.setColour (colours::textDim);
        g.setFont (fonts::caps (10.0f));
        g.drawText (title, c.removeFromTop (14.0f), juce::Justification::centred);

        // medidor vertical: verde -> amarelo -> vermelho ao longo da altura
        auto meter = c.withTrimmedTop (8.0f).withTrimmedBottom (22.0f).withSizeKeepingCentre (9.0f, c.getHeight() - 30.0f);
        g.setColour (colours::well);
        g.fillRoundedRectangle (meter.expanded (1.0f), 5.0f);

        const float db = gainToDb (level);
        const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        if (norm > 0.0f)
        {
            auto fill = meter.withTrimmedTop (meter.getHeight() * (1.0f - norm));
            juce::ColourGradient grad (colours::good, 0, meter.getBottom(), juce::Colour (0xffe5533d), 0, meter.getY(), false);
            grad.addColour (0.8, juce::Colour (0xffd2d65c));
            g.setColour ((db > -1.0f ? colours::record : colours::good).withAlpha (0.18f));
            g.fillRoundedRectangle (fill.expanded (3.0f, 2.0f), 6.0f);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (fill, 4.5f);
        }

        g.setColour (colours::textFaint);
        g.setFont (juce::FontOptions (11.0f));
        const juce::String label = isInput ? (gateIsOpen ? "gate open" : "gate closed")
                                           : (level > 0.0001f ? juce::String (db, 1) + " dB" : juce::String ("-inf"));
        g.drawText (label, r.removeFromBottom (24.0f), juce::Justification::centred);
    }

    GuitarProcessor& processor;
    Selection selection { Selection::Kind::module, ModuleId::amp };

    juce::Rectangle<float> inRect, outRect;
    std::vector<juce::Rectangle<float>> slotRects;
    std::vector<ModuleId> shown;
    juce::Rectangle<float> headerRect, chipRect, blockArea;
    bool hideBypassed = false, chipHover = false;
    int hiddenCount = 0;
    float gap = 26.0f;

    std::optional<ModuleId> pressedModule;
    bool dragging = false;
    ModuleId dragModule = ModuleId::drive;
    float dragX = 0.0f, dragGrabOffset = 0.0f;

    float inLevel = 0.0f, outLevel = 0.0f;
    bool gateIsOpen = true;
};
} // namespace timbre
