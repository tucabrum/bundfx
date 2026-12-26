#include "MainComponent.h"
#include "../Engine/RecordingExport.h"

namespace timbre
{
MainComponent::MainComponent (GuitarProcessor* pluginProcessor)
    : standalone (pluginProcessor == nullptr),
      ownedProcessor (pluginProcessor == nullptr ? std::make_unique<GuitarProcessor>() : nullptr),
      processor (pluginProcessor != nullptr ? *pluginProcessor : *ownedProcessor)
{
    setLookAndFeel (&lookAndFeel);
    GuitarProcessor::ensureUserFolders();

    juce::PropertiesFile::Options opts;
    opts.applicationName = "BundFx";
    opts.folderName = "BundFx";
    opts.filenameSuffix = ".settings";
    opts.osxLibrarySubFolder = "Application Support";
    {
        // o app se chamava Timbre: aproveita as configuracoes antigas (audio, ultima sessao) na primeira vez
        auto oldOpts = opts;
        oldOpts.applicationName = "Timbre";
        oldOpts.folderName = "Timbre";
        const auto newFile = opts.getDefaultFile(), oldFile = oldOpts.getDefaultFile();
        if (! newFile.existsAsFile() && oldFile.existsAsFile())
        {
            newFile.getParentDirectory().createDirectory();
            oldFile.copyFileTo (newFile);
        }
    }
    appProperties.setStorageParameters (opts);

    auto* settings = appProperties.getUserSettings();
    if (standalone)
    {
        // no plugin o estado vem da DAW (projeto); no app, da ultima sessao
        if (auto session = settings->getXmlValue ("session"))
            processor.restoreStateXml (*session);
        presets.currentName = settings->getValue ("lastPreset");
    }
    processor.midiMap.load (midiMapFile());

    // ---- Interface ----
    addAndMakeVisible (chainView);
    addAndMakeVisible (sceneBar);
    sceneBar.onSelect = [this] (int i) { selectScene (i); };
    sceneBar.onMidiLearn = [this] (int t) { startSceneLearn (t); };
    sceneBar.onMessage = [this] (const juce::String& t) { recLabel.setText (t, juce::dontSendNotification); };
    addAndMakeVisible (paramPanel);
    addChildComponent (tunerPanel);
    dock = std::make_unique<PracticeDock> (processor, *settings, standalone);
    addAndMakeVisible (*dock);

    chainView.onSelect = [this] (Selection s)
    {
        setTunerVisible (false);
        paramPanel.show (s);
    };
    paramPanel.onChainNeedsRepaint = [this] { chainView.repaint(); };
    chainView.setHideBypassed (settings->getBoolValue ("hideBypassed", false));
    chainView.onHideBypassedChanged = [this] (bool hide)
    {
        appProperties.getUserSettings()->setValue ("hideBypassed", hide);
        appProperties.getUserSettings()->saveIfNeeded();
    };
    chainView.onBlockMenu = [this] (ModuleId m) { showMidiMenu (processor.midiMap.paramTarget (bypassParamId (m))); };
    paramPanel.show (chainView.getSelection());
    tunerPanel.onClose = [this] { setTunerVisible (false); };

    for (auto* b : { &prevButton, &nextButton, &saveButton, &saveAsButton, &deleteButton, &shareButton,
                     &tunerButton, &recButton, &folderButton, &exportButton, &audioButton, &undoButton, &redoButton, &aButton, &bButton,
                     &stageButton, &midiButton, static_cast<juce::TextButton*> (&sortButton) })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false);   // as teclas de atalho ficam com a janela
    }
    presetBox.setWantsKeyboardFocus (false);
    diToggle.setWantsKeyboardFocus (false);

    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    undoButton.setTooltip ("Undo the last change (Ctrl+Z)");
    redoButton.setTooltip ("Redo (Ctrl+Y)");
    for (auto* b : { &aButton, &bButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonOnColourId, colours::abOn);
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }
    aButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    bButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    aButton.setToggleState (true, juce::dontSendNotification);
    aButton.onClick = [this] { selectAB (0); };
    bButton.onClick = [this] { selectAB (1); };
    aButton.setTooltip ("A/B: compare two versions of the sound. Edit in A, switch to B, edit, then flip between them.");
    bButton.setTooltip (aButton.getTooltip());
    prevButton.setTooltip ("Previous preset (Left arrow / Page Up)");
    nextButton.setTooltip ("Next preset (Right arrow / Page Down)");
    folderButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff17191d));
    audioButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff17191d));
    setWantsKeyboardFocus (true);
    addAndMakeVisible (presetBox);
    addAndMakeVisible (diToggle);
    addAndMakeVisible (recLabel);
    addAndMakeVisible (statusLabel);

    presetBox.setTextWhenNothingSelected ("No preset");
    presetBox.getProperties().set ("textRightInset", 24);
    addAndMakeVisible (pickupBadge);   // por cima da caixa, antes da setinha
    pickupBadge.onMenu = [this] { showPickupMenu(); };
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow (idx, presetFiles.size()) && presets.load (presetFiles[idx]))
        {
            noteRecentPreset (presets.currentName);
            chainView.repaint();
            paramPanel.show (chainView.getSelection());
            // "Scene 4: Big lead" era do preset anterior (o novo abre na cena 1)
            if (recLabel.getText().startsWith ("Scene ") || recLabel.getText().startsWith ("Missing "))
                recLabel.setText ({}, juce::dontSendNotification);
            // preset vindo de outro PC sem o IR/captura: avisa em vez de tocar outro som calado
            const auto missing = presets.missingResources();
            if (! missing.isEmpty()) recLabel.setText (missing.joinIntoString ("; "), juce::dontSendNotification);
            recLabel.setTooltip (missing.isEmpty() ? juce::String()
                                                   : missing.joinIntoString ("\n") + "\nPut the file in Documents\\BundFx (IRs or Captures) and reopen the preset.");
        }
        refreshPickup (true);
        updateStage();
    };
    prevButton.onClick   = [this] { stepPreset (-1); };
    nextButton.onClick   = [this] { stepPreset (1); };
    saveButton.onClick   = [this] { savePreset(); };
    saveAsButton.onClick = [this] { savePresetAs(); };
    deleteButton.onClick = [this] { deletePreset(); };
    shareButton.onClick = [this] { showShareMenu(); };
    shareButton.setTooltip ("Import presets from friends, or export yours (IRs and captures go along)");
    sortButton.onClick = [this] { showSortMenu(); };
    sortButton.setColour (juce::TextButton::buttonOnColourId, colours::abOn);
    sortButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);

    tunerButton.setClickingTogglesState (true);
    tunerButton.onClick = [this] { setTunerVisible (tunerButton.getToggleState()); };

    recButton.onClick = [this] { toggleRecording(); };
    folderButton.onClick = [this]
    {
        auto last = processor.getLastRecording();
        if (last.existsAsFile()) last.revealToUser();
        else
        {
            auto folder = GuitarProcessor::getRecordingsFolder();
            folder.createDirectory();
            folder.startAsProcess();
        }
    };
    exportButton.onClick = [this] { exportRecordingsAsMp3(); };
    exportButton.setTooltip ("Make MP3 copies of your recordings: about 8x smaller, easy to send or keep");
    audioButton.onClick = [this] { showAudioSettings(); };
    midiButton.onClick = [this] { showMidiSettings(); };
    midiButton.setTooltip ("MIDI footswitches and controllers. Tip: right-click any knob or block to assign it.");
    midiButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff17191d));
    stageButton.onClick = [this] { setStageVisible (true); };
    stageButton.setTooltip ("Stage mode: big preset names, setlists and footswitch-style pedals");

    // no plugin a DAW cuida do audio, da gravacao e do andamento
    for (auto* c : std::initializer_list<juce::Component*> { &recButton, &diToggle, &audioButton, &folderButton, &exportButton, &stageButton })
        c->setVisible (standalone);

    if (standalone)
    {
        stage = std::make_unique<StageView> (processor);
        addChildComponent (*stage);
        stage->onExit = [this] { setStageVisible (false); };
        stage->onStep = [this] (int d) { stepPreset (d); };
        stage->onScene = [this] (int i) { selectScene (i); };
        stage->onSceneMidiLearn = [this] (int t) { startSceneLearn (t); };
        stage->onEditSetlists = [this] { showSetlistEditor(); };
        stage->onSetlistChosen = [this] (const juce::String& n) { chooseSetlist (n); };
        stage->onFullScreen = [this]
        {
            auto& desk = juce::Desktop::getInstance();
            const bool on = desk.getKioskModeComponent() != nullptr;
            desk.setKioskModeComponent (on ? nullptr : getTopLevelComponent(), false);
            stage->setFullScreenState (! on);
        };
        const auto savedSetlist = settings->getValue ("activeSetlist");
        if (Setlist::names().contains (savedSetlist)) activeSetlist = Setlist::load (savedSetlist);
    }

    diToggle.setTooltip ("Also records the clean guitar signal (for re-amping)");
    recLabel.setJustificationType (juce::Justification::centredRight);
    recLabel.setColour (juce::Label::textColourId, colours::textDim);
    recLabel.setFont (juce::FontOptions (13.0f));
    if (standalone)
    {
        versionButton = std::make_unique<VersionButton> (appProperties.getUserSettings());
        addAndMakeVisible (*versionButton);
    }
    statusLabel.setColour (juce::Label::textColourId, colours::textDim);
    statusLabel.setFont (juce::FontOptions (13.0f));

    refreshPresetList();

    // ---- Audio e MIDI (so no app; no plugin a DAW faz isso) ----
    if (standalone)
    {
        player.setProcessor (&processor);
        initialiseAudio();
        deviceManager.addAudioCallback (&player);
        deviceManager.addMidiInputDeviceCallback ({}, &player);
        enableMidiInputs();
        deviceManager.addChangeListener (this);
    }

    const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                          ? juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea
                          : juce::Rectangle<int> (0, 0, 1600, 900);
    setSize (juce::jmin (1440, area.getWidth() - 40), juce::jmin (860, area.getHeight() - 60));

    lastSeen = snapshot();
    history.push_back (lastSeen);
    historyIndex = 0;
    refreshHistoryButtons();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    processor.midiMap.cancelLearn();
    for (auto& d : dialogs)
        if (d != nullptr) delete d.getComponent();
    if (juce::Desktop::getInstance().getKioskModeComponent() == getTopLevelComponent())
        juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
    saveSettings();
    if (standalone)
    {
        processor.stopRecording();
        deviceManager.removeChangeListener (this);
        deviceManager.removeMidiInputDeviceCallback ({}, &player);
        deviceManager.removeAudioCallback (&player);
        player.setProcessor (nullptr);
        deviceManager.closeAudioDevice();
    }
    setLookAndFeel (nullptr);
}

