#pragma once

#include "Theme.h"
#include "../Engine/Pickup.h"

namespace timbre
{

namespace draw
{
    /** Icone do captador: o formato (1 barra = single coil, 2 = humbucker, barra larga = P90,
        contorno = tanto faz) e tres pontinhos em pe (braco em cima, ponte embaixo) com as
        posicoes recomendadas acesas. Cabe num quadrado da altura de r. */
    inline void pickup (juce::Graphics& g, juce::Rectangle<float> r, const Pickup& p, juce::Colour lit, juce::Colour dim)
    {
        const float h = r.getHeight();
        const float bodyH = h * 0.82f, barW = h * 0.2f, gap = h * 0.1f, dot = h * 0.22f, dotGap = h * 0.08f;
        float bodyW = barW;
        if (p.type == Pickup::humbucker) bodyW = barW * 2.0f + gap;
        if (p.type == Pickup::p90 || p.type == Pickup::either) bodyW = barW * 1.8f;
        const float total = bodyW + h * 0.28f + dot;
        auto area = juce::Rectangle<float> (total, h).withCentre (r.getCentre());

        auto body = area.removeFromLeft (bodyW).withSizeKeepingCentre (bodyW, bodyH);
        const float round = barW * 0.45f;
        g.setColour (lit);
        if (p.type == Pickup::humbucker)
        {
            g.fillRoundedRectangle (body.removeFromLeft (barW), round);
            g.fillRoundedRectangle (body.removeFromRight (barW), round);
        }
        else if (p.type == Pickup::either)
        {
            g.drawRoundedRectangle (body.reduced (h * 0.04f), round, juce::jmax (1.0f, h * 0.07f));
        }
        else
        {
            g.fillRoundedRectangle (body, round);
        }

        auto dots = area.removeFromRight (dot).withSizeKeepingCentre (dot, dot * 3.0f + dotGap * 2.0f);
        for (const int pos : { Pickup::neck, Pickup::middle, Pickup::bridge })
        {
            const auto d = dots.removeFromTop (dot);
            dots.removeFromTop (dotGap);
            if (p.positions & pos) { g.setColour (lit); g.fillEllipse (d); }
            else { g.setColour (dim); g.drawEllipse (d.reduced (h * 0.03f), juce::jmax (0.8f, h * 0.05f)); }
        }
    }
}

/** O icone ao lado do nome do preset. Clique (direito ou esquerdo) abre o menu para escolher. */
class PickupBadge : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onMenu;

    /** guitar: a guitarra de quem toca (ou nullptr): o icone mostra a posicao equivalente dela. */
    void setPickup (const Pickup& p, const juce::String& sceneName, const GuitarLayout* guitar)
    {
        pickup = p;
        juce::String tip;
        if (p.isSet())
        {
            tip = "Best with: " + p.describe() + (sceneName.isNotEmpty() ? " (scene \"" + sceneName + "\")" : juce::String());
            if (guitar != nullptr)
            {
                const auto s = guitar->suggest (p);
                pickup = s.sounds;
                tip << "\nOn your guitar (" << guitar->name << "): " << s.text << ".";
                if (s.hint.isNotEmpty()) tip << "\n" << s.hint;
            }
            tip << "\nClick to change the recommended pickup or set your guitar.";
        }
        else tip = "No recommended pickup. Click to set one for this preset, or to set your guitar.";
        setTooltip (tip);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (18.0f, 18.0f);
        if (pickup.isSet())
        {
            const bool hot = isMouseOver();
            draw::pickup (g, r, pickup, hot ? colours::text : colours::textDim, colours::textFaint.withAlpha (hot ? 0.9f : 0.6f));
        }
        else if (isMouseOver())
        {
            // sem recomendacao: so um fantasma ao passar o mouse, para dar para descobrir o menu
            Pickup ghost; ghost.type = Pickup::single; ghost.positions = 0;
            draw::pickup (g, r, ghost, colours::textFaint.withAlpha (0.6f), colours::textFaint.withAlpha (0.6f));
        }
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { if (onMenu) onMenu(); }

private:
    Pickup pickup;
};

} // namespace timbre
