#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <memory>

#ifndef BUNDFX_UPDATE_REPO
 #define BUNDFX_UPDATE_REPO ""
#endif

namespace timbre
{
/** Aviso de atualizacao: consulta a ultima release publicada no GitHub (owner/repo definido no
    CMake em BUNDFX_UPDATE_REPO) no maximo uma vez por dia, numa thread separada. Nao baixa nada:
    so mostra o aviso e abre a pagina da release no navegador. */
class UpdateChecker
{
public:
    struct Result
    {
        bool ok = false, newer = false;
        juce::String latest, url, notes, error;
    };

    static juce::String currentVersion()
    {
       #if defined (BUNDFX_VERSION)
        return BUNDFX_VERSION;
       #elif defined (JUCE_APPLICATION_VERSION_STRING)
        return JUCE_APPLICATION_VERSION_STRING;
       #else
        return "0.0.0";
       #endif
    }

    static juce::String repo() { return BUNDFX_UPDATE_REPO; }
    static bool isConfigured() { return repo().containsChar ('/'); }

    /** "v1.2.10" -> {1,2,10}; compara numero a numero. */
    static bool isNewer (const juce::String& candidate, const juce::String& current)
    {
        auto parts = [] (juce::String v)
        {
            v = v.trim().trimCharactersAtStart ("vV");
            juce::Array<int> out;
            for (const auto& p : juce::StringArray::fromTokens (v.upToFirstOccurrenceOf ("-", false, false), ".", ""))
                out.add (p.getIntValue());
            while (out.size() < 3) out.add (0);
            return out;
        };
        const auto a = parts (candidate), b = parts (current);
        for (int i = 0; i < juce::jmax (a.size(), b.size()); ++i)
        {
            const int x = a[i], y = b[i];
            if (x != y) return x > y;
        }
        return false;
    }

    /** Bloqueante: chamar fora da thread de mensagens. */
    static Result fetchLatest()
    {
        Result r;
        if (! isConfigured()) { r.error = "Update check not configured"; return r; }
        const juce::URL url ("https://api.github.com/repos/" + repo() + "/releases/latest");
        int status = 0;
        auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                 .withExtraHeaders ("User-Agent: BundFx-update-check\r\nAccept: application/vnd.github+json")
                                                 .withConnectionTimeoutMs (8000)
                                                 .withStatusCode (&status));
        if (stream == nullptr) { r.error = "No connection"; return r; }
        const auto text = stream->readEntireStreamAsString();
        if (status == 404) { r.error = "No release published yet"; return r; }
        if (status != 200) { r.error = "GitHub answered " + juce::String (status); return r; }
        const auto json = juce::JSON::parse (text);
        r.latest = json.getProperty ("tag_name", {}).toString();
        r.url = json.getProperty ("html_url", {}).toString();
        r.notes = json.getProperty ("body", {}).toString().substring (0, 600);
        if (r.latest.isEmpty() || ! r.url.startsWith ("https://github.com/")) { r.error = "Unexpected answer from GitHub"; r.url.clear(); return r; }
        r.ok = true;
        r.newer = isNewer (r.latest, currentVersion());
        return r;
    }
};

/** Botao de versao na barra de status: "v0.4.0" ou, com atualizacao, "Update 0.5.0 available". */
class VersionButton : public juce::TextButton
{
public:
    explicit VersionButton (juce::PropertiesFile* settingsToUse) : settings (settingsToUse)
    {
        setButtonText ("v" + UpdateChecker::currentVersion());
        setTooltip ("BundFx version and updates");
        setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff9b8cff));
        setColour (juce::TextButton::textColourOnId, juce::Colour (0xff120d24));
        onClick = [this] { showMenu(); };

        // com aviso ja encontrado antes, mostra na hora (sem esperar a rede)
        if (settings != nullptr)
        {
            const auto known = settings->getValue ("updateLatest");
            if (known.isNotEmpty() && UpdateChecker::isNewer (known, UpdateChecker::currentVersion()))
                showAvailable (known, settings->getValue ("updateUrl"));
        }
        if (autoCheck() && UpdateChecker::isConfigured())
        {
            const auto last = settings != nullptr ? settings->getValue ("updateLastCheck").getLargeIntValue() : 0;
            if (juce::Time::currentTimeMillis() - last > 24LL * 3600 * 1000)
                check (false);
        }
    }

    ~VersionButton() override { alive->store (false); }

    void check (bool userAsked)
    {
        if (checking) return;
        checking = true;
        auto flag = alive;
        juce::Component::SafePointer<VersionButton> safe (this);
        juce::Thread::launch ([safe, flag, userAsked]
        {
            auto r = UpdateChecker::fetchLatest();
            juce::MessageManager::callAsync ([safe, flag, userAsked, r]
            {
                if (! flag->load() || safe == nullptr) return;
                safe->finished (r, userAsked);
            });
        });
    }

private:
    bool autoCheck() const { return settings == nullptr || settings->getBoolValue ("updateAuto", true); }

    void showAvailable (const juce::String& version, const juce::String& url)
    {
        latest = version;
        latestUrl = url;
        setButtonText ("Update " + version.trimCharactersAtStart ("vV") + " available");
        setToggleState (true, juce::dontSendNotification);
        if (auto* p = getParentComponent()) p->resized();
    }

    void finished (const UpdateChecker::Result& r, bool userAsked)
    {
        checking = false;
        lastResult = r;
        if (settings != nullptr && r.ok)
        {
            settings->setValue ("updateLastCheck", juce::String (juce::Time::currentTimeMillis()));
            settings->setValue ("updateLatest", r.latest);
            settings->setValue ("updateUrl", r.url);
            settings->saveIfNeeded();
        }
        if (r.ok && r.newer) showAvailable (r.latest, r.url);
        if (! userAsked) return;
        const auto msg = ! r.ok ? "Could not check for updates: " + r.error + "."
                         : r.newer ? "BundFx " + r.latest + " is available (you have " + UpdateChecker::currentVersion() + ")."
                                   : "You have the latest version (" + UpdateChecker::currentVersion() + ").";
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Updates", msg);
    }

    void showMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("BundFx " + UpdateChecker::currentVersion());
        if (latest.isNotEmpty() && latestUrl.isNotEmpty())
            m.addItem (1, "Download " + latest + " (opens the release page)");
        if (UpdateChecker::isConfigured())
        {
            m.addItem (2, checking ? "Checking..." : "Check for updates now", ! checking);
            m.addItem (3, "Check automatically once a day", true, autoCheck());
        }
        else
        {
            m.addItem (-1, "Update check not configured in this build", false);
        }
        if (lastResult.ok && lastResult.newer && lastResult.notes.isNotEmpty())
        {
            m.addSeparator();
            m.addSectionHeader ("What's new in " + lastResult.latest);
            for (const auto& line : juce::StringArray::fromLines (lastResult.notes))
                if (line.trim().isNotEmpty()) m.addItem (-1, line.trim().substring (0, 90), false);
        }
        juce::Component::SafePointer<VersionButton> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1 && safe->latestUrl.startsWith ("https://github.com/")) juce::URL (safe->latestUrl).launchInDefaultBrowser();
            if (r == 2) safe->check (true);
            if (r == 3 && safe->settings != nullptr)
            {
                safe->settings->setValue ("updateAuto", ! safe->autoCheck());
                safe->settings->saveIfNeeded();
            }
        });
    }

    juce::PropertiesFile* settings = nullptr;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    bool checking = false;
    juce::String latest, latestUrl;
    UpdateChecker::Result lastResult;
};
} // namespace timbre