void MainComponent::saveSettings()
{
    auto* settings = appProperties.getUserSettings();
    if (standalone)
    {
        if (auto dev = deviceManager.createStateXml())
            settings->setValue ("audioDevice", dev.get());
        if (auto session = processor.createStateXml())
            settings->setValue ("session", session.get());
        settings->setValue ("lastPreset", presets.currentName);
        settings->setValue ("activeSetlist", activeSetlist.name);
    }
    settings->saveIfNeeded();
}

//==============================================================================
void MainComponent::initialiseAudio()
{
    auto saved = appProperties.getUserSettings()->getXmlValue ("audioDevice");

    if (saved != nullptr)
    {
        const auto err = deviceManager.initialise (2, 2, saved.get(), true);
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup (setup);
        const auto wantedIn = saved->getStringAttribute ("audioInputDeviceName");
        const bool sameDevice = setup.inputDeviceName == wantedIn
                                && deviceManager.getCurrentAudioDeviceType() == saved->getStringAttribute ("deviceType");

        if (err.isEmpty() && deviceManager.getCurrentAudioDevice() != nullptr && sameDevice)
            return;
    }
    else
    {
        deviceManager.initialise (2, 2, nullptr, true);
    }

    if (selectAsioDevice ("ME-80"))
    {
        // Alguns drivers ASIO "abrem" sem o hardware conectado e param logo depois: confere em seguida.
        juce::Component::SafePointer<MainComponent> safe (this);
        juce::Timer::callAfterDelay (1500, [safe]
        {
            if (safe == nullptr) return;
            auto* dev = safe->deviceManager.getCurrentAudioDevice();
            const bool ok = dev != nullptr && dev->isOpen() && dev->isPlaying();
            safe->logAudio ("Check after 1.5 s: " + juce::String (ok ? "device running" : "device stopped"));
            if (! ok) safe->fallbackToWindowsAudio();
        });
        return;
    }

    fallbackToWindowsAudio();
}

void MainComponent::fallbackToWindowsAudio()
{
    // A ME-80 nao foi encontrada: volta ao audio do Windows, mas SEM entrada,
    // para nao jogar o microfone do PC nas caixas (microfonia). O usuario escolhe na tela de audio.
    juce::String typeName;
    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        const auto n = type->getTypeName();
        if (n == "Windows Audio") { typeName = n; break; }
        if (typeName.isEmpty() && n != "ASIO") typeName = n;
    }
    logAudio ("Fallback to: " + typeName);

    deviceManager.setCurrentAudioDeviceType (typeName, true);
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);
    setup.inputDeviceName = {};
    setup.useDefaultOutputChannels = true;
    const auto err = deviceManager.setAudioDeviceSetup (setup, true);
    logAudio ("Windows default output: " + (err.isEmpty() ? setup.outputDeviceName : "ERROR " + err));

    juce::Component::SafePointer<MainComponent> safe (this);
    juce::Timer::callAfterDelay (600, [safe]
    {
        if (safe == nullptr) return;
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                                          .withTitle ("ME-80 not found")
                                          .withMessage ("Connect the BOSS ME-80 over USB and switch it on, then choose "
                                                        "\"ASIO\" > \"ME-80\" in the Audio settings.\n\nFor safety, audio input "
                                                        "is disabled until you choose a device.")
                                          .withButton ("Open audio settings")
                                          .withButton ("Later")
                                          .withAssociatedComponent (safe.getComponent()),
                                      [safe] (int result)
                                      {
                                          if (safe != nullptr && result == 1) safe->showAudioSettings();
                                      });
    });
}

bool MainComponent::selectAsioDevice (const juce::String& nameContains)
{
    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        if (type->getTypeName() != "ASIO") continue;

        type->scanForDevices();
        for (const auto& name : type->getDeviceNames())
        {
            if (! name.containsIgnoreCase (nameContains)) continue;

            deviceManager.setCurrentAudioDeviceType ("ASIO", true);
            juce::AudioDeviceManager::AudioDeviceSetup setup;
            deviceManager.getAudioDeviceSetup (setup);
            setup.inputDeviceName = name;
            setup.outputDeviceName = name;
            setup.bufferSize = 128;
            setup.sampleRate = 0;
            setup.useDefaultInputChannels = true;
            setup.useDefaultOutputChannels = true;
            const auto err = deviceManager.setAudioDeviceSetup (setup, true);
            logAudio ("ASIO '" + name + "': " + (err.isEmpty() ? juce::String ("opened") : "failed - " + err));
            return err.isEmpty() && deviceManager.getCurrentAudioDevice() != nullptr;
        }
        logAudio ("No ASIO driver containing '" + nameContains + "'. Drivers: "
                  + type->getDeviceNames().joinIntoString (", "));
    }
    return false;
}

void MainComponent::logAudio (const juce::String& line)
{
    const auto file = GuitarProcessor::getAppFolder().getChildFile ("audio-log.txt");
    file.getParentDirectory().createDirectory();
    file.appendText (juce::Time::getCurrentTime().formatted ("%H:%M:%S  ") + line + "\r\n");
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (deviceManager, 1, 2, 1, 2, false, false, false, false);
    selector->setSize (580, 460);

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (selector);
    o.dialogTitle = "Audio settings";
    o.dialogBackgroundColour = colours::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    dialogs.add (o.launchAsync());
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto dev = deviceManager.createStateXml())
    {
        appProperties.getUserSettings()->setValue ("audioDevice", dev.get());
        appProperties.getUserSettings()->saveIfNeeded();
    }
}

