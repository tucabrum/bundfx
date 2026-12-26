#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include "Params.h"
#include "Pickup.h"
#include "../DSP/NoiseGate.h"
#include "../DSP/DriveModule.h"
#include "../DSP/OverdriveModule.h"
#include "../DSP/AmpModule.h"
#include "../DSP/CabModule.h"
#include "../DSP/DelayModule.h"
#include "../DSP/ReverbModule.h"
#include "../DSP/ModModule.h"
#include "../DSP/CompModule.h"
#include "../DSP/EqModule.h"
#include "../DSP/PitchModule.h"
#include "../DSP/WahModule.h"
#include "../DSP/MatchModule.h"
#include "../DSP/SpecialModule.h"
#include "ReferencePlayer.h"
#include "Looper.h"
#include "MidiMap.h"
#include "PlayAlong.h"
#include "DrumMachine.h"
#include "../DSP/PitchDetector.h"

namespace timbre
{
using ChainOrder = std::array<ModuleId, kNumModules>;

/** Motor de audio do BundFx. E um AudioProcessor para poder virar VST3 no futuro sem reescrever nada. */
class GuitarProcessor : public juce::AudioProcessor,
                        private juce::AudioProcessorValueTreeState::Listener,
                        private juce::AsyncUpdater
{
public:
    GuitarProcessor();
    ~GuitarProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    /** A tela fica fora do motor (o renderizador nao tem interface): o plugin VST3 registra aqui
        como criar o editor. */
    static inline std::function<juce::AudioProcessorEditor* (GuitarProcessor&)> editorFactory;
    juce::AudioProcessorEditor* createEditor() override { return editorFactory ? editorFactory (*this) : nullptr; }
    bool hasEditor() const override { return editorFactory != nullptr; }
    const juce::String getName() const override { return "BundFx"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    juce::AudioProcessorValueTreeState apvts;

    ChainOrder getOrder() const;
    void setOrder (const ChainOrder&);

    void setCabUserIr (const juce::File&);
    /** Recarrega o IR do gabinete e a captura NAM imediatamente (uso offline, sem loop de mensagens). */
    void updateCabImpulseNow() { refreshResources (true); }
    juce::String getCabUserIrPath() const;
    MicSetup getMicSetup();
    juce::AudioBuffer<float> getCabImpulse() const { return cab.getCurrentImpulse(); }

    /** Tone match: curva (e nomes da referencia/DI) guardada no estado do preset. */
    void setMatchCurve (const tonematch::Curve&, const juce::String& info);
    void clearMatchCurve();
    bool getMatchCurve (tonematch::Curve&) const;
    juce::String getMatchInfo() const { return apvts.state.getProperty (ids::matchInfo).toString(); }

    struct ToneMatchResult
    {
        bool ok = false;
        juce::String error;
        tonematch::Curve curve {};
        double before = 0, after = 0;   // distancia (dB RMS) para a referencia, sem e com o Match
    };
    /** Roda offline (pode ser numa thread de fundo): toca o DI pelo preset (Match desligado), compara
        com a referencia e mede o resultado com o Match ligado. */
    static ToneMatchResult computeToneMatch (const juce::XmlElement& presetState, const juce::AudioBuffer<float>& di, double diRate,
                                             const juce::AudioBuffer<float>& reference, double referenceRate);
    /** Comparar (bloco Match): a referencia toca no lugar da guitarra, com o mesmo volume. */
    void loadReference (const juce::File&);   // em segundo plano
    void setComparing (bool on) { reference.setActive (on); }
    bool isComparing() const noexcept { return reference.isActive(); }
    /** Volume medido da guitarra (dBFS), o alvo do volume da referencia. */
    float getGuitarLevelDb() const noexcept { return reference.getGuitarLevelDb(); }
    struct ReferenceStatus { juce::File file; juce::String error; bool loading = false, ready = false, synced = false; };
    ReferenceStatus getReferenceStatus() const;

    /** Le um arquivo de audio (WAV, MP3, FLAC...) inteiro, ate maxSeconds. */
    static bool readAudioFile (const juce::File&, juce::AudioBuffer<float>& out, double& rate, juce::String& error, double maxSeconds = 600.0);

    /** Captura NAM do Amp (.nam): carrega em segundo plano e muda o canal para Capture. */
    void setAmpCapture (const juce::File&);
    juce::String getAmpCapturePath() const { return apvts.state.getProperty (ids::ampCapturePath).toString(); }
    struct CaptureStatus
    {
        juce::String file, description, error;
        bool loading = false, loaded = false, resampling = false;
        double modelRate = 0.0;
    };
    CaptureStatus getCaptureStatus() const { const juce::ScopedLock sl (captureStatusLock); return captureStatus; }

    /** Reamp: toca um DI (WAV da guitarra limpa) em loop NO LUGAR da entrada da interface, para
        ouvir na hora o que cada knob, preset, captura ou mic faz. Carrega em segundo plano. */
    void startReamp (const juce::File& diFile);
    void stopReamp();
    bool isReamping() const noexcept { return reampOn.load(); }
    struct ReampStatus { juce::String name, error; bool loading = false, active = false; double seconds = 0, position = 0; };
    ReampStatus getReampStatus() const;
    juce::File getReampFile() const;
    /** Pastas onde o menu procura DIs: Documentos/BundFx/DI e "DI de teste". */
    static juce::Array<juce::File> findDiFiles();
    static juce::File getDiFolder() { return getAppFolder().getChildFile ("DI"); }
    static juce::File getReferencesFolder() { return getAppFolder().getChildFile ("References"); }
    static juce::File getCapturesFolder() { return getAppFolder().getChildFile ("Captures"); }
    static juce::File getIrFolder() { return getAppFolder().getChildFile ("IRs"); }
    /** Cria Captures, IRs e DI dentro de Documentos/BundFx (com um LEIA-ME em cada). */
    static void ensureUserFolders();
    void clearAmpCapture();
    void clearCabUserIr();

    /** Estado completo (parametros + ordem + IR) como XML, usado por presets e sessao. */
    std::unique_ptr<juce::XmlElement> createStateXml();
    void restoreStateXml (const juce::XmlElement&);

    //==============================================================================
    // Cenas: ate 4 versoes do mesmo preset (blocos ligados/desligados e todos os knobs), trocadas
    // sem o corte de troca de preset e sem cortar as caudas. Ficam dentro do estado (filho SCENES),
    // entao vao junto nos presets, no A/B, no desfazer e na sessao da DAW. A ordem da cadeia, o IR
    // e a captura NAM sao do preset (iguais em todas as cenas); entrada (canal e ganho) tambem.
    static constexpr int kNumScenes = 4;
    int getCurrentScene() const;
    /** Troca de cena (thread de mensagens). Uma cena vazia nasce como copia do som atual. */
    void selectScene (int index);
    bool isSceneUsed (int index) const;
    juce::String getSceneName (int index) const;
    void setSceneName (int index, const juce::String& name);
    /** Copia a cena atual (como esta agora) para outra. */
    void copyCurrentSceneTo (int index);
    /** Esvazia uma cena (nao a atual): da proxima vez ela nasce como copia. */
    void clearScene (int index);
    /** Todas as cenas vazias, cena 1 atual (o som nao muda). */
    void resetScenes();
    /** O bloco esta ligado agora ou em alguma cena (o palco mostra esses). */
    bool isModuleUsed (ModuleId m) const;
    // Captador recomendado (texto de Pickup): o do preset e, se quiser, um diferente por cena
    // (ex.: ponte no riff, braco no solo). Vai junto no arquivo do preset e no Share.
    /** O que vale agora: o da cena atual, senao o do preset. */
    juce::String getPickup() const;
    juce::String getPresetPickup() const;
    /** Vazio = igual ao do preset. */
    juce::String getScenePickup (int index) const;
    void setPresetPickup (const juce::String& pickup);
    /** So em cena em uso (uma cena vazia e criada como copia do som atual). */
    void setScenePickup (int index, const juce::String& pickup);
    static bool isSceneParam (const juce::String& paramId) { return paramId != ids::inChannel && paramId != ids::inGain; }
    /** Delay/reverb que a cena desligou continuam com os ajustes antigos enquanto a cauda soa
        ("spillover"); os da cena nova entram quando a cauda acaba, quando o bloco e ligado ou
        quando o painel dele e aberto. A tela chama isto ~30x/s. */
    void updateSceneSpillover();
    void flushSceneSpillover (ModuleId m);

    /** Ordem como texto ("pit,cmp,wah,..."); blocos que faltarem entram nos lugares padrao. */
    static juce::String orderToString (const ChainOrder&);
    static ChainOrder orderFromString (const juce::String&);
    static const ChainOrder& defaultOrder();

    //==============================================================================
    // Medidores e afinador
    float takeInputPeak()  noexcept { return inputPeak.exchange (0.0f); }
    float takeOutputPeak() noexcept { return outputPeak.exchange (0.0f); }
    bool  isGateOpen()    const noexcept { return gateOpen.load(); }
    const CaptureRing& getTunerRing() const noexcept { return tunerRing; }
    void setTunerMute (bool m) noexcept { tunerMute = m; }
    double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }
    float getCompGainReductionDb() const noexcept { return comp.getGainReductionDb(); }
    float getPitchLatencyMs() const noexcept { return pitch.getLatencyMs(); }
    float getPitchLatencyMsFor (int mode, int engine) const noexcept
    {
        if (mode == 2) return 0.0f;
        if (mode == 3) return 13.0f;   // Harmonist: graos de 26 ms (+ ~20 ms ate a nota ser reconhecida)
        const double sr = currentSampleRate.load();
        if (mode == 4)   // Whammy: grao fixo pelo alvo, sempre baixa latencia
        {
            const float b = std::abs (apvts.getRawParameterValue (ids::pitBendTo)->load());
            return 0.5f * (b <= 2.5f ? 20.0f : (b <= 7.5f ? 26.0f : 34.0f));
        }
        if (engine == 1) return (float) ((sr > 60000.0 ? 4096.0 : 2048.0) * 1000.0 / sr);
        const float semis = mode == 0 ? 12.0f : std::abs (apvts.getRawParameterValue (ids::pitSemis)->load());
        return 0.5f * (semis <= 2.5f ? 20.0f : (semis <= 7.5f ? 26.0f : 34.0f));
    }
    float getWahPosition() const noexcept { return wah.getCurrentPosition(); }
    Looper looper;
    MidiMap midiMap { *this };
    PlayAlong playAlong;
    DrumMachine drums;
    /** Musica e bateria entram na gravacao? (o que voce ouve, ou so a guitarra) */
    std::atomic<bool> playAlongInRecording { true }, drumsInRecording { false };
    /** Bateria segue a musica do Play along (andamento detectado, comeca/para junto). */
    std::atomic<bool> drumSync { false };
    /** Maior reducao do limitador de saida desde a ultima leitura (dB); zera ao ler. */
    float takeLimiterReductionDb() noexcept { return limiterReductionDb.exchange (0.0f); }
    std::atomic<float> limiterReductionDb { 0.0f };

    //==============================================================================
    // Gravacao
    juce::File startRecording (bool includeDI);
    void stopRecording();
    bool isRecording() const noexcept { return activeWet.load() != nullptr; }
    double getRecordedSeconds() const noexcept;
    juce::File getLastRecording() const { return lastRecording; }
    static juce::File getAppFolder();
    static juce::File getRecordingsFolder()
    {
        // Ate a v3 a pasta se chamava "Gravacoes": renomeia uma vez, sem perder nada
        const auto folder = getAppFolder().getChildFile ("Recordings");
        const auto legacy = getAppFolder().getChildFile ("Gravacoes");
        if (legacy.isDirectory() && ! folder.exists()) legacy.moveFileTo (folder);
        return folder;
    }

private:
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override { if (! offline) refreshResources (false); }
    bool offline = false;   // processador do tone match (thread de fundo): recursos so com updateCabImpulseNow
    void refreshResources (bool synchronous);
    static const juce::StringArray& cabImpulseParams();
    void syncCapture (bool synchronous);
    void pushParametersToModules();
    void processModule (ModuleId, juce::AudioBuffer<float>&);
    juce::ValueTree sceneTree (int index) const;
    void storeCurrentScene();
    std::map<juce::String, float> spillover;   // valores da cena atual ainda nao aplicados (bloco com cauda)
    static ModuleId moduleOfParam (const juce::String& id, bool& found);
    void resetModule (ModuleId);

    static uint64_t packOrder (const ChainOrder&);
    static ChainOrder unpackOrder (uint64_t);
    static ChainOrder legacyOrder (uint32_t);
    static ChainOrder completeOrder (std::vector<ModuleId>);
    static bool hasTrails (ModuleId m) { return m == ModuleId::delay || m == ModuleId::delay2 || m == ModuleId::reverb; }

    std::atomic<float>* p (const juce::String& id) { return apvts.getRawParameterValue (id); }

    // ponteiros crus para os parametros (leitura sem lock na thread de audio)
    std::atomic<float> *inChannel, *inGain, *gateOn, *gateThresh, *gateRelease, *outLevel;
    std::atomic<float> *drvType, *drvGain, *drvTone, *drvLevel, *drvBass, *drvMid, *drvTreble, *drvStarve;
    std::atomic<float> *odType, *odDrive, *odTone, *odLevel;
    std::atomic<float> *ampChannel, *ampGain, *ampBass, *ampMid, *ampTreble, *ampPresence, *ampMaster;
    std::atomic<float> *cabLowCut, *cabHighCut, *cabMix, *cabLevel;
    struct DelayParams { std::atomic<float> *mode, *time, *feedback, *mix, *tone, *mod, *duck; };
    struct ModParams   { std::atomic<float> *mode, *rate, *depth, *mix, *texture, *pattern; };
    struct EqParams    { std::atomic<float> *low, *lowMid, *mid, *highMid, *high, *lowCut, *highCut, *level; };
    std::array<DelayParams, 2> dlyP {};
    std::array<ModParams, 2> modP {};
    std::array<EqParams, 2> eqP {};
    std::atomic<float> *revType, *revDecay, *revPreDelay, *revSize, *revTone, *revMix, *revShimmer;
    std::atomic<float> *cmpSustain, *cmpAttack, *cmpBlend, *cmpLevel;
    std::atomic<float> *pitMode, *pitEngine, *pitSemis, *pitCents, *pitSub, *pitUp, *pitDry, *pitMix, *pitKey, *pitScale, *pitInterval, *pitBend, *pitBendTo;
    std::atomic<float> *wahMode, *wahPos, *wahSens, *wahRate, *wahQ, *wahMix;
    std::atomic<float> *spcMode, *spcSens, *spcRise, *spcAttack, *spcTone, *spcGlide, *spcWow, *spcFlutter, *spcAge, *spcNoise, *spcMix, *spcLevel, *spcBody, *spcBuzz, *spcFreq, *spcCarrier, *spcRatio;
    std::atomic<float> *matchAmount, *matchLevel;
    std::array<std::atomic<float>*, kNumModules> bypass {};

    NoiseGate gate;
    DriveModule drive;
    OverdriveModule overdrive;
    AmpModule amp;
    CabModule cab;
    DelayModule delay, delay2;
    ReverbModule reverb;
    ModModule mod, mod2;
    CompModule comp;
    EqModule eq, eq2;
    PitchModule pitch;
    WahModule wah;
    MatchModule match;
    SpecialModule special;
    ReferencePlayer reference;
    mutable juce::CriticalSection referenceStatusLock;
    juce::String referenceError;
    bool referenceLoading = false;

    std::atomic<uint64_t> packedOrder;
    std::array<juce::SmoothedValue<float>, kNumModules> moduleMix;
    std::array<std::atomic<bool>, kNumModules> moduleActive {};   // lido tambem pela tela (fim da cauda)
    std::array<int, kNumModules> tailSilence {};   // amostras seguidas de silencio na cauda (delay/reverb desligados)
    std::vector<float> rampGains;
    // troca de preset: abaixa a entrada da cadeia por alguns ms para nao estalar; caudas continuam
    std::atomic<bool> stateSwitched { false };
    juce::SmoothedValue<float> switchDuck { 1.0f };
    bool duckGoingDown = false;
    juce::AudioBuffer<float> scratch, dryCopy, loopTemp, practiceRec, practiceMon;
    juce::int64 midiSampleClock = 0;
    bool drumsStartedBySync = false;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inGainSm { 1.0f }, outGainSm { 1.0f };
    float limiterGain = 1.0f, limiterRelease = 0.0003f;
    juce::SmoothedValue<float> muteSm { 1.0f };

    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };
    std::atomic<bool> gateOpen { true }, tunerMute { false };
    std::atomic<double> currentSampleRate { 44100.0 };
    CaptureRing tunerRing;

