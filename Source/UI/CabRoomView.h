#pragma once

#include "Theme.h"
#include "../Engine/GuitarProcessor.h"

namespace timbre
{
/** A "sala" do gabinete: o falante em 3D com os microfones (arraste para mudar a posicao no cone
    e a distancia da tela) e, ao lado, a planta da sala com o par de mics de ambiente. */
class CabRoomView : public juce::Component,
                    private juce::Timer
{
public:
    CabRoomView (GuitarProcessor& p, juce::Colour accentColour) : processor (p), accent (accentColour)
    {
        using APVTS = juce::AudioProcessorValueTreeState;
        auto setupBox = [this] (juce::ComboBox& box, const juce::String& id, std::unique_ptr<APVTS::ComboBoxAttachment>& att)
        {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.apvts.getParameter (id)))
                box.addItemList (choice->choices, 1);
            addAndMakeVisible (box);
            att = std::make_unique<APVTS::ComboBoxAttachment> (processor.apvts, id, box);
        };
        setupBox (mic1Type, ids::cabMicType, mic1Att);
        setupBox (mic2Type, ids::cabMic2Type, mic2Att);
        setupBox (roomSize, ids::cabRoomSize, roomAtt);

        mic2Toggle.setButtonText ("Mic 2");
        mic2Toggle.setClickingTogglesState (true);
        mic2Toggle.setColour (juce::TextButton::buttonOnColourId, accent);
        mic2Toggle.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff101214));
        addAndMakeVisible (mic2Toggle);
        mic2ToggleAtt = std::make_unique<APVTS::ButtonAttachment> (processor.apvts, ids::cabMic2On, mic2Toggle);

        mic1Type.setTooltip ("Mic 1 type");
        mic2Type.setTooltip ("Mic 2 type");
        roomSize.setTooltip ("Room size");
        startTimerHz (20);
        timerCallback();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        planArea = r.removeFromRight (juce::jlimit (170, 300, r.getWidth() / 3)).toFloat();
        r.removeFromRight (10);
        stageArea = r.toFloat();

        auto top = r.reduced (10, 8).removeFromTop (26);
        mic1Type.setBounds (top.removeFromLeft (118));
        top.removeFromLeft (8);
        mic2Toggle.setBounds (top.removeFromLeft (64));
        top.removeFromLeft (4);
        mic2Type.setBounds (top.removeFromLeft (118));

        roomSize.setBounds (planArea.toNearestInt().reduced (10, 8).removeFromTop (26).removeFromRight (100));
    }

    void paint (juce::Graphics& g) override
    {
        paintStage (g);
        paintPlan (g);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (micNear (e.position) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragMic = -1;
        if (! stageArea.contains (e.position)) return;
        dragMic = micNear (e.position);
        if (dragMic < 0)
        {
            // clique na area vazia: o mic do lado clicado vai para la (o 2 so se estiver ligado)
            const auto hit = floorHit (e.position);
            dragMic = (hit.x < 0.0f && state.mic2) ? 1 : 0;
        }
        for (auto* prm : micParams (dragMic)) prm->beginChangeGesture();
        moveMic (e.position);
    }

    void mouseDrag (const juce::MouseEvent& e) override { if (dragMic >= 0) moveMic (e.position); }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragMic >= 0)
            for (auto* prm : micParams (dragMic)) prm->endChangeGesture();
        dragMic = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int m = micNear (e.position);
        if (m < 0) return;
        for (auto* prm : micParams (m)) prm->setValueNotifyingHost (prm->getDefaultValue());
    }