juce::String MainComponent::deviceStatus() const
{
    if (! standalone)
        return "Plugin  |  " + juce::String (processor.getCurrentSampleRate() / 1000.0, 1) + " kHz"
               + "  |  MIDI: send your controller to this track in the DAW";
    auto* dev = deviceManager.getCurrentAudioDevice();
    if (dev == nullptr)
        return "No audio device open - click Audio";

    const double sr = dev->getCurrentSampleRate();
    const int buf = dev->getCurrentBufferSizeSamples();
    const int latSamples = dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples();
    const double latencyMs = sr > 0 ? (double) juce::jmax (latSamples, buf * 2) / sr * 1000.0 : 0.0;
    const bool hasInput = dev->getActiveInputChannels().countNumberOfSetBits() > 0;

    juce::String s;
    s << dev->getTypeName() << "  |  " << dev->getName()
      << "  |  " << juce::String (sr / 1000.0, 1) << " kHz"
      << "  |  buffer " << buf
      << "  |  latency ~" << juce::String (latencyMs, 1) << " ms"
      << "  |  CPU " << juce::roundToInt (deviceManager.getCpuUsage() * 100.0) << "%";
    const auto reamp = processor.getReampStatus();
    if (reamp.active) s << "  |  REAMP: " << reamp.name;
    else if (! hasInput) s << "  |  NO INPUT";
    return s;
}

//==============================================================================
juce::int64 MainComponent::presetFolderStamp() const
{
    juce::int64 stamp = 17;
    for (const auto& f : presets.getPresetFiles())
        stamp = stamp * 31 + f.getFileName().hashCode64() + f.getLastModificationTime().toMilliseconds();
    return stamp;
}

void MainComponent::refreshPresetList()
{
    presetStamp = presetFolderStamp();
    presetFilesByNumber = presets.getPresetFiles();
    const auto sort = presetSort();

    // amp, captador e "meus" vem de dentro do arquivo: le so os que mudaram desde a ultima vez
    const bool needsContent = sort == PresetSort::amp || sort == PresetSort::pickup || sort == PresetSort::mine;
    std::vector<PresetSorting::Info> infos;
    std::map<juce::String, std::pair<juce::int64, PresetSorting::Info>> cache;
    for (const auto& f : presetFilesByNumber)
    {
        PresetSorting::Info info;
        info.file = f;
        info.name = f.getFileNameWithoutExtension();
        if (needsContent)
        {
            const auto stamp = f.getLastModificationTime().toMilliseconds();
            const auto it = presetInfoCache.find (f.getFileName());
            info = it != presetInfoCache.end() && it->second.first == stamp ? it->second.second : PresetSorting::read (f);
            cache[f.getFileName()] = { stamp, info };
        }
        infos.push_back (std::move (info));
    }
    if (needsContent) presetInfoCache = std::move (cache);

    // os titulos dos grupos nao contam no indice da caixa: o indice continua igual ao de presetFiles
    presetFiles.clearQuick();
    presetBox.clear (juce::dontSendNotification);
    int selected = -1;
    const auto recent = juce::StringArray::fromLines (appProperties.getUserSettings()->getValue ("recentPresets"));
    for (const auto& group : PresetSorting::sort (std::move (infos), sort, recent))
    {
        if (group.heading.isNotEmpty()) presetBox.addSectionHeading (group.heading);
        for (const auto& info : group.items)
        {
            presetFiles.add (info.file);
            presetBox.addItem (info.name, presetFiles.size());
            if (info.name == presets.currentName) selected = presetFiles.size() - 1;
        }
    }
    if (selected >= 0) presetBox.setSelectedItemIndex (selected, juce::dontSendNotification);
    else presetBox.setText (presets.currentName, juce::dontSendNotification);

    sortButton.setToggleState (sort != PresetSort::number, juce::dontSendNotification);
    sortButton.setTooltip ("Sort the preset list (now: " + PresetSorting::modeName (sort) + ")");
}

PresetSort MainComponent::presetSort()
{
    return PresetSorting::fromInt (appProperties.getUserSettings()->getIntValue ("presetSort", 0));
}

void MainComponent::showSortMenu()
{
    const auto current = presetSort();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Sort presets by");
    const auto& modes = PresetSorting::modes();
    for (size_t i = 0; i < modes.size(); ++i)
        menu.addItem ((int) i + 1, modes[i].second, true, modes[i].first == current);
    menu.addSeparator();
    menu.addItem (-1, "MIDI Program Change keeps following the numbers", false, false);

    juce::Component::SafePointer<MainComponent> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sortButton), [safe] (int r)
    {
        if (safe == nullptr || ! juce::isPositiveAndBelow (r - 1, (int) PresetSorting::modes().size())) return;
        const auto mode = PresetSorting::modes()[(size_t) r - 1].first;
        auto* s = safe->appProperties.getUserSettings();
        s->setValue ("presetSort", (int) mode);
        s->saveIfNeeded();
        safe->refreshPresetList();
        safe->recLabel.setText ("Presets sorted by: " + PresetSorting::modeName (mode), juce::dontSendNotification);
    });
}

void MainComponent::noteRecentPreset (const juce::String& name)
{
    if (name.isEmpty()) return;
    auto* s = appProperties.getUserSettings();
    auto recent = juce::StringArray::fromLines (s->getValue ("recentPresets"));
    recent.removeEmptyStrings();
    recent.removeString (name);
    recent.insert (0, name);
    recent.removeRange (200, recent.size());
    s->setValue ("recentPresets", recent.joinIntoString ("\n"));
}

void MainComponent::stepPreset (int delta)
{
    // no palco com setlist: anda pelas musicas (sem dar a volta, para nao pular para o inicio por engano)
    if (stage != nullptr && stage->isVisible() && ! activeSetlist.songs.empty())
    {
        setlistPos = juce::jlimit (0, (int) activeSetlist.songs.size() - 1, setlistPos + delta);
        loadPresetNamed (activeSetlist.songs[(size_t) setlistPos].preset);
        updateStage();
        return;
    }
    if (presetFiles.isEmpty()) return;
    int idx = presetBox.getSelectedItemIndex();
    idx = idx < 0 ? (delta > 0 ? 0 : presetFiles.size() - 1)
                  : (idx + delta + presetFiles.size()) % presetFiles.size();
    presetBox.setSelectedItemIndex (idx, juce::sendNotificationSync);
}

void MainComponent::savePreset()
{
    if (presets.currentName.isEmpty())
    {
        savePresetAs();
        return;
    }
    presets.save (presets.currentName);
    refreshPresetList();
    recLabel.setText ("Preset saved: " + presets.currentName, juce::dontSendNotification);
}

void MainComponent::savePresetAs()
{
    auto* w = new juce::AlertWindow ("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", presets.currentName);
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
    {
        if (safe == nullptr || result != 1) return;
        const auto name = w->getTextEditorContents ("name").trim();
        if (name.isEmpty()) return;
        if (safe->presets.save (name))
        {
            safe->refreshPresetList();
            safe->recLabel.setText ("Preset saved: " + safe->presets.currentName, juce::dontSendNotification);
        }
    }), true);
}

void MainComponent::deletePreset()
{
    const int idx = presetBox.getSelectedItemIndex();
    if (! juce::isPositiveAndBelow (idx, presetFiles.size())) return;
    const auto file = presetFiles[idx];

    juce::Component::SafePointer<MainComponent> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Delete preset")
                                      .withMessage ("Move \"" + file.getFileNameWithoutExtension() + "\" to the Recycle Bin?")
                                      .withButton ("Delete")
                                      .withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [safe, file] (int result)
                                  {
                                      if (safe == nullptr || result != 1) return;
                                      safe->presets.remove (file);
                                      safe->refreshPresetList();
                                  });
}