    // gravacao
    juce::TimeSliceThread recThread { "BundFx recording" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> wetWriter, dryWriter;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> activeWet { nullptr }, activeDry { nullptr };
    juce::CriticalSection writerLock;
    std::atomic<juce::int64> recordedSamples { 0 };
    juce::File lastRecording;

    // reamp
    struct ReampSource { juce::AudioBuffer<float> audio; double rate = 0; juce::String name; juce::File file; };
    mutable juce::SpinLock reampLock;
    std::shared_ptr<ReampSource> reampSource;
    std::atomic<bool> reampOn { false };
    std::atomic<juce::int64> reampPos { 0 };
    mutable juce::CriticalSection reampStatusLock;
    juce::String reampError;
    bool reampLoading = false;
    void reloadReampIfRateChanged();

    // captura NAM: carregada numa thread propria (o pool e destruido antes do amp: espera o trabalho acabar)
    juce::String requestedCapture;
    std::atomic<int> captureGeneration { 0 };
    mutable juce::CriticalSection captureStatusLock;
    CaptureStatus captureStatus;
    juce::ThreadPool captureLoader { 1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GuitarProcessor)
};

//==============================================================================
/** Presets salvos como arquivos .bundfx (XML) em Documentos/BundFx/Presets (le tambem os .timbre antigos). */
class PresetManager
{
public:
    explicit PresetManager (GuitarProcessor& p) : processor (p) { ensureFactoryPresets(); }

