#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <vector>
#include "Pickup.h"
#include "../DSP/AmpModule.h"

namespace timbre
{

/** Ordem da lista de presets. Numero e a ordem dos arquivos (a de sempre, e a do Program Change MIDI);
    as outras so mudam o que aparece na lista e para onde as setas andam. */
enum class PresetSort { number, name, recent, amp, pickup, mine };

struct PresetSorting
{
    /** O que a ordenacao precisa saber de cada preset (lido do arquivo uma vez). */
    struct Info
    {
        juce::File file;
        juce::String name;          // nome do arquivo, sem extensao
        int ampChannel = 1;         // indice do canal (Crunch se o preset nao diz)
        bool ampOn = true;
        Pickup pickup;
        bool factory = false;       // tem factoryVersion: veio com o app
    };

    struct Group
    {
        juce::String heading;       // vazio = sem titulo (ordem por numero ou nome)
        std::vector<Info> items;
    };

    static const std::vector<std::pair<PresetSort, const char*>>& modes()
    {
        static const std::vector<std::pair<PresetSort, const char*>> m {
            { PresetSort::number, "Number" },
            { PresetSort::name,   "Name (A-Z)" },
            { PresetSort::recent, "Recently used" },
            { PresetSort::amp,    "Amp (clean, crunch, high gain)" },
            { PresetSort::pickup, "Pickup (humbucker, single coil...)" },
            { PresetSort::mine,   "My presets first" } };
        return m;
    }

    static juce::String modeName (PresetSort s)
    {
        for (const auto& [mode, label] : modes())
            if (mode == s) return label;
        return "Number";
    }

    static PresetSort fromInt (int v)
    {
        return juce::isPositiveAndBelow (v, (int) modes().size()) ? (PresetSort) v : PresetSort::number;
    }

    static Info read (const juce::File& file)
    {
        Info info;
        info.file = file;
        info.name = file.getFileNameWithoutExtension();
        if (auto xml = juce::XmlDocument::parse (file))
        {
            info.factory = xml->hasAttribute ("factoryVersion");
            info.pickup = Pickup::parse (xml->getStringAttribute ("pickup"));
            for (auto* p : xml->getChildWithTagNameIterator ("PARAM"))
            {
                const auto id = p->getStringAttribute ("id");
                if (id == "amp_channel")  info.ampChannel = juce::roundToInt (p->getDoubleAttribute ("value", 1.0));
                else if (id == "amp_on")  info.ampOn = p->getDoubleAttribute ("value", 1.0) >= 0.5;
            }
        }
        return info;
    }

    /** "24 EVH" -> "EVH": no nome, o numero na frente nao conta. */
    static juce::String nameWithoutNumber (const juce::String& name)
    {
        const auto t = name.trimStart();
        int i = 0;
        while (i < t.length() && juce::CharacterFunctions::isDigit (t[i])) ++i;
        if (i == 0 || i >= t.length() || ! juce::CharacterFunctions::isWhitespace (t[i])) return t;
        return t.substring (i).trimStart();
    }

    /** Espera a lista na ordem por numero (a dos arquivos) e devolve os grupos na ordem pedida.
        recent: nomes do mais recente para o mais antigo. */
    static std::vector<Group> sort (std::vector<Info> list, PresetSort mode, const juce::StringArray& recent = {})
    {
        std::vector<Group> out;
        auto groupBy = [&] (const std::vector<juce::String>& headings, auto&& groupOf)
        {
            std::vector<Group> groups;
            for (const auto& h : headings) groups.push_back ({ h, {} });
            for (auto& info : list)
                groups[(size_t) juce::jlimit (0, (int) groups.size() - 1, groupOf (info))].items.push_back (std::move (info));
            for (auto& g : groups)
                if (! g.items.empty()) out.push_back (std::move (g));
        };

        switch (mode)
        {
            case PresetSort::name:
                std::stable_sort (list.begin(), list.end(), [] (const Info& a, const Info& b)
                {
                    return nameWithoutNumber (a.name).compareNatural (nameWithoutNumber (b.name)) < 0;
                });
                out.push_back ({ {}, std::move (list) });
                break;

            case PresetSort::recent:
            {
                std::vector<Info> used, rest;
                for (const auto& r : recent)
                    for (auto& info : list)
                        if (info.name == r && info.file != juce::File()) { used.push_back (info); info.file = juce::File(); break; }
                for (auto& info : list)
                    if (info.file != juce::File()) rest.push_back (std::move (info));
                if (! used.empty()) out.push_back ({ "Recently used", std::move (used) });
                if (! rest.empty()) out.push_back ({ out.empty() ? juce::String() : juce::String ("Not used yet"), std::move (rest) });
                break;
            }

            case PresetSort::amp:
            {
                std::vector<juce::String> headings;
                for (const auto& g : AmpModule::groups()) headings.push_back (g.name);
                headings.push_back ("Amp off");
                groupBy (headings, [&] (const Info& info)
                {
                    if (! info.ampOn) return (int) headings.size() - 1;
                    const auto& groups = AmpModule::groups();
                    for (size_t i = 0; i < groups.size(); ++i)
                        for (const auto m : groups[i].models)
                            if ((int) m == info.ampChannel) return (int) i;
                    return 1;
                });
                break;
            }

            case PresetSort::pickup:
                groupBy ({ "Humbucker", "Single coil", "P90", "Single coil or humbucker", "No pickup set" }, [] (const Info& info)
                {
                    switch (info.pickup.type)
                    {
                        case Pickup::humbucker: return 0;
                        case Pickup::single:    return 1;
                        case Pickup::p90:       return 2;
                        case Pickup::either:    return 3;
                        default:                return 4;
                    }
                });
                break;

            case PresetSort::mine:
                groupBy ({ "My presets", "Factory presets" }, [] (const Info& info) { return info.factory ? 1 : 0; });
                break;

            case PresetSort::number:
            default:
                out.push_back ({ {}, std::move (list) });
                break;
        }
        return out;
    }
};

} // namespace timbre