//==============================================================================
void MainComponent::showShareMenu()
{
    const int idx = presetBox.getSelectedItemIndex();
    const auto current = juce::isPositiveAndBelow (idx, presetFiles.size()) ? presetFiles[idx] : juce::File();
    const auto mine = presets.getUserPresetFiles();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Share presets");
    menu.addItem (1, "Import presets or setlists...  (or drag the file onto this window)");
    menu.addSeparator();
    menu.addItem (2, current.existsAsFile() ? "Export \"" + current.getFileNameWithoutExtension() + "\"..." : juce::String ("Export this preset..."),
                  current.existsAsFile());
    menu.addItem (3, "Export all my presets (" + juce::String (mine.size()) + ")...", ! mine.isEmpty());
    const auto setlists = Setlist::names();
    juce::PopupMenu setlistMenu;
    for (int i = 0; i < setlists.size(); ++i)
        setlistMenu.addItem (100 + i, setlists[i] + "  (" + juce::String (Setlist::load (setlists[i]).songs.size()) + " songs)");
    menu.addSubMenu ("Export a setlist with its presets", setlistMenu, ! setlists.isEmpty());
    menu.addSeparator();
    menu.addItem (4, "Open the presets folder");

    juce::Component::SafePointer<MainComponent> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&shareButton), [safe, current, mine, setlists] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1)
        {
            safe->shareChooser = std::make_unique<juce::FileChooser> (
                "Import presets", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"),
                juce::String ("*") + PresetManager::packExtension + ";*" + PresetManager::extension + ";*.zip;*.timbre;*" + PresetManager::setlistExtension);
            safe->shareChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                                 | juce::FileBrowserComponent::canSelectMultipleItems,
                                             [safe] (const juce::FileChooser& fc)
                                             {
                                                 if (safe != nullptr && ! fc.getResults().isEmpty()) safe->importPresetFiles (fc.getResults());
                                             });
        }
        else if (r == 2) safe->exportPresets ({ current }, current.getFileNameWithoutExtension());
        else if (r == 3) safe->exportPresets (mine, "My BundFx presets");
        else if (r == 4) { PresetManager::getFolder().createDirectory(); PresetManager::getFolder().startAsProcess(); }
        else if (r >= 100 && r - 100 < setlists.size()) safe->exportSetlist (setlists[r - 100]);
    });
}

void MainComponent::exportSetlist (const juce::String& name)
{
    // o show inteiro: a setlist e cada preset que ela usa (com IRs e capturas)
    const auto setlist = Setlist::load (name);
    juce::Array<juce::File> files;
    juce::StringArray missing;
    for (const auto& song : setlist.songs)
    {
        auto f = PresetManager::getFolder().getChildFile (song.preset + PresetManager::extension);
        if (! f.existsAsFile()) f = f.withFileExtension (".timbre");
        if (f.existsAsFile()) files.addIfNotAlreadyThere (f);
        else missing.addIfNotAlreadyThere ("preset \"" + song.preset + "\"");
    }
    exportPresets (files, name, { setlist.file() }, missing);
}

void MainComponent::exportPresets (const juce::Array<juce::File>& files, const juce::String& defaultName,
                                   const juce::Array<juce::File>& setlists, const juce::StringArray& missingPresets)
{
    const auto start = juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                           .getChildFile (juce::File::createLegalFileName (defaultName) + PresetManager::packExtension);
    shareChooser = std::make_unique<juce::FileChooser> ("Export presets", start, juce::String ("*") + PresetManager::packExtension);

    juce::Component::SafePointer<MainComponent> safe (this);
    shareChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [safe, files, setlists, missingPresets] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        const auto dest = fc.getResult().withFileExtension (PresetManager::packExtension);
        auto res = safe->presets.exportPack (files, dest, setlists);
        res.missing.addArray (missingPresets, 0);
        if (! res.ok)
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Export presets").withMessage (res.error).withButton ("OK")
                                              .withAssociatedComponent (safe.getComponent()), nullptr);
            return;
        }
        juce::String msg = "Exported " + juce::String (res.setlists > 0 ? "setlist + " : "")
                           + (res.presets == 1 ? juce::String ("1 preset") : juce::String (res.presets) + " presets");
        if (res.files > 0) msg << " + " << res.files << (res.files == 1 ? " IR/capture" : " IRs/captures");
        safe->recLabel.setText (msg, juce::dontSendNotification);
        dest.revealToUser();   // pronto para arrastar no WhatsApp/e-mail

        if (! res.missing.isEmpty())
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon)
                                              .withTitle ("Export presets")
                                              .withMessage ("Saved " + dest.getFileName() + ", but these files are not on this PC, so they "
                                                            "were left out:\n\n" + res.missing.joinIntoString ("\n")
                                                            + "\n\nWhoever has a file with the same name will hear it.")
                                              .withButton ("OK").withAssociatedComponent (safe.getComponent()), nullptr);
    });
}

void MainComponent::importPresetFiles (const juce::Array<juce::File>& files)
{
    const auto res = presets.importFiles (files);
    refreshPresetList();

    juce::String msg;
    if (res.imported.size() == 1) msg = "Imported: " + res.imported[0];
    else if (res.imported.size() > 1) msg = "Imported " + juce::String (res.imported.size()) + " presets";
    if (res.files > 0) msg << (msg.isEmpty() ? "Copied " : " + ") << res.files << (res.files == 1 ? " IR/capture" : " IRs/captures");
    if (! res.unchanged.isEmpty())
        msg << (msg.isEmpty() ? "" : "; ") << (res.unchanged.size() == 1 ? "already in the list: " + res.unchanged[0]
                                                                         : juce::String (res.unchanged.size()) + " already in the list");

    // um preset so: ja abre (e o que se espera ao arrastar o arquivo que o amigo mandou)
    if (res.imported.size() == 1) loadPresetNamed (res.imported[0]);
    else if (res.imported.isEmpty() && res.unchanged.size() == 1) loadPresetNamed (res.unchanged[0]);
    if (res.setlists.size() == 1) msg = "Imported setlist \"" + res.setlists[0] + "\"" + (msg.isEmpty() ? juce::String() : " + " + msg.fromFirstOccurrenceOf ("Imported ", false, false));
    else if (res.setlists.size() > 1) msg = "Imported " + juce::String (res.setlists.size()) + " setlists" + (msg.isEmpty() ? juce::String() : "; " + msg);
    else if (! res.setlistsUnchanged.isEmpty() && msg.isEmpty()) msg = "Setlist already in the list: " + res.setlistsUnchanged.joinIntoString (", ");

    // um show recebido: ja fica escolhido no palco (abre na primeira musica)
    if (res.setlists.size() == 1) chooseSetlist (res.setlists[0]);
    else if (stage != nullptr) updateStage();
    if (msg.isNotEmpty() && ! recLabel.getText().startsWith ("Missing ")) recLabel.setText (msg, juce::dontSendNotification);

    if (! res.errors.isEmpty())
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Import presets")
                                          .withMessage ((msg.isNotEmpty() ? msg + ".\n\n" : juce::String()) + "Could not import:\n"
                                                        + res.errors.joinIntoString ("\n"))
                                          .withButton ("OK").withAssociatedComponent (this), nullptr);
}

//==============================================================================
void MainComponent::toggleRecording()
{
    if (processor.isRecording())
    {
        processor.stopRecording();
        recButton.setButtonText ("Record");
        recButton.setColour (juce::TextButton::buttonColourId, colours::raised);
        recLabel.setText ("Saved: " + processor.getLastRecording().getFileName(), juce::dontSendNotification);
        diToggle.setEnabled (true);
        return;
    }

    if (deviceManager.getCurrentAudioDevice() == nullptr)
    {
        recLabel.setText ("Open an audio device before recording", juce::dontSendNotification);
        return;
    }

    const auto file = processor.startRecording (diToggle.getToggleState());
    if (file == juce::File())
    {
        recLabel.setText ("Could not create the recording file", juce::dontSendNotification);
        return;
    }
    recButton.setButtonText ("Stop");
    recButton.setColour (juce::TextButton::buttonColourId, colours::record);
    diToggle.setEnabled (false);
}

namespace
{
    /** Converte as gravacoes escolhidas, uma por vez, fora da thread da interface. */
    struct Mp3ExportJob : juce::ThreadPoolJob
    {
        struct Summary { juce::Array<juce::File> made; juce::StringArray errors; juce::int64 before = 0, after = 0; };

        Mp3ExportJob (juce::Array<juce::File> f, std::function<void (float)> p, std::function<void (const Summary&)> d)
            : juce::ThreadPoolJob ("BundFx MP3 export"), files (std::move (f)), onProgress (std::move (p)), onDone (std::move (d)) {}

        JobStatus runJob() override
        {
            Summary s;
            for (int i = 0; i < files.size(); ++i)
            {
                const auto& f = files.getReference (i);
                const auto r = RecordingExport::toMp3 (f, RecordingExport::mp3For (f), [&] (float p)
                {
                    onProgress (((float) i + p) / (float) files.size());
                    return ! shouldExit();
                });
                if (shouldExit()) return jobHasFinished;
                if (r.ok) { s.made.add (r.file); s.before += r.sourceBytes; s.after += r.bytes; }
                else s.errors.add (f.getFileName() + ": " + r.error);
            }
            onDone (s);
            return jobHasFinished;
        }