    static juce::File getFolder()
    {
        // So para o BundFxRender: testes e medicoes usam uma pasta propria, sem tocar nos presets do usuario.
        // Variavel de ambiente (e nao uma estatica) para valer tambem no plugin que o teste carrega no mesmo processo.
        const auto test = juce::SystemStats::getEnvironmentVariable ("BUNDFX_PRESETS_FOLDER", {});
        if (test.isNotEmpty() && juce::File::isAbsolutePath (test)) return juce::File (test);
        return GuitarProcessor::getAppFolder().getChildFile ("Presets");
    }
    static constexpr const char* extension = ".bundfx";

    juce::Array<juce::File> getPresetFiles() const;
    /** So os presets que o usuario salvou ou importou (sem os de fabrica). */
    juce::Array<juce::File> getUserPresetFiles() const;
    bool save (const juce::String& name);
    bool load (const juce::File& file);
    bool remove (const juce::File& file);
    void restoreFactoryPresets (bool onlyOutdated = false, bool recreateDeleted = false);
    /** Erros nos presets de fabrica: ids que nao existem como parametro (erro de digitacao), cena 1 com
        ajustes (ela e o proprio preset; as outras nascem dela), captadores de preset/cena inexistente. */
    juce::StringArray unknownFactoryParamIds() const;