private:
    struct V3 { float x, y, z; };
    static V3 sub (V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    static float dot (V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    static V3 cross (V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    static V3 norm (V3 a) { const float l = std::sqrt (dot (a, a)); return { a.x / l, a.y / l, a.z / l }; }

    static constexpr float kConeR = 0.15f;      // falante de 12"
    static constexpr float kFloorY = -0.30f;

    // camera: na frente, a direita e um pouco acima do falante
    const V3 camPos { 0.40f, 0.30f, 0.60f };
    const V3 camTarget { 0.0f, -0.04f, 0.10f };

    struct Basis { V3 f, r, u; };
    Basis basis() const
    {
        const V3 f = norm (sub (camTarget, camPos));
        const V3 r = norm (cross (f, { 0.0f, 1.0f, 0.0f }));
        return { f, r, cross (r, f) };
    }
    float focal() const { return stageArea.getHeight() * 1.15f; }
    juce::Point<float> centre() const { return { stageArea.getCentreX() - stageArea.getWidth() * 0.04f, stageArea.getCentreY() + 10.0f }; }

    juce::Point<float> project (V3 v, float* depth = nullptr) const
    {
        const auto b = basis();
        const V3 d = sub (v, camPos);
        const float z = juce::jmax (0.02f, dot (d, b.f));
        if (depth != nullptr) *depth = z;
        return centre() + juce::Point<float> (dot (d, b.r), -dot (d, b.u)) * (focal() / z);
    }

    /** Ponto no plano horizontal da altura do centro do cone sob o mouse. */
    V3 floorHit (juce::Point<float> s) const
    {
        const auto b = basis();
        const auto c = centre();
        const float px = (s.x - c.x) / focal(), py = -(s.y - c.y) / focal();
        V3 dir = norm ({ b.f.x + px * b.r.x + py * b.u.x, b.f.y + px * b.r.y + py * b.u.y, b.f.z + px * b.r.z + py * b.u.z });
        if (dir.y > -1e-4f) dir.y = -1e-4f;
        const float t = -camPos.y / dir.y;
        return { camPos.x + t * dir.x, 0.0f, camPos.z + t * dir.z };
    }

    V3 micPoint (int m) const
    {
        return m == 0 ? V3 { state.pos / 100.0f * kConeR, 0.0f, state.dist / 100.0f }
                      : V3 { -state.pos2 / 100.0f * kConeR, 0.0f, state.dist2 / 100.0f };
    }

    static float distToLine (juce::Line<float> l, juce::Point<float> pt)
    {
        juce::Point<float> nearest;
        return l.getDistanceFromPoint (pt, nearest);
    }

    int micNear (juce::Point<float> s) const
    {
        int best = -1;
        float bestD = 28.0f;
        for (int m = 0; m < (state.mic2 ? 2 : 1); ++m)
        {
            const auto p = project (micPoint (m));
            const auto back = project ({ micPoint (m).x, 0.0f, micPoint (m).z + 0.12f });
            const float d = juce::jmin (p.getDistanceFrom (s), distToLine (juce::Line<float> (p, back), s));
            if (d < bestD) { bestD = d; best = m; }
        }
        return best;
    }

    juce::Array<juce::RangedAudioParameter*> micParams (int m) const
    {
        auto& a = processor.apvts;
        return { a.getParameter (m == 0 ? ids::cabMicPos : ids::cabMic2Pos), a.getParameter (m == 0 ? ids::cabMicDist : ids::cabMic2Dist) };
    }

    void moveMic (juce::Point<float> s)
    {
        const auto hit = floorHit (s);
        const float pos = juce::jlimit (0.0f, 100.0f, std::abs (hit.x) / kConeR * 100.0f);
        const float dist = juce::jlimit (0.0f, 30.0f, hit.z * 100.0f);
        auto prms = micParams (dragMic);
        prms[0]->setValueNotifyingHost (prms[0]->convertTo0to1 (pos));
        prms[1]->setValueNotifyingHost (prms[1]->convertTo0to1 (dist));
        timerCallback();
    }

    //==============================================================================
    void paintStage (juce::Graphics& g)
    {
        auto r = stageArea;
        g.setColour (colours::well.withAlpha (0.6f));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (colours::outline.withAlpha (0.7f));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        g.saveState();
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());

        // cones do gabinete conforme o modelo (o mic aponta para o de baixo/direita)
        const int model = (int) processor.apvts.getRawParameterValue (ids::cabModel)->load();
        std::vector<V3> cones { { 0.0f, 0.0f, 0.0f } };
        if (model == 1) cones.push_back ({ -0.34f, 0.0f, 0.0f });
        if (model >= 2) { cones.push_back ({ -0.34f, 0.0f, 0.0f }); cones.push_back ({ 0.0f, 0.34f, 0.0f }); cones.push_back ({ -0.34f, 0.34f, 0.0f }); }
        float minX = 0, maxY = 0;
        for (auto& c : cones) { minX = juce::jmin (minX, c.x); maxY = juce::jmax (maxY, c.y); }
        const float left = minX - 0.20f, right = 0.20f, bottom = kFloorY, top = maxY + 0.20f, depth = -0.32f;

        // chao (grade de 5 cm) com marcas de distancia
        for (int i = 0; i <= 8; ++i)
        {
            const float z = i * 0.05f;
            g.setColour (i % 2 == 0 ? juce::Colour (0xff2c3038) : juce::Colour (0xff1f2228));
            g.drawLine (juce::Line<float> (project ({ left, kFloorY, z }), project ({ 0.45f, kFloorY, z })), 1.0f);
        }
        for (float x = -0.6f; x <= 0.45f; x += 0.05f)
        {
            g.setColour (juce::Colour (0xff1f2228));
            g.drawLine (juce::Line<float> (project ({ x, kFloorY, 0.0f }), project ({ x, kFloorY, 0.40f })), 1.0f);
        }
        g.setFont (juce::FontOptions (10.5f));
        g.setColour (colours::textFaint);
        for (int cm : { 10, 20, 30 })
        {
            const auto p = project ({ right + 0.03f, kFloorY, cm / 100.0f });
            g.drawText (juce::String (cm) + " cm", juce::Rectangle<float> (p.x + 2.0f, p.y - 7.0f, 44.0f, 14.0f), juce::Justification::centredLeft);
        }

        // caixa: tampo e lateral direita (visiveis da camera), depois a frente
        auto quad = [this] (V3 a, V3 b, V3 c, V3 d)
        {
            juce::Path p;
            p.startNewSubPath (project (a)); p.lineTo (project (b)); p.lineTo (project (c)); p.lineTo (project (d)); p.closeSubPath();
            return p;
        };
        g.setColour (juce::Colour (0xff2a2d33));
        g.fillPath (quad ({ left, top, 0 }, { right, top, 0 }, { right, top, depth }, { left, top, depth }));
        g.setColour (juce::Colour (0xff1d1f24));
        g.fillPath (quad ({ right, top, 0 }, { right, bottom, 0 }, { right, bottom, depth }, { right, top, depth }));
        const auto front = quad ({ left, top, 0 }, { right, top, 0 }, { right, bottom, 0 }, { left, bottom, 0 });
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff25282e), project ({ left, top, 0 }), juce::Colour (0xff17191d), project ({ right, bottom, 0 }), false));
        g.fillPath (front);
        g.setColour (juce::Colour (0xff3a3e46));
        g.strokePath (front, juce::PathStrokeType (1.2f));

        for (size_t i = 0; i < cones.size(); ++i)
            paintCone (g, cones[i], i == 0);

        // mics: o mais distante primeiro
        std::vector<int> order { 0 };
        if (state.mic2) order.push_back (1);
        std::sort (order.begin(), order.end(), [this] (int a, int b) { return micPoint (a).z > micPoint (b).z; });
        for (int m : order) paintMic (g, m);

        g.restoreState();

        g.setFont (juce::FontOptions (11.5f));
        g.setColour (colours::textFaint);
        g.drawText ("Drag a mic: sideways = across the cone, up/down = distance. Double-click resets.",
                    r.reduced (12.0f, 8.0f).removeFromBottom (16.0f), juce::Justification::centredLeft);
    }

    void paintCone (juce::Graphics& g, V3 c, bool target)
    {
        auto ring = [&] (float radius, float z)
        {
            juce::Path p;
            for (int i = 0; i <= 48; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) i / 48.0f;
                const auto pt = project ({ c.x + radius * std::cos (a), c.y + radius * std::sin (a), c.z + z });
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            p.closeSubPath();
            return p;
        };
        const auto centrePt = project ({ c.x, c.y, -0.03f });
        const auto edgePt = project ({ c.x + kConeR, c.y, 0.0f });
        const float rad = centrePt.getDistanceFrom (edgePt);

        g.setColour (juce::Colour (0xff0c0d10));
        g.fillPath (ring (kConeR + 0.012f, 0.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3d44), centrePt, juce::Colour (0xff15171b), centrePt.translated (rad, 0), true));
        g.fillPath (ring (kConeR, -0.005f));
        g.setColour (juce::Colour (0xff2c2f35));
        g.strokePath (ring (kConeR * 0.66f, -0.018f), juce::PathStrokeType (1.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5a5e66), project ({ c.x - 0.01f, c.y + 0.01f, -0.03f }),
                                                 juce::Colour (0xff23252a), project ({ c.x + 0.04f, c.y - 0.03f, -0.03f }), false));
        g.fillPath (ring (0.042f, -0.03f));
        if (target)
        {
            g.setColour (accent.withAlpha (0.25f));
            g.strokePath (ring (kConeR, 0.0f), juce::PathStrokeType (1.5f));
        }
    }

    void paintMic (juce::Graphics& g, int m)
    {
        const V3 cap = micPoint (m);
        const int type = m == 0 ? state.type : state.type2;
        const juce::Colour col = m == 0 ? accent : juce::Colour (0xff8fb8ff);

        // onde o mic aponta no cone
        const auto onCone = project ({ cap.x, 0.0f, 0.0f });
        const auto capPt = project (cap);
        g.setColour (col.withAlpha (0.55f));
        juce::Path axis;
        axis.startNewSubPath (capPt);
        axis.lineTo (onCone);
        const float dashes[] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.2f).createDashedStroke (axis, axis, dashes, 2);
        g.fillPath (axis);
        draw::glowDot (g, onCone, 3.0f, col);

        // pedestal ate o chao
        const V3 standTop { cap.x, 0.0f, cap.z + 0.13f };
        g.setColour (juce::Colour (0xff4a4e56));
        g.drawLine (juce::Line<float> (project (standTop), project ({ standTop.x, kFloorY, standTop.z })), 2.0f);

        // corpo (cilindro) e capsula
        float depth = 1.0f;
        project (cap, &depth);
        const float scale = focal() / depth;
        const float bodyLen = type == MicSetup::ribbon ? 0.10f : 0.15f;
        const auto back = project ({ cap.x, 0.0f, cap.z + bodyLen });
        const float bodyW = (type == MicSetup::condenser ? 0.022f : 0.020f) * scale;
        g.setColour (type == MicSetup::ribbon ? juce::Colour (0xff6b5a45) : juce::Colour (0xff3b3f47));
        g.drawLine (juce::Line<float> (capPt, back), bodyW);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawLine (juce::Line<float> (capPt, back).withShortenedStart (2.0f), bodyW * 0.25f);

        const float capR = (type == MicSetup::dynamic ? 0.017f : (type == MicSetup::condenser ? 0.014f : 0.022f)) * scale;
        juce::Rectangle<float> capRect (capPt.x - capR, capPt.y - capR, capR * 2.0f, capR * 2.0f);
        if (type == MicSetup::ribbon) capRect = capRect.withSizeKeepingCentre (capR * 1.5f, capR * 2.2f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffb9bec7), capRect.getTopLeft(), juce::Colour (0xff4b5058), capRect.getBottomRight(), false));
        g.fillEllipse (capRect);
        g.setColour (col);
        g.drawEllipse (capRect.expanded (1.5f), dragMic == m ? 2.2f : 1.4f);

        // etiqueta
        const float dist = m == 0 ? state.dist : state.dist2;
        const float pos = m == 0 ? state.pos : state.pos2;
        const juce::String where = pos < 12.0f ? "cap" : (pos > 85.0f ? "edge" : juce::String (juce::roundToInt (pos)) + "%");
        const juce::String label = juce::String (m + 1) + "  " + juce::String (dist, 1) + " cm, " + where;
        g.setFont (fonts::heading (12.5f));
        const float tw = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 12.0f;
        juce::Rectangle<float> tag (back.x + (m == 0 ? 8.0f : -8.0f - tw), back.y - 10.0f, tw, 20.0f);
        g.setColour (colours::bgEdge.withAlpha (0.85f));
        g.fillRoundedRectangle (tag, 6.0f);
        g.setColour (col);
        g.drawText (label, tag, juce::Justification::centred);
    }

    void paintPlan (juce::Graphics& g)
    {
        auto r = planArea;
        g.setColour (colours::well.withAlpha (0.6f));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (colours::outline.withAlpha (0.7f));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        g.setFont (fonts::caps (10.5f));
        g.setColour (colours::textFaint);
        g.drawText ("ROOM", r.reduced (12.0f, 8.0f).removeFromTop (26.0f), juce::Justification::centredLeft);

        float w, h, d, micDist, rt60;
        MicSetup::roomGeometry (state.roomSize, w, h, d, micDist, rt60);
        auto area = r.reduced (16.0f).withTrimmedTop (30.0f).withTrimmedBottom (34.0f);
        const float sc = juce::jmin (area.getWidth() / w, area.getHeight() / d);
        auto room = area.withSizeKeepingCentre (w * sc, d * sc);
        const float amount = state.room / 100.0f;

        g.setColour (juce::Colour (0xff1a1c21));
        g.fillRect (room);
        g.setColour (juce::Colour (0xff3a3e46));
        g.drawRect (room, 1.5f);
        // ondas da sala (mais fortes com mais Room)
        const juce::Point<float> src (room.getCentreX(), room.getY() + 0.4f * sc);
        for (int i = 1; i <= 4; ++i)
        {
            const float rr = (float) i * room.getHeight() * 0.22f;
            g.setColour (accent.withAlpha ((0.05f + 0.25f * amount) / (float) i));
            g.drawEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (src), 1.0f);
        }
        // gabinete
        g.setColour (colours::neutral);
        g.fillRect (juce::Rectangle<float> (juce::jmax (8.0f, 0.75f * sc), juce::jmax (5.0f, 0.35f * sc)).withCentre (src));
        // par de mics de sala
        const float spread = (state.roomSize == MicSetup::small ? 0.36f : 0.6f) * sc;
        for (float side : { -1.0f, 1.0f })
        {
            const juce::Point<float> mp (src.x + side * spread, src.y + micDist * sc);
            if (amount > 0.001f) draw::glowDot (g, mp, 4.0f, accent.withAlpha (0.4f + 0.6f * amount));
            else { g.setColour (colours::textFaint); g.drawEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (mp), 1.2f); }
        }

        g.setFont (juce::FontOptions (11.5f));
        g.setColour (amount > 0.001f ? colours::textDim : colours::textFaint);
        const juce::String info = juce::String (w, 1) + " x " + juce::String (d, 1) + " m, mics at " + juce::String (micDist, 1) + " m";
        g.drawText (amount > 0.001f ? "Room mics " + juce::String (juce::roundToInt (state.room)) + "%  -  " + info
                                    : juce::String ("Room mics off (turn up Room)"),
                    r.reduced (12.0f, 8.0f).removeFromBottom (18.0f), juce::Justification::centred);
    }

    //==============================================================================
    struct State
    {
        float pos = 0, dist = 0, pos2 = 0, dist2 = 0, room = 0;
        int type = 0, type2 = 0, roomSize = 1, model = 0;
        bool mic2 = false;
        bool operator!= (const State& o) const
        {
            return pos != o.pos || dist != o.dist || pos2 != o.pos2 || dist2 != o.dist2 || room != o.room || type != o.type
                || type2 != o.type2 || roomSize != o.roomSize || mic2 != o.mic2 || model != o.model;
        }
    };

    void timerCallback() override
    {
        auto v = [this] (const juce::String& id) { return processor.apvts.getRawParameterValue (id)->load(); };
        State s;
        s.pos = v (ids::cabMicPos); s.dist = v (ids::cabMicDist); s.type = (int) v (ids::cabMicType);
        s.mic2 = v (ids::cabMic2On) > 0.5f; s.pos2 = v (ids::cabMic2Pos); s.dist2 = v (ids::cabMic2Dist); s.type2 = (int) v (ids::cabMic2Type);
        s.room = v (ids::cabRoom); s.roomSize = (int) v (ids::cabRoomSize); s.model = (int) v (ids::cabModel);
        if (s != state || ! painted)
        {
            state = s;
            painted = true;
            mic2Type.setEnabled (s.mic2);
            repaint();
        }
    }

    GuitarProcessor& processor;
    juce::Colour accent;
    State state;
    bool painted = false;
    int dragMic = -1;
    juce::Rectangle<float> stageArea, planArea;

    juce::ComboBox mic1Type, mic2Type, roomSize;
    juce::TextButton mic2Toggle;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> mic1Att, mic2Att, roomAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> mic2ToggleAtt;
};
} // namespace timbre