        juce::Array<juce::File> files;
        std::function<void (float)> onProgress;
        std::function<void (const Summary&)> onDone;
    };
}

void MainComponent::exportRecordingsAsMp3()
{
    if (exportPool.getNumJobs() > 0) { recLabel.setText ("Still exporting the last MP3s...", juce::dontSendNotification); return; }

    auto folder = GuitarProcessor::getRecordingsFolder();
    folder.createDirectory();
    const auto last = processor.getLastRecording();
    // a ultima gravacao ja vem escolhida: Stop, Export MP3, Open
    const auto start = (last.existsAsFile() && ! processor.isRecording()) ? last : folder;
    recChooser = std::make_unique<juce::FileChooser> ("Export recordings as MP3 (you can pick several)", start, "*.wav;*.flac;*.aif;*.aiff");

    juce::Component::SafePointer<MainComponent> safe (this);
    recChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::canSelectMultipleItems,
                             [safe] (const juce::FileChooser& fc)
                             {
                                 if (safe != nullptr && ! fc.getResults().isEmpty()) safe->startMp3Export (fc.getResults());
                             });
}

void MainComponent::startMp3Export (juce::Array<juce::File> files)
{
    // o arquivo que ainda esta sendo gravado fica de fora (e o DI dele)
    if (processor.isRecording())
    {
        const auto busy = processor.getLastRecording().getFileNameWithoutExtension();
        files.removeIf ([&busy] (const juce::File& f) { return f.getFileNameWithoutExtension().startsWith (busy); });
        if (files.isEmpty()) { recLabel.setText ("Stop the recording before exporting it", juce::dontSendNotification); return; }
    }

    exportButton.setEnabled (false);
    recLabel.setText ("Exporting MP3...", juce::dontSendNotification);
    juce::Component::SafePointer<MainComponent> safe (this);
    auto lastShown = std::make_shared<std::atomic<int>> (-1);

    auto progress = [safe, lastShown] (float p)
    {
        const int pct = juce::jlimit (0, 99, (int) (p * 100.0f));
        if (lastShown->exchange (pct) == pct) return;
        juce::MessageManager::callAsync ([safe, pct]
        {
            if (safe != nullptr && ! safe->processor.isRecording())
                safe->recLabel.setText ("Exporting MP3...  " + juce::String (pct) + "%", juce::dontSendNotification);
        });
    };

    auto done = [safe] (const Mp3ExportJob::Summary& s)
    {
        juce::MessageManager::callAsync ([safe, s]
        {
            if (safe == nullptr) return;
            safe->exportButton.setEnabled (true);
            const auto size = [] (juce::int64 b) { return juce::File::descriptionOfSizeInBytes (b); };
            if (! s.made.isEmpty())
            {
                const double ratio = s.after > 0 ? (double) s.before / (double) s.after : 0.0;
                juce::String msg = s.made.size() == 1 ? "Exported " + s.made[0].getFileName() + " (" + size (s.after)
                                                      : "Exported " + juce::String (s.made.size()) + " MP3s (" + size (s.after);
                if (ratio >= 1.5) msg << ", " << juce::roundToInt (ratio) << "x smaller";
                safe->recLabel.setText (msg + ")", juce::dontSendNotification);
                s.made[0].revealToUser();   // pronto para arrastar no WhatsApp/e-mail
            }
            else safe->recLabel.setText ("MP3 export failed", juce::dontSendNotification);

            if (! s.errors.isEmpty())
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                                  .withTitle ("Export MP3")
                                                  .withMessage ("Could not export:\n\n" + s.errors.joinIntoString ("\n"))
                                                  .withButton ("OK").withAssociatedComponent (safe.getComponent()), nullptr);
        });
    };

    exportPool.addJob (new Mp3ExportJob (std::move (files), progress, done), true);
}

void MainComponent::setTunerVisible (bool shouldShow)
{
    tunerPanel.setVisible (shouldShow);
    paramPanel.setVisible (! shouldShow);
    tunerButton.setToggleState (shouldShow, juce::dontSendNotification);
}

//==============================================================================
void MainComponent::timerCallback()
{
    handleMidiActions();
    processor.updateSceneSpillover();
    const float in = processor.takeInputPeak();
    const float out = processor.takeOutputPeak();
    inMeter = juce::jmax (in, inMeter * 0.86f);
    outMeter = juce::jmax (out, outMeter * 0.86f);
    chainView.setMeterLevels (inMeter, outMeter, processor.isGateOpen());

    static int tick = 0;
    // presets copiados/apagados direto na pasta (ou pelo Explorer): a lista acompanha, ~1x por segundo
    if (tick % 36 == 0 && ! presetBox.isPopupActive() && presetFolderStamp() != presetStamp)
        refreshPresetList();
    if (++tick % 6 == 0)
    {
        updateHistory();
        refreshPickup();   // cena trocada (tambem por MIDI ou no palco), desfazer, A/B...
        chainView.repaint();
        if (standalone && tick % 60 == 0) enableMidiInputs();   // controle MIDI ligado com o app aberto
        const auto status = deviceStatus();
        if (status != lastStatus) { statusLabel.setText (status, juce::dontSendNotification); lastStatus = status; }
    }

    if (processor.isRecording())
    {
        const int secs = (int) processor.getRecordedSeconds();
        recLabel.setText (juce::String::formatted ("Recording  %02d:%02d", secs / 60, secs % 60), juce::dontSendNotification);
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    // fundo: luz suave vindo de cima
    const auto bounds = getLocalBounds().toFloat();
    juce::ColourGradient bg (colours::bgGlow, bounds.getCentreX(), -bounds.getHeight() * 0.15f,
                             colours::bgEdge, bounds.getCentreX(), bounds.getHeight() * 1.05f, true);
    bg.addColour (0.55, colours::background);
    g.setGradientFill (bg);
    g.fillAll();

    // barra superior
    auto top = getLocalBounds().removeFromTop (64).toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1f2227), 0, 0, juce::Colour (0xff16181c), 0, top.getBottom(), false));
    g.fillRect (top);
    g.setColour (juce::Colour (0xff2a2e35));
    g.drawHorizontalLine ((int) top.getBottom() - 1, 0.0f, bounds.getWidth());
    for (int i = 1; i <= 4; ++i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.10f - 0.02f * (float) i));
        g.drawHorizontalLine ((int) top.getBottom() + i - 1, 0.0f, bounds.getWidth());
    }

    // logo: marca + "Bund" + "Fx" no gradiente da marca
    auto logo = logoArea.toFloat();
    draw::logo (g, logo.removeFromLeft (52.0f).withSizeKeepingCentre (52.0f, 34.0f), 3.2f);
    logo.removeFromLeft (8.0f);
    g.setFont (fonts::heading (25.0f));
    const float bundW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), "Bund");
    g.setColour (colours::text);
    g.drawText ("Bund", logo, juce::Justification::centredLeft);
    auto fx = logo.withTrimmedLeft (bundW + 0.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff9b87f5), fx.getX(), 0, juce::Colour (0xff4cc38a), fx.getX() + 30.0f, 0, false));
    g.drawText ("Fx", fx, juce::Justification::centredLeft);

    // barra de status
    auto bottom = getLocalBounds().removeFromBottom (32).toFloat();
    g.setColour (colours::bgEdge);
    g.fillRect (bottom);
    g.setColour (juce::Colour (0xff23262b));
    g.drawHorizontalLine ((int) bottom.getY(), 0.0f, bounds.getWidth());
}

