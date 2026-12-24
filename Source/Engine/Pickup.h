#pragma once

#include <juce_core/juce_core.h>
#include <vector>
#include <cmath>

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

/** A guitarra de quem toca: quais captadores tem e as posicoes da chave. Com ela, o icone mostra
    a posicao equivalente da SUA guitarra (ex.: preset pede humbucker no braco, sua Strat usa a
    posicao 5, single do braco). */
struct GuitarLayout
{
    struct Slot { const char* label; int positions; };   // uma posicao da chave
    const char* id;
    const char* name;
    Pickup::Type types[3];   // braco, meio, ponte (none = nao tem)
    std::vector<Slot> slots;

    static const std::vector<GuitarLayout>& all()
    {
        using P = Pickup;
        static const std::vector<GuitarLayout> list {
            { "sss", "Strat style (3 single coils)", { P::single, P::single, P::single },
              { { "position 1", P::bridge }, { "position 2", P::bridge | P::middle }, { "position 3", P::middle },
                { "position 4", P::middle | P::neck }, { "position 5", P::neck } } },
            { "hss", "HSS (humbucker + 2 single coils)", { P::single, P::single, P::humbucker },
              { { "position 1", P::bridge }, { "position 2", P::bridge | P::middle }, { "position 3", P::middle },
                { "position 4", P::middle | P::neck }, { "position 5", P::neck } } },
            { "hsh", "HSH (2 humbuckers + single coil)", { P::humbucker, P::single, P::humbucker },
              { { "position 1", P::bridge }, { "position 2", P::bridge | P::middle }, { "position 3", P::middle },
                { "position 4", P::middle | P::neck }, { "position 5", P::neck } } },
            { "hh", "Les Paul / SG style (2 humbuckers)", { P::humbucker, P::none, P::humbucker },
              { { "bridge", P::bridge }, { "middle (both)", P::bridge | P::neck }, { "neck", P::neck } } },
            { "ss", "Tele style (2 single coils)", { P::single, P::none, P::single },
              { { "bridge", P::bridge }, { "middle (both)", P::bridge | P::neck }, { "neck", P::neck } } },
            { "p90", "2 P90s", { P::p90, P::none, P::p90 },
              { { "bridge", P::bridge }, { "middle (both)", P::bridge | P::neck }, { "neck", P::neck } } },
        };
        return list;
    }

    static const GuitarLayout* find (const juce::String& id)
    {
        for (const auto& g : all()) if (id == g.id) return &g;
        return nullptr;
    }

    /** Tipo do que soa numa posicao da chave (humbucker se qualquer um ali for humbucker). */
    Pickup::Type typeAt (int positions) const
    {
        bool hb = false, p9 = false;
        for (int i = 0; i < 3; ++i)
            if (positions & (1 << i))
            {
                const auto t = types[i];
                hb |= t == Pickup::humbucker; p9 |= t == Pickup::p90;
            }
        return hb ? Pickup::humbucker : p9 ? Pickup::p90 : Pickup::single;
    }

    struct Suggestion
    {
        const Slot* slot = nullptr;
        Pickup sounds;        // o que vai soar (tipo da sua guitarra naquela posicao)
        bool sameType = true; // mesmo tipo de captador que o preset pede
        juce::String text;    // "position 1, bridge single coil"
        juce::String hint;    // diferenca de tipo: o que esperar
    };

    /** "position 1, bridge single coil" / "middle (both), neck + bridge humbuckers"... */
    juce::String describeSlot (const Slot& s) const
    {
        static const char* names[] = { "neck", "middle", "bridge" };
        bool mixed = false;
        Pickup::Type first = Pickup::none;
        for (int i = 0; i < 3; ++i)
            if (s.positions & (1 << i)) { if (first == Pickup::none) first = types[i]; else mixed |= types[i] != first; }
        juce::String what;
        if (! mixed)
        {
            Pickup p; p.type = first; p.positions = s.positions;
            what = p.describe();
        }
        else
        {
            juce::StringArray parts;
            for (int i = 0; i < 3; ++i)
                if (s.positions & (1 << i))
                {
                    Pickup p; p.type = types[i]; p.positions = 1 << i;
                    parts.add (p.describe());
                }
            what = parts.joinIntoString (" + ");
        }
        return juce::String (s.label) + ", " + what;
    }

    /** Posicao da chave mais parecida: primeiro o lugar no corpo (braco ... ponte), depois o tipo. */
    Suggestion suggest (const Pickup& want) const
    {
        Suggestion best;
        if (! want.isSet()) return best;
        auto centre = [] (int pos)
        {
            double sum = 0; int n = 0;
            for (int i = 0; i < 3; ++i) if (pos & (1 << i)) { sum += i; ++n; }
            return n > 0 ? sum / n : 1.0;
        };
        auto count = [] (int pos) { int n = 0; for (int i = 0; i < 3; ++i) n += (pos >> i) & 1; return n; };
        auto typeCost = [] (Pickup::Type a, Pickup::Type b)
        {
            if (a == Pickup::either || a == b) return 0.0;
            if (a == Pickup::p90 || b == Pickup::p90) return 0.5;   // P90 fica no meio do caminho
            return 1.0;
        };
        double bestCost = 1e9;
        for (const auto& s : slots)
        {
            const auto t = typeAt (s.positions);
            const double cost = 2.0 * (std::abs (centre (s.positions) - centre (want.positions)) + (count (s.positions) != count (want.positions) ? 0.5 : 0.0))
                              + typeCost (want.type, t);
            if (cost < bestCost - 1e-9)
            {
                bestCost = cost;
                best.slot = &s;
                best.sounds.type = t;
                best.sounds.positions = s.positions;
                best.sameType = typeCost (want.type, t) == 0.0;
            }
        }
        if (best.slot != nullptr)
        {
            best.text = describeSlot (*best.slot);
            if (! best.sameType)
            {
                const auto have = best.sounds.type;
                best.hint = want.type == Pickup::humbucker && have == Pickup::single ? "Made for a humbucker: expect a brighter, thinner sound (a bit more gain helps)."
                          : want.type == Pickup::single && have == Pickup::humbucker ? "Made for a single coil: expect a darker, fatter sound (a bit more treble helps)."
                          : "Made for a different pickup type: the tone will differ a little.";
            }
        }
        return best;
    }
};

} // namespace timbre
