#pragma once

#include <juce_core/juce_core.h>

namespace timbre
{

/** Captador recomendado para um preset (ou uma cena).
    Guardado como texto no preset: "tipo:posicoes[;nota]", por exemplo "hb:bridge",
    "sc:neck+middle" ou "hb:neck;tone rolled back".
    tipo: sc (single coil), hb (humbucker), p90, any (single ou humbucker). */
struct Pickup
{
    enum Type { none, single, humbucker, p90, either };
    enum Position { neck = 1, middle = 2, bridge = 4 };

    Type type = none;
    int positions = 0;     // combinacao de Position
    juce::String note;     // detalhe opcional ("Tele", "tone rolled back"...)

    bool isSet() const { return type != none && positions != 0; }

    static Pickup parse (const juce::String& text)
    {
        Pickup p;
        const auto main = text.upToFirstOccurrenceOf (";", false, false).trim().toLowerCase();
        p.note = text.fromFirstOccurrenceOf (";", false, false).trim();
        const auto t = main.upToFirstOccurrenceOf (":", false, false).trim();
        p.type = t == "sc" ? single : t == "hb" ? humbucker : t == "p90" ? p90 : t == "any" ? either : none;
        for (const auto& pos : juce::StringArray::fromTokens (main.fromFirstOccurrenceOf (":", false, false), "+", {}))
        {
            const auto s = pos.trim();
            p.positions |= s == "neck" ? neck : s == "middle" ? middle : s == "bridge" ? bridge : 0;
        }
        if (! p.isSet()) return {};
        return p;
    }

    juce::String toString() const
    {
        if (! isSet()) return {};
        juce::StringArray pos;
        if (positions & neck) pos.add ("neck");
        if (positions & middle) pos.add ("middle");
        if (positions & bridge) pos.add ("bridge");
        const char* t = type == single ? "sc" : type == humbucker ? "hb" : type == p90 ? "p90" : "any";
        return juce::String (t) + ":" + pos.joinIntoString ("+") + (note.isNotEmpty() ? ";" + note : juce::String());
    }

    /** "bridge humbucker", "neck + middle single coils (position 4)"... */
    juce::String describe() const
    {
        if (! isSet()) return {};
        const bool two = ! juce::isPowerOfTwo (positions);
        juce::String where;
        if (positions == (neck | middle))        where = "neck + middle";
        else if (positions == (middle | bridge)) where = "middle + bridge";
        else if (positions == (neck | bridge))   where = "neck + bridge";
        else if (positions == (neck | middle | bridge)) where = "all three";
        else where = positions == neck ? "neck" : positions == middle ? "middle" : "bridge";

        juce::String what;
        switch (type)
        {
            case single:    what = two ? "single coils" : "single coil"; break;
            case humbucker: what = two ? "humbuckers" : "humbucker"; break;
            case p90:       what = two ? "P90s" : "P90"; break;
            default:        what = two ? "pickups (single coil or humbucker)" : "pickup (single coil or humbucker)"; break;
        }
        auto text = where + " " + what;
        if (type == single && positions == (neck | middle))   text << " (position 4)";
        if (type == single && positions == (middle | bridge)) text << " (position 2)";
        if (note.isNotEmpty()) text << ", " << note;
        return text;
    }
};

} // namespace timbre