void MainComponent::resized()
{
    auto b = getLocalBounds();

    auto top = b.removeFromTop (64).reduced (16, 14);
    logoArea = top.removeFromLeft (150).withTrimmedTop (-4).withTrimmedBottom (-4);
    top.removeFromLeft (14);
    auto place = [] (juce::Component& c, juce::Rectangle<int>& row, int w, bool fromLeft, int space = 8)
    {
        c.setBounds (fromLeft ? row.removeFromLeft (w) : row.removeFromRight (w));
        if (fromLeft) row.removeFromLeft (space); else row.removeFromRight (space);
    };
    place (recButton, top, 88, false);
    place (diToggle, top, 104, false);
    place (tunerButton, top, 80, false, 18);
    if (standalone) place (stageButton, top, 76, false);

    const int fixedLeft = 34 + 34 + 34 + 64 + 84 + 70 + 64 + 18 + 62 + 62 + 18 + 38 + 38 + 8 * 8;
    const int boxW = juce::jlimit (150, 260, top.getWidth() - fixedLeft);
    place (prevButton, top, 34, true);
    place (presetBox, top, boxW, true);
    pickupBadge.setBounds (presetBox.getRight() - 30 - 24, presetBox.getY(), 24, presetBox.getHeight());
    place (nextButton, top, 34, true);
    place (sortButton, top, 34, true);
    place (saveButton, top, 64, true);
    place (saveAsButton, top, 84, true);
    place (deleteButton, top, 70, true);
    place (shareButton, top, 64, true, 18);
    place (undoButton, top, 62, true);
    place (redoButton, top, 62, true, 18);
    place (aButton, top, 38, true, 0);
    place (bButton, top, 38, true);

    auto bottom = b.removeFromBottom (32).reduced (16, 4);
    place (midiButton, bottom, 70, false);
    if (standalone)
    {
        place (audioButton, bottom, 120, false);
        place (folderButton, bottom, 104, false);
        place (exportButton, bottom, 100, false, 16);
    }
    if (versionButton != nullptr)
    {
        const int w = versionButton->getToggleState() ? 190 : 64;
        versionButton->setBounds (bottom.removeFromRight (w));
        bottom.removeFromRight (8);
    }
    recLabel.setBounds (bottom.removeFromRight (300));
    statusLabel.setBounds (bottom);

    b.reduce (16, 14);
    dock->setBounds (b.removeFromBottom (64));
    b.removeFromBottom (14);
    chainView.setBounds (b.removeFromTop (204).expanded (16, 0).withTrimmedTop (-6));
    {
        // no cabecalho da cadeia, entre "SIGNAL CHAIN" e o botao de mostrar/esconder blocos
        const auto cb = chainView.getBounds();
        const int w = juce::jlimit (300, 520, cb.getWidth() - 16 - 120 - 140 - 24 - 16);
        sceneBar.setBounds (cb.getRight() - 16 - 140 - 16 - w, cb.getY() + 8, w, 26);
    }
    b.removeFromTop (12);
    paramPanel.setBounds (b);
    tunerPanel.setBounds (b);
    if (stage != nullptr) stage->setBounds (getLocalBounds());
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const bool onStage = stage != nullptr && stage->isVisible();
    if (key == juce::KeyPress::escapeKey)
    {
        if (processor.midiMap.getLearnTarget() >= 0)
        {
            processor.midiMap.cancelLearn();
            recLabel.setText ("MIDI learn cancelled", juce::dontSendNotification);
            return true;
        }
        if (onStage) { setStageVisible (false); return true; }
        return false;
    }
    if (onStage && key == juce::KeyPress::F11Key) { stage->onFullScreen(); return true; }
    for (int i = 0; i < GuitarProcessor::kNumScenes; ++i)
        if (key == juce::KeyPress (juce::KeyPress::F1Key + i)) { selectScene (i); return true; }
    if (onStage && ! key.getModifiers().isAnyModifierKeyDown())
    {
        const auto c = key.getTextCharacter();
        if (const int pedal = StageView::pedalForKey (c); pedal >= 0) { stage->togglePedal (pedal); return true; }
        if (c == 't' || c == 'T') { stage->setTunerVisible (! stage->isTunerVisible()); return true; }
        const int code = key.getKeyCode();
        if (code == juce::KeyPress::upKey)   { stepPreset (-1); return true; }
        if (code == juce::KeyPress::downKey) { stepPreset (1); return true; }
    }
    if (standalone && key == juce::KeyPress::spaceKey && processor.playAlong.getTrack() != nullptr)
    {
        processor.playAlong.setPlaying (! processor.playAlong.isPlaying());
        return true;
    }
    const auto cmd = juce::ModifierKeys::commandModifier;
    if (key == juce::KeyPress ('z', cmd, 0)) { undo(); return true; }
    if (key == juce::KeyPress ('y', cmd, 0) || key == juce::KeyPress ('z', cmd | juce::ModifierKeys::shiftModifier, 0)) { redo(); return true; }
    if (key == juce::KeyPress ('s', cmd, 0)) { savePreset(); return true; }
    if (key.getModifiers().isAnyModifierKeyDown()) return false;

    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::pageUpKey)    { stepPreset (-1); return true; }
    if (code == juce::KeyPress::rightKey || code == juce::KeyPress::pageDownKey) { stepPreset (1); return true; }
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (ch == 'r') { processor.looper.send (Looper::Command::recDub); return true; }
    if (ch == 'p') { processor.looper.send (Looper::Command::playStop); return true; }
    if (ch == 't') { setTunerVisible (! tunerPanel.isVisible()); return true; }
    return false;
}

//==============================================================================
juce::String MainComponent::snapshot()
{
    if (auto xml = processor.createStateXml())
        return xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
    return {};
}

void MainComponent::applySnapshot (const juce::String& xmlText)
{
    if (auto xml = juce::parseXML (xmlText))
    {
        processor.restoreStateXml (*xml);
        adoptNextSnapshot = true;   // o estado relido pode diferir em casas decimais: nao vira um passo novo
        lastSeen = xmlText;
        chainView.repaint();
        if (! tunerPanel.isVisible()) paramPanel.show (chainView.getSelection());
    }
}

/** Chamado a cada 200 ms: quando o som para de mudar por ~0,4 s, vira um passo do historico. */
void MainComponent::updateHistory()
{
    const auto now = snapshot();
    const double t = juce::Time::getMillisecondCounterHiRes();
    if (adoptNextSnapshot)
    {
        adoptNextSnapshot = false;
        if (juce::isPositiveAndBelow (historyIndex, (int) history.size())) history[(size_t) historyIndex] = now;
        lastSeen = now;
        return;
    }
    if (now != lastSeen) { lastSeen = now; lastChangeMs = t; return; }
    if (t - lastChangeMs < 400.0 || ! juce::isPositiveAndBelow (historyIndex, (int) history.size()) || history[(size_t) historyIndex] == now)
        return;

    history.resize ((size_t) historyIndex + 1);   // uma mudanca nova apaga o "refazer"
    history.push_back (now);
    if (history.size() > 100) history.erase (history.begin());
    historyIndex = (int) history.size() - 1;
    refreshHistoryButtons();
}

void MainComponent::undo()
{
    updateHistory();
    // mudanca recente ainda nao registrada: registra antes de voltar
    if (juce::isPositiveAndBelow (historyIndex, (int) history.size()) && snapshot() != history[(size_t) historyIndex])
    {
        history.resize ((size_t) historyIndex + 1);
        history.push_back (snapshot());
        historyIndex = (int) history.size() - 1;
    }
    if (historyIndex <= 0) return;
    --historyIndex;
    applySnapshot (history[(size_t) historyIndex]);
    refreshHistoryButtons();
    recLabel.setText ("Undo", juce::dontSendNotification);
}

void MainComponent::redo()
{
    if (historyIndex + 1 >= (int) history.size()) return;
    ++historyIndex;
    applySnapshot (history[(size_t) historyIndex]);
    refreshHistoryButtons();
    recLabel.setText ("Redo", juce::dontSendNotification);
}

void MainComponent::refreshHistoryButtons()
{
    undoButton.setEnabled (historyIndex > 0);
    redoButton.setEnabled (historyIndex + 1 < (int) history.size());
}

void MainComponent::selectAB (int slot)
{
    if (slot == abCurrent) return;
    abSlots[(size_t) abCurrent] = snapshot();
    if (abSlots[(size_t) slot].isEmpty())
        abSlots[(size_t) slot] = abSlots[(size_t) abCurrent];   // primeira vez: B comeca como copia de A
    else
        applySnapshot (abSlots[(size_t) slot]);
    abCurrent = slot;
    aButton.setToggleState (slot == 0, juce::dontSendNotification);
    bButton.setToggleState (slot == 1, juce::dontSendNotification);
    recLabel.setText (slot == 0 ? "Comparing: A" : "Comparing: B", juce::dontSendNotification);
}

