#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "ParamPanel.h"
#include "TunerPanel.h"
#include "PracticeDock.h"
#include "MidiPanel.h"
#include "StageView.h"
#include "SceneBar.h"
#include "UpdateChecker.h"
#include "PickupBadge.h"
#include "../Engine/PresetSort.h"

namespace timbre
{
/** Botao de ordenar a lista de presets: tres barras (icone de ordenar). Aceso quando a ordem nao e a por numero. */
struct SortButton : juce::TextButton
{
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), over, down);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (14.0f, 11.0f);
        g.setColour (findColour (getToggleState() ? textColourOnId : textColourOffId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f));
        for (int i = 0; i < 3; ++i)
            g.fillRoundedRectangle (r.getX(), r.getY() + (float) i * 4.5f, 14.0f - (float) i * 4.5f, 2.0f, 1.0f);
    }
};

/** Janela principal. No app ela cria o proprio motor e cuida do audio; no plugin (VST3)
    recebe o motor da DAW e esconde o que e so do app (audio, gravacao, tocar junto, palco). */
class MainComponent : public juce::Component,
                      public ParamMenuHost,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer,
                      private juce::ChangeListener
{
public:
    explicit MainComponent (GuitarProcessor* pluginProcessor = nullptr);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Salva estado (dispositivo de audio, sessao) ao fechar. */
    void saveSettings();

    void showParamMenu (const juce::String& paramId) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    /** Linha de comando (duplo clique num .bundfxpack/.bundfx): importa os presets. */
    void openFromCommandLine (const juce::String& commandLine);

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void initialiseAudio();
    bool selectAsioDevice (const juce::String& nameContains);
    void fallbackToWindowsAudio();
    void logAudio (const juce::String&);
    void showAudioSettings();
    void refreshPresetList();
    PresetSort presetSort();
    void showSortMenu();
    /** Guarda o preset no topo dos usados por ultimo (para a ordem "Recently used"). */
    void noteRecentPreset (const juce::String& name);
    void savePreset();
    void savePresetAs();
    void deletePreset();
    void showShareMenu();
    void exportPresets (const juce::Array<juce::File>& files, const juce::String& defaultName,
                        const juce::Array<juce::File>& setlists = {}, const juce::StringArray& missingPresets = {});
    void exportSetlist (const juce::String& name);
    void importPresetFiles (const juce::Array<juce::File>& files);
    juce::int64 presetFolderStamp() const;
    void stepPreset (int delta);
    void toggleRecording();
    void exportRecordingsAsMp3();
    void startMp3Export (juce::Array<juce::File> files);
    void setTunerVisible (bool);
    juce::String deviceStatus() const;

    // ---- MIDI ----
    void showMidiSettings();
    void showMidiMenu (int target);
    void enableMidiInputs();
    void handleMidiActions();
    void saveMidiMap();
    static juce::File midiMapFile() { return GuitarProcessor::getAppFolder().getChildFile ("midi-map.xml"); }

    // ---- Palco e setlists ----
    void setStageVisible (bool);
    void updateStage();
    /** Icone do captador recomendado (preset ou cena atual): atualiza se mudou. */
    void refreshPickup (bool force = false);
    void showPickupMenu();
    void chooseSetlist (const juce::String& name);
    void showSetlistEditor();
    bool loadPresetNamed (const juce::String& name);
    void selectProgram (int program);
    /** Troca de cena (pisao, F1-F4, clique): sem virar um passo do desfazer. */
    void selectScene (int index);
    void startSceneLearn (int target);

    // ---- Desfazer/refazer e comparacao A/B (fotos do estado completo em XML) ----
    juce::String snapshot();
    void applySnapshot (const juce::String& xmlText);
    void updateHistory();
    void undo();
    void redo();
    void selectAB (int slot);
    void refreshHistoryButtons();

    BundLookAndFeel lookAndFeel;
    juce::ApplicationProperties appProperties;

    const bool standalone;
    std::unique_ptr<GuitarProcessor> ownedProcessor;
    GuitarProcessor& processor;
    PresetManager presets { processor };
    juce::AudioDeviceManager deviceManager;
    juce::AudioProcessorPlayer player;

    ChainView chainView { processor };
    SceneBar sceneBar { processor, false };
    ParamPanel paramPanel { processor };
    TunerPanel tunerPanel { processor };

    juce::ComboBox presetBox;
    PickupBadge pickupBadge;
    SortButton sortButton;
    juce::String shownPickup;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton { "Save" }, saveAsButton { "Save as" },
                     deleteButton { "Delete" }, shareButton { "Share" }, tunerButton { "Tuner" }, recButton { "Record" },
                     folderButton { "Open folder" }, exportButton { "Export MP3" }, audioButton { "Audio settings" },
                     undoButton { "Undo" }, redoButton { "Redo" }, aButton { "A" }, bButton { "B" },
                     stageButton { "Stage" }, midiButton { "MIDI" };
    std::unique_ptr<juce::FileChooser> shareChooser, recChooser;
    juce::int64 presetStamp = 0;   // nomes + datas da pasta de presets: mudou (arquivo copiado/apagado la fora) -> refaz a lista
    std::unique_ptr<PracticeDock> dock;
    std::unique_ptr<StageView> stage;
    Setlist activeSetlist;
    int setlistPos = 0;
    int learnShown = -1;
    juce::Array<juce::Component::SafePointer<juce::Component>> hiddenForStage;
    /** Janelas abertas (MIDI, audio, setlists): fecham junto com esta, para nao sobrar referencia ao motor. */
    juce::Array<juce::Component::SafePointer<juce::DialogWindow>> dialogs;
    juce::TooltipWindow tooltips { this, 700 };

    std::vector<juce::String> history;
    int historyIndex = -1;
    juce::String lastSeen;
    double lastChangeMs = 0.0;
    bool adoptNextSnapshot = false;
    std::array<juce::String, 2> abSlots;
    int abCurrent = 0;
    juce::Rectangle<int> logoArea;
    juce::ToggleButton diToggle { "Record DI" };
    juce::Label recLabel, statusLabel;
    std::unique_ptr<VersionButton> versionButton;

    juce::Array<juce::File> presetFiles;            // na ordem da lista (a que o usuario escolheu)
    juce::Array<juce::File> presetFilesByNumber;    // na ordem dos arquivos: a do Program Change MIDI, qualquer que seja a da lista
    std::map<juce::String, std::pair<juce::int64, PresetSorting::Info>> presetInfoCache;   // arquivo -> (data, o que a ordem precisa)
    float inMeter = 0.0f, outMeter = 0.0f;
    juce::String lastStatus;

    // por ultimo: some primeiro, cancelando (e esperando) uma exportacao em andamento
    juce::ThreadPool exportPool { juce::ThreadPoolOptions{}.withThreadName ("BundFx MP3 export").withNumberOfThreads (1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
} // namespace timbre