    //------------------------------------------------------------------------------
    // Compartilhar: um pacote .bundfxpack e um zip com Presets/*.bundfx e os arquivos que eles usam
    // (IRs/, Captures/). Dentro do pacote o caminho do IR/captura vira "pack:IRs/arquivo.wav".
    static constexpr const char* packExtension = ".bundfxpack";
    static constexpr const char* setlistExtension = ".setlist";
    static juce::File getSetlistFolder() { return GuitarProcessor::getAppFolder().getChildFile ("Setlists"); }
    /** Aceita .bundfx/.timbre (preset solto), .setlist e .bundfxpack/.zip (pacote, que pode ter setlists
        em Setlists/: as musicas apontam para os presets pelo nome, renomeados junto se preciso). */
    static bool isImportable (const juce::File& f);

    struct ExportResult
    {
        bool ok = false;
        int presets = 0, files = 0, setlists = 0;
        juce::StringArray missing;   // IR/captura que o preset usa mas nao existe neste PC (o pacote vai sem)
        juce::String error;
    };
    ExportResult exportPack (const juce::Array<juce::File>& presetFiles, const juce::File& destination,
                             const juce::Array<juce::File>& setlistFiles = {}) const;

    struct ImportResult
    {
        juce::StringArray imported;  // nomes como ficaram na lista (com " (2)" se ja havia outro diferente)
        juce::StringArray unchanged; // ja existiam iguais
        int files = 0;               // IRs/capturas copiados
        juce::StringArray setlists, setlistsUnchanged;
        juce::StringArray errors;
    };
    ImportResult importFiles (const juce::Array<juce::File>& files);

    /** IR e captura que o preset atual usa e nao foram encontrados (o som cai no gabinete 4x12 / canal Crunch). */
    juce::StringArray missingResources() const;

    juce::String currentName;

private:
    void ensureFactoryPresets();
    /** Caminho que nao existe aqui (preset vindo de outro PC): procura um arquivo com o mesmo nome
        na pasta de IRs/capturas. Devolve o caminho achado, ou o original. */
    static juce::String resolveResource (const juce::String& path, const juce::File& folder);
    /** Devolve o nome com que o preset ficou na lista (vazio se deu erro). */
    juce::String importPresetXml (juce::XmlElement& xml, const juce::String& wantedName, ImportResult& result);
    void importSetlistXml (juce::XmlElement& xml, const juce::String& wantedName,
                           const std::map<juce::String, juce::String>& presetNames, ImportResult& result);
    GuitarProcessor& processor;
};

} // namespace timbre