//==============================================================================
// MIDI
void MainComponent::enableMidiInputs()
{
    // liga toda entrada MIDI nova; as que o usuario desligou na janela de MIDI ficam desligadas
    const auto off = juce::StringArray::fromTokens (appProperties.getUserSettings()->getValue ("midiDisabled"), "\n", "");
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (! off.contains (d.identifier) && ! deviceManager.isMidiInputDeviceEnabled (d.identifier))
            deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
}

void MainComponent::saveMidiMap()
{
    processor.midiMap.save (midiMapFile());
}

void MainComponent::showMidiSettings()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new MidiPanel (processor, standalone ? &deviceManager : nullptr, *appProperties.getUserSettings(),
                                 [safe] { if (safe != nullptr) safe->saveMidiMap(); });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (panel);
    o.dialogTitle = "MIDI";
    o.dialogBackgroundColour = colours::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    dialogs.add (o.launchAsync());
}

void MainComponent::showMidiMenu (int target)
{
    if (target < 0) return;
    const auto name = processor.midiMap.targetName (target);
    const int cc = processor.midiMap.ccFor (target);
    juce::PopupMenu m;
    m.addSectionHeader (name);
    m.addItem (1, cc >= 0 ? "MIDI learn  (now: CC " + juce::String (cc) + ")" : juce::String ("MIDI learn"));
    if (cc >= 0) m.addItem (2, "Remove MIDI assignment");
    m.addSeparator();
    m.addItem (3, "MIDI settings...");
    juce::Component::SafePointer<MainComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, target, name] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1)
        {
            safe->processor.midiMap.startLearn (target);
            safe->recLabel.setText ("MIDI learn: move a knob or press a footswitch for " + name + "  (Esc cancels)", juce::dontSendNotification);
        }
        if (r == 2) { safe->processor.midiMap.clearTarget (target); safe->saveMidiMap(); safe->recLabel.setText ("MIDI removed: " + name, juce::dontSendNotification); }
        if (r == 3) safe->showMidiSettings();
    });
}

void MainComponent::showParamMenu (const juce::String& paramId)
{
    showMidiMenu (processor.midiMap.paramTarget (paramId));
}

/** Acoes de pedal (proximo preset, looper...) e Program Change que chegaram pelo MIDI. */
void MainComponent::handleMidiActions()
{
    auto& map = processor.midiMap;
    const auto actions = map.takePendingActions();
    for (int a = 0; a < (int) MidiMap::Action::count; ++a)
    {
        if ((actions & (1u << a)) == 0) continue;
        switch ((MidiMap::Action) a)
        {
            case MidiMap::Action::nextPreset:     stepPreset (1); break;
            case MidiMap::Action::prevPreset:     stepPreset (-1); break;
            case MidiMap::Action::looperRecDub:   processor.looper.send (Looper::Command::recDub); break;
            case MidiMap::Action::looperPlayStop: processor.looper.send (Looper::Command::playStop); break;
            case MidiMap::Action::looperUndo:     processor.looper.send (Looper::Command::undo); break;
            case MidiMap::Action::tuner:
                if (stage != nullptr && stage->isVisible()) stage->setTunerVisible (! stage->isTunerVisible());
                else setTunerVisible (! tunerPanel.isVisible());
                break;
            case MidiMap::Action::stage:     if (stage != nullptr) setStageVisible (! stage->isVisible()); break;
            case MidiMap::Action::metronome: processor.drums.setRunning (! processor.drums.isRunning()); break;
            case MidiMap::Action::playAlong: processor.playAlong.setPlaying (! processor.playAlong.isPlaying()); break;
            case MidiMap::Action::scene1: case MidiMap::Action::scene2: case MidiMap::Action::scene3: case MidiMap::Action::scene4:
                selectScene (a - (int) MidiMap::Action::scene1);
                break;
            case MidiMap::Action::nextScene: selectScene ((processor.getCurrentScene() + 1) % GuitarProcessor::kNumScenes); break;
            default: break;
        }
    }

    const int pc = map.takePendingProgram();
    if (pc >= 0 && appProperties.getUserSettings()->getBoolValue ("midiProgramChange", false))
        selectProgram (pc);

    const bool changed = map.takeChanged();
    if (changed) saveMidiMap();
    const int learning = map.getLearnTarget();
    if (learning < 0 && learnShown >= 0 && changed)
    {
        const int cc = map.ccFor (learnShown);
        if (cc >= 0) recLabel.setText ("MIDI: CC " + juce::String (cc) + " -> " + map.targetName (learnShown), juce::dontSendNotification);
    }
    learnShown = learning;
}

//==============================================================================
// Palco e setlists
bool MainComponent::loadPresetNamed (const juce::String& name)
{
    for (int i = 0; i < presetFiles.size(); ++i)
        if (presetFiles[i].getFileNameWithoutExtension() == name)
        {
            presetBox.setSelectedItemIndex (i, juce::sendNotificationSync);
            return true;
        }
    recLabel.setText ("Preset not found: " + name, juce::dontSendNotification);
    return false;
}

void MainComponent::selectProgram (int program)
{
    if (stage != nullptr && stage->isVisible() && ! activeSetlist.songs.empty())
    {
        if (program < (int) activeSetlist.songs.size())
        {
            setlistPos = program;
            loadPresetNamed (activeSetlist.songs[(size_t) program].preset);
        }
    }
    else if (juce::isPositiveAndBelow (program, presetFilesByNumber.size()))
        loadPresetNamed (presetFilesByNumber[program].getFileNameWithoutExtension());   // pelo numero, qualquer que seja a ordem da lista
    updateStage();
}

void MainComponent::selectScene (int index)
{
    if (index == processor.getCurrentScene()) return;
    processor.selectScene (index);
    adoptNextSnapshot = true;   // trocar de cena nao e uma edicao (o desfazer continua nas edicoes)
    chainView.repaint();
    sceneBar.repaint();
    if (stage != nullptr) stage->repaint();
    if (! tunerPanel.isVisible()) paramPanel.show (chainView.getSelection());
    recLabel.setText ("Scene " + juce::String (index + 1) + ": " + processor.getSceneName (index), juce::dontSendNotification);
}

void MainComponent::startSceneLearn (int target)
{
    processor.midiMap.startLearn (target);
    recLabel.setText ("MIDI learn: press a footswitch for " + processor.midiMap.targetName (target) + "  (Esc cancels)", juce::dontSendNotification);
}

void MainComponent::setStageVisible (bool shouldShow)
{
    if (stage == nullptr) return;
    if (shouldShow)
    {
        setTunerVisible (false);
        stage->setSetlists (Setlist::names(), activeSetlist.name);
        // abre na musica do preset atual, se ele estiver na setlist
        for (size_t i = 0; i < activeSetlist.songs.size(); ++i)
            if (activeSetlist.songs[i].preset == presets.currentName) { setlistPos = (int) i; break; }
        updateStage();
        // esconde a tela de edicao por baixo (nao pinta a toa nem aparece para leitores de tela)
        hiddenForStage.clear();
        for (auto* c : getChildren())
            if (c != stage.get() && c->isVisible()) { hiddenForStage.add (c); c->setVisible (false); }
        stage->setVisible (true);
        stage->toFront (true);
    }
    else
    {
        if (juce::Desktop::getInstance().getKioskModeComponent() == getTopLevelComponent())
        {
            juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
            stage->setFullScreenState (false);
        }
        stage->setVisible (false);
        for (auto& c : hiddenForStage) if (c != nullptr) c->setVisible (true);
        hiddenForStage.clear();
        grabKeyboardFocus();
    }
}

void MainComponent::updateStage()
{
    if (stage == nullptr) return;
    stage->setPickup (Pickup::parse (processor.getPickup()), GuitarLayout::find (appProperties.getUserSettings()->getValue ("myGuitar")));
    const auto current = presets.currentName.isNotEmpty() ? presets.currentName : presetBox.getText();
    if (! activeSetlist.songs.empty())
    {
        const int n = (int) activeSetlist.songs.size();
        setlistPos = juce::jlimit (0, n - 1, setlistPos);
        const auto& songs = activeSetlist.songs;
        const auto& song = songs[(size_t) setlistPos];
        stage->setInfo (current,
                        setlistPos > 0 ? songs[(size_t) setlistPos - 1].preset : juce::String(),
                        setlistPos + 1 < n ? songs[(size_t) setlistPos + 1].preset : juce::String ("(end of set)"),
                        activeSetlist.name.toUpperCase() + "   -   SONG " + juce::String (setlistPos + 1) + " OF " + juce::String (n),
                        song.preset == current ? song.note : juce::String());
        return;
    }
    const int n = presetFiles.size();
    const int idx = presetBox.getSelectedItemIndex();
    auto nameAt = [this, n] (int i) { return n > 0 ? presetFiles[(i + n) % n].getFileNameWithoutExtension() : juce::String(); };
    stage->setInfo (current, idx >= 0 ? nameAt (idx - 1) : juce::String(), idx >= 0 ? nameAt (idx + 1) : juce::String(),
                    idx >= 0 ? "PRESET " + juce::String (idx + 1) + " OF " + juce::String (n) : juce::String(), {});
}

void MainComponent::refreshPickup (bool force)
{
    const int scene = processor.getCurrentScene();
    const bool fromScene = processor.getScenePickup (scene).isNotEmpty();
    const auto guitarId = appProperties.getUserSettings()->getValue ("myGuitar");
    const auto now = processor.getPickup() + (fromScene ? "|" + processor.getSceneName (scene) : juce::String()) + "|" + guitarId;
    if (now == shownPickup && ! force) return;
    shownPickup = now;
    const auto pickup = Pickup::parse (processor.getPickup());
    const auto* guitar = GuitarLayout::find (guitarId);
    pickupBadge.setPickup (pickup, fromScene ? processor.getSceneName (scene) : juce::String(), guitar);
    if (stage != nullptr) stage->setPickup (pickup, guitar);
}

void MainComponent::showPickupMenu()
{
    // posicoes x tipos; o id diz qual (base + posicao*10 + tipo)
    static const int kPositions[] = { Pickup::neck, Pickup::middle, Pickup::bridge, Pickup::neck | Pickup::middle,
                                      Pickup::middle | Pickup::bridge, Pickup::neck | Pickup::bridge };
    static const char* kPositionNames[] = { "Neck", "Middle", "Bridge", "Neck + middle", "Middle + bridge", "Neck + bridge" };
    static const Pickup::Type kTypes[] = { Pickup::single, Pickup::humbucker, Pickup::p90, Pickup::either };
    static const char* kTypeNames[] = { "Single coil", "Humbucker", "P90", "Single coil or humbucker" };
    enum { presetBase = 1000, sceneBase = 2000, noneId = 900, sameAsPresetId = 2900, guitarBase = 3000, noGuitarId = 3900 };

    auto build = [] (juce::PopupMenu& menu, const Pickup& current, int base)
    {
        for (int p = 0; p < 6; ++p)
        {
            juce::PopupMenu types;
            for (int t = 0; t < 4; ++t)
                types.addItem (base + p * 10 + t, kTypeNames[t], true, current.positions == kPositions[p] && current.type == kTypes[t]);
            menu.addSubMenu (kPositionNames[p], types, true, nullptr, current.positions == kPositions[p]);
        }
    };

    const int scene = processor.getCurrentScene();
    const auto presetPickup = Pickup::parse (processor.getPresetPickup());
    const auto scenePickup = Pickup::parse (processor.getScenePickup (scene));

    juce::PopupMenu m;
    m.addSectionHeader ("Recommended pickup for this preset");
    build (m, presetPickup, presetBase);
    m.addItem (noneId, "None (any pickup)", true, ! presetPickup.isSet());
    if (processor.isSceneUsed (scene))
    {
        juce::PopupMenu sm;
        build (sm, scenePickup, sceneBase);
        sm.addItem (sameAsPresetId, "Same as the preset", true, ! scenePickup.isSet());
        m.addSeparator();
        m.addSubMenu ("Only in scene \"" + processor.getSceneName (scene) + "\"", sm, true, nullptr, scenePickup.isSet());
    }
    m.addSeparator();
    m.addItem (-1, "Save the preset to keep it. It goes along in Share > Export.", false, false);
    {
        // a guitarra de quem toca: o icone passa a mostrar a posicao equivalente dela (vale para todos os presets)
        juce::PopupMenu gm;
        const auto current = appProperties.getUserSettings()->getValue ("myGuitar");
        const auto& layouts = GuitarLayout::all();
        for (int i = 0; i < (int) layouts.size(); ++i)
            gm.addItem (guitarBase + i, layouts[(size_t) i].name, true, current == layouts[(size_t) i].id);
        gm.addSeparator();
        gm.addItem (noGuitarId, "Not set (show the preset's pickup)", true, GuitarLayout::find (current) == nullptr);
        m.addSeparator();
        m.addSubMenu ("My guitar", gm, true, nullptr, GuitarLayout::find (current) != nullptr);
    }

    juce::Component::SafePointer<MainComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pickupBadge), [safe, scene] (int id)
    {
        if (safe == nullptr || id <= 0) return;
        if (id >= guitarBase)
        {
            const auto& layouts = GuitarLayout::all();
            auto* props = safe->appProperties.getUserSettings();
            if (id == noGuitarId) props->removeValue ("myGuitar");
            else if (juce::isPositiveAndBelow (id - guitarBase, (int) layouts.size())) props->setValue ("myGuitar", layouts[(size_t) (id - guitarBase)].id);
            props->saveIfNeeded();
            safe->refreshPickup (true);
            safe->updateStage();
            return;
        }
        auto& proc = safe->processor;
        auto choice = [] (int rel)
        {
            Pickup p;
            p.positions = kPositions[juce::jlimit (0, 5, rel / 10)];
            p.type = kTypes[juce::jlimit (0, 3, rel % 10)];
            return p.toString();
        };
        if (id == noneId) proc.setPresetPickup ({});
        else if (id == sameAsPresetId) proc.setScenePickup (scene, {});
        else if (id >= sceneBase) proc.setScenePickup (scene, choice (id - sceneBase));
        else if (id >= presetBase) proc.setPresetPickup (choice (id - presetBase));
        safe->refreshPickup (true);
        safe->updateHistory();
    });
}

void MainComponent::chooseSetlist (const juce::String& name)
{
    activeSetlist = name.isNotEmpty() ? Setlist::load (name) : Setlist {};
    appProperties.getUserSettings()->setValue ("activeSetlist", activeSetlist.name);
    setlistPos = 0;
    if (! activeSetlist.songs.empty()) loadPresetNamed (activeSetlist.songs[0].preset);
    updateStage();
}

void MainComponent::showSetlistEditor()
{
    juce::StringArray names;
    for (const auto& f : presetFiles) names.add (f.getFileNameWithoutExtension());
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* editor = new SetlistEditor (names, activeSetlist.name, [safe]
    {
        if (safe == nullptr || safe->stage == nullptr) return;
        const auto all = Setlist::names();
        if (safe->activeSetlist.name.isNotEmpty())
            safe->activeSetlist = all.contains (safe->activeSetlist.name) ? Setlist::load (safe->activeSetlist.name) : Setlist {};
        safe->stage->setSetlists (all, safe->activeSetlist.name);
        safe->updateStage();
    });
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (editor);
    o.dialogTitle = "Setlists";
    o.dialogBackgroundColour = colours::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    dialogs.add (o.launchAsync());
}

//==============================================================================
void MainComponent::openFromCommandLine (const juce::String& commandLine)
{
    juce::Array<juce::File> files;
    for (auto arg : juce::StringArray::fromTokens (commandLine, true))
    {
        arg = arg.unquoted().trim();
        if (arg.isNotEmpty() && juce::File::isAbsolutePath (arg) && PresetManager::isImportable (juce::File (arg)))
            files.add (juce::File (arg));
    }
    if (! files.isEmpty()) importPresetFiles (files);
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.isEmpty()) return false;
    for (const auto& f : files)
        if (PresetManager::isImportable (juce::File (f))) return true;
    return standalone && PlayAlongStrip::isAudioFile (files[0]);
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    juce::Array<juce::File> presetDrops;
    for (const auto& f : files)
        if (PresetManager::isImportable (juce::File (f))) presetDrops.add (juce::File (f));
    if (! presetDrops.isEmpty()) { importPresetFiles (presetDrops); return; }

    if (! isInterestedInFileDrag (files) || dock->getPlayAlong() == nullptr) return;
    dock->showTab (PracticeDock::playAlongTab);
    dock->getPlayAlong()->loadFile (juce::File (files[0]));
}

} // namespace timbre
