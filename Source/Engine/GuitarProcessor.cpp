#include "GuitarProcessor.h"
#include <map>
#include <mutex>
#include <tuple>

namespace timbre
{
// Pitch primeiro (rastreia melhor o sinal limpo), Comp e Wah como pedais antes do drive,
// EQ depois do gabinete (molda o timbre final), Mod/Delay/Reverb como no loop de efeitos de um amp.
// EQ 2 fica antes do Amp (molda como ele distorce), Mod 2 e Delay 2 logo depois dos originais.
// Match logo depois do gabinete: corrige o timbre do amp+gabinete, antes do EQ final e dos efeitos.
// Special depois do Wah e antes dos drives: o Slow Gear e o Defretter precisam das notas limpas.
static const ChainOrder kDefaultOrder { ModuleId::pitch, ModuleId::comp, ModuleId::wah, ModuleId::special, ModuleId::od, ModuleId::drive, ModuleId::eq2,
                                        ModuleId::amp, ModuleId::cab, ModuleId::match, ModuleId::eq, ModuleId::mod, ModuleId::mod2,
                                        ModuleId::delay, ModuleId::delay2, ModuleId::reverb };

const ChainOrder& GuitarProcessor::defaultOrder() { return kDefaultOrder; }

GuitarProcessor::GuitarProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",  juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "TimbreState", createParameterLayout()),
      packedOrder (packOrder (kDefaultOrder))
{
    inChannel = p (ids::inChannel);   inGain = p (ids::inGain);
    gateOn = p (ids::gateOn);         gateThresh = p (ids::gateThresh);
    gateRelease = p (ids::gateRelease); outLevel = p (ids::outLevel);

    drvType = p (ids::drvType); drvGain = p (ids::drvGain); drvTone = p (ids::drvTone); drvLevel = p (ids::drvLevel);
    drvBass = p (ids::drvBass); drvMid = p (ids::drvMid); drvTreble = p (ids::drvTreble); drvStarve = p (ids::drvStarve);
    odType = p (ids::odType); odDrive = p (ids::odDrive); odTone = p (ids::odTone); odLevel = p (ids::odLevel);

    ampChannel = p (ids::ampChannel); ampGain = p (ids::ampGain); ampBass = p (ids::ampBass);
    ampMid = p (ids::ampMid); ampTreble = p (ids::ampTreble); ampPresence = p (ids::ampPresence); ampMaster = p (ids::ampMaster);

    cabLowCut = p (ids::cabLowCut); cabHighCut = p (ids::cabHighCut); cabMix = p (ids::cabMix); cabLevel = p (ids::cabLevel);

    for (int i = 0; i < 2; ++i)
    {
        const auto dm = i == 0 ? ModuleId::delay : ModuleId::delay2;
        auto d = [&] (const juce::String& id) { return p (paramFor (dm, id)); };
        dlyP[(size_t) i] = { d (ids::dlyMode), d (ids::dlyTime), d (ids::dlyFeedback), d (ids::dlyMix), d (ids::dlyTone), d (ids::dlyMod), d (ids::dlyDuck) };
        const auto mm = i == 0 ? ModuleId::mod : ModuleId::mod2;
        auto m = [&] (const juce::String& id) { return p (paramFor (mm, id)); };
        modP[(size_t) i] = { m (ids::modMode), m (ids::modRate), m (ids::modDepth), m (ids::modMix), m (ids::modTexture), m (ids::modPattern) };
        const auto em = i == 0 ? ModuleId::eq : ModuleId::eq2;
        auto e = [&] (const juce::String& id) { return p (paramFor (em, id)); };
        eqP[(size_t) i] = { e (ids::eqLow), e (ids::eqLowMid), e (ids::eqMid), e (ids::eqHighMid), e (ids::eqHigh),
                            e (ids::eqLowCut), e (ids::eqHighCut), e (ids::eqLevel) };
    }

    revType = p (ids::revType); revDecay = p (ids::revDecay); revPreDelay = p (ids::revPreDelay);
    revSize = p (ids::revSize); revTone = p (ids::revTone); revMix = p (ids::revMix); revShimmer = p (ids::revShimmer);


    cmpSustain = p (ids::cmpSustain); cmpAttack = p (ids::cmpAttack); cmpBlend = p (ids::cmpBlend); cmpLevel = p (ids::cmpLevel);
    pitMode = p (ids::pitMode); pitEngine = p (ids::pitEngine); pitSemis = p (ids::pitSemis); pitCents = p (ids::pitCents);
    pitSub = p (ids::pitSub); pitUp = p (ids::pitUp); pitDry = p (ids::pitDry); pitMix = p (ids::pitMix);
    pitKey = p (ids::pitKey); pitScale = p (ids::pitScale); pitInterval = p (ids::pitInterval);
    pitBend = p (ids::pitBend); pitBendTo = p (ids::pitBendTo);
    wahMode = p (ids::wahMode); wahPos = p (ids::wahPos); wahSens = p (ids::wahSens); wahRate = p (ids::wahRate);
    wahQ = p (ids::wahQ); wahMix = p (ids::wahMix);
    matchAmount = p (ids::matchAmount); matchLevel = p (ids::matchLevel);
    spcMode = p (ids::spcMode); spcSens = p (ids::spcSens); spcRise = p (ids::spcRise); spcAttack = p (ids::spcAttack);
    spcTone = p (ids::spcTone); spcGlide = p (ids::spcGlide); spcWow = p (ids::spcWow); spcFlutter = p (ids::spcFlutter);
    spcAge = p (ids::spcAge); spcNoise = p (ids::spcNoise); spcMix = p (ids::spcMix); spcLevel = p (ids::spcLevel);
    spcBody = p (ids::spcBody); spcBuzz = p (ids::spcBuzz);
    spcFreq = p (ids::spcFreq); spcCarrier = p (ids::spcCarrier); spcRatio = p (ids::spcRatio);

    for (int m = 0; m < kNumModules; ++m)
        bypass[(size_t) m] = p (bypassParamId ((ModuleId) m));

    apvts.state.setProperty (ids::chainOrderList, orderToString (kDefaultOrder), nullptr);
    apvts.state.setProperty (ids::cabIrPath, juce::String(), nullptr);
    apvts.state.setProperty (ids::ampCapturePath, juce::String(), nullptr);
    for (const auto& id : cabImpulseParams()) apvts.addParameterListener (id, this);
    apvts.addParameterListener (ids::matchAmount, this);   // o filtro do Match e refeito fora da thread de audio

    recThread.startThread();
}

GuitarProcessor::~GuitarProcessor()
{
    cancelPendingUpdate();
    for (const auto& id : cabImpulseParams()) apvts.removeParameterListener (id, this);
    stopRecording();
    recThread.stopThread (2000);
}

bool GuitarProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    const bool inOk = in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk;
}

//==============================================================================
void GuitarProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    const int maxBlock = juce::jmax (samplesPerBlock, 16);

    gate.prepare (sampleRate);
    drive.prepare (sampleRate, maxBlock);
    overdrive.prepare (sampleRate, maxBlock);
    amp.prepare (sampleRate, maxBlock);
    cab.prepare (sampleRate, maxBlock);
    delay.prepare (sampleRate, maxBlock);
    delay2.prepare (sampleRate, maxBlock);
    reverb.prepare (sampleRate, maxBlock);
    mod.prepare (sampleRate, maxBlock);
    mod2.prepare (sampleRate, maxBlock);
    comp.prepare (sampleRate, maxBlock);
    eq.prepare (sampleRate, maxBlock);
    eq2.prepare (sampleRate, maxBlock);
    pitch.prepare (sampleRate, maxBlock);
    wah.prepare (sampleRate, maxBlock);
    special.prepare (sampleRate, maxBlock);
    match.prepare (sampleRate, maxBlock);
    reference.prepare (sampleRate);
    if (auto ref = reference.getSource(); ref != nullptr && std::abs (ref->rate - sampleRate) > 1.0)
        loadReference (ref->file);   // a referencia fica na taxa do app: refaz se ela mudou
    looper.prepare (sampleRate);
    playAlong.prepare (sampleRate);
    drums.prepare (sampleRate);
    rampGains.assign ((size_t) maxBlock, 1.0f);
    tailSilence.fill (0);
    switchDuck.reset (sampleRate, 0.006);
    switchDuck.setCurrentAndTargetValue (1.0f);
    duckGoingDown = false;

    scratch.setSize (2, maxBlock, false, true, false);
    loopTemp.setSize (2, maxBlock, false, true, false);
    practiceRec.setSize (2, maxBlock, false, true, false);
    practiceMon.setSize (2, maxBlock, false, true, false);
    dryCopy.setSize (1, maxBlock, false, true, false);

    for (int m = 0; m < kNumModules; ++m)
    {
        auto& sm = moduleMix[(size_t) m];
        sm.reset (sampleRate, 0.015);
        const bool on = bypass[(size_t) m]->load() > 0.5f;
        sm.setCurrentAndTargetValue (on ? 1.0f : 0.0f);
        moduleActive[(size_t) m] = on;
    }

    inGainSm.reset (sampleRate, 0.02);
    outGainSm.reset (sampleRate, 0.02);
    limiterGain = 1.0f;
    limiterRelease = 1.0f - std::exp (-1.0f / (0.08f * (float) sampleRate));
    muteSm.reset (sampleRate, 0.02);
    pushParametersToModules();

    // O IR do gabinete precisa ser (re)carregado na thread de mensagens.
    triggerAsyncUpdate();
    reloadReampIfRateChanged();
}

void GuitarProcessor::pushParametersToModules()
{
    gate.setParameters (gateThresh->load(), gateRelease->load());
    DriveModule::Settings ds;
    ds.type = (int) drvType->load(); ds.gain = drvGain->load(); ds.tone = drvTone->load(); ds.levelDb = drvLevel->load();
    ds.bass = drvBass->load(); ds.mid = drvMid->load(); ds.treble = drvTreble->load(); ds.starve = drvStarve->load();
    drive.setParameters (ds);
    overdrive.setParameters ((int) odType->load(), odDrive->load(), odTone->load(), odLevel->load());
    amp.setParameters ((int) ampChannel->load(), ampGain->load(), ampBass->load(), ampMid->load(),
                       ampTreble->load(), ampPresence->load(), ampMaster->load());
    cab.setParameters (cabLowCut->load(), cabHighCut->load(), cabMix->load(), cabLevel->load());
    DelayModule* delays[] = { &delay, &delay2 };
    ModModule* mods[] = { &mod, &mod2 };
    EqModule* eqs[] = { &eq, &eq2 };
    for (size_t i = 0; i < 2; ++i)
    {
        const auto& d = dlyP[i];
        delays[i]->setParameters ((int) d.mode->load(), d.time->load(), d.feedback->load(), d.mix->load(), d.tone->load(), d.mod->load());
        delays[i]->setDucking (d.duck->load());
        const auto& m = modP[i];
        mods[i]->setParameters ((int) m.mode->load(), m.rate->load(), m.depth->load(), m.mix->load(), m.texture->load(), (int) m.pattern->load());
        const auto& e = eqP[i];
        EqModule::Settings es;
        es.low = e.low->load(); es.lowMid = e.lowMid->load(); es.mid = e.mid->load(); es.highMid = e.highMid->load();
        es.high = e.high->load(); es.lowCut = e.lowCut->load(); es.highCut = e.highCut->load(); es.levelDb = e.level->load();
        eqs[i]->setParameters (es);
    }
    reverb.setParameters ((int) revType->load(), revDecay->load(), revPreDelay->load(), revSize->load(),
                          revTone->load(), revMix->load(), revShimmer->load());
    comp.setParameters (cmpSustain->load(), cmpAttack->load(), cmpBlend->load(), cmpLevel->load());
    pitch.setParameters ((int) pitMode->load(), (int) pitEngine->load(), pitSemis->load(), pitCents->load(),
                         pitSub->load(), pitUp->load(), pitDry->load(), pitMix->load());
    pitch.setHarmony ((int) pitKey->load(), pitScale->load() > 0.5f, (int) pitInterval->load());
    pitch.setWhammy (pitBend->load(), pitBendTo->load());
    wah.setParameters ((int) wahMode->load(), wahPos->load(), wahSens->load(), wahRate->load(), wahQ->load(), wahMix->load());
    match.setLevel (matchLevel->load());
    {
        SpecialModule::Settings s;
        s.mode = (int) spcMode->load(); s.sens = spcSens->load(); s.riseMs = spcRise->load(); s.attack = spcAttack->load();
        s.tone = spcTone->load(); s.glide = spcGlide->load(); s.wow = spcWow->load(); s.flutter = spcFlutter->load();
        s.age = spcAge->load(); s.noise = spcNoise->load(); s.mixPct = spcMix->load(); s.levelDb = spcLevel->load();
        s.body = spcBody->load(); s.buzz = spcBuzz->load();
        s.ringFreq = spcFreq->load(); s.ringFollow = spcCarrier->load() > 0.5f; s.ringRatio = spcRatio->load();
        special.setParameters (s);
    }
    inGainSm.setTargetValue (dbToGain (inGain->load()));
    outGainSm.setTargetValue (dbToGain (outLevel->load()));
}

void GuitarProcessor::processModule (ModuleId m, juce::AudioBuffer<float>& b)
{
    switch (m)
    {
        case ModuleId::drive:  drive.process (b); break;
        case ModuleId::od:     overdrive.process (b); break;
        case ModuleId::amp:    amp.process (b); break;
        case ModuleId::cab:    cab.process (b); break;
        case ModuleId::delay:  delay.process (b); break;
        case ModuleId::reverb: reverb.process (b); break;
        case ModuleId::mod:    mod.process (b); break;
        case ModuleId::comp:   comp.process (b); break;
        case ModuleId::eq:     eq.process (b); break;
        case ModuleId::pitch:  pitch.process (b); break;
        case ModuleId::wah:    wah.process (b); break;
        case ModuleId::delay2: delay2.process (b); break;
        case ModuleId::mod2:   mod2.process (b); break;
        case ModuleId::eq2:    eq2.process (b); break;
        case ModuleId::match:  match.process (b); break;
        case ModuleId::special: special.process (b); break;
        default: break;
    }
}

void GuitarProcessor::resetModule (ModuleId m)
{
    switch (m)
    {
        case ModuleId::drive:  drive.reset(); break;
        case ModuleId::od:     overdrive.reset(); break;
        case ModuleId::amp:    amp.reset(); break;
        case ModuleId::cab:    cab.reset(); break;
        case ModuleId::delay:  delay.reset(); break;
        case ModuleId::reverb: reverb.reset(); break;
        case ModuleId::mod:    mod.reset(); break;
        case ModuleId::comp:   comp.reset(); break;
        case ModuleId::eq:     eq.reset(); break;
        case ModuleId::pitch:  pitch.reset(); break;
        case ModuleId::wah:    wah.reset(); break;
        case ModuleId::delay2: delay2.reset(); break;
        case ModuleId::mod2:   mod2.reset(); break;
        case ModuleId::eq2:    eq2.reset(); break;
        case ModuleId::match:  match.reset(); break;
        case ModuleId::special: special.reset(); break;
        default: break;
    }
}

void GuitarProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    // MIDI: CCs mapeados mudam parametros/acoes antes de processar o bloco
    midiMap.handle (midi, currentSampleRate.load(), midiSampleClock);
    midiSampleClock += n;
    midi.clear();
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (n == 0 || numCh == 0) return;

    for (int c = numCh; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, n);

    // ---- Entrada: escolhe o canal e transforma em mono ----
    float* L = buffer.getWritePointer (0);
    float* R = numCh > 1 ? buffer.getWritePointer (1) : L;
    const int sel = getTotalNumInputChannels() > 1 ? (int) inChannel->load() : 0;
    float peakIn = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float s = sel == 0 ? L[i] : (sel == 1 ? R[i] : 0.5f * (L[i] + R[i]));
        L[i] = s;
        R[i] = s;
        peakIn = std::max (peakIn, std::abs (s));
    }
    // Reamp: o DI em loop entra no lugar da guitarra da interface
    double reampFraction = -1.0, reampSeconds = 0.0;   // para o Comparar seguir a mesma gravacao
    if (reampOn.load())
    {
        const juce::SpinLock::ScopedTryLockType sl (reampLock);
        if (sl.isLocked() && reampSource != nullptr && reampSource->audio.getNumSamples() > 0)
        {
            const float* d = reampSource->audio.getReadPointer (0);
            const juce::int64 len = reampSource->audio.getNumSamples();
            juce::int64 pos = reampPos.load() % len;
            reampFraction = (double) pos / (double) len;
            reampSeconds = (double) len / reampSource->rate;
            peakIn = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                L[i] = R[i] = d[pos];
                peakIn = std::max (peakIn, std::abs (d[pos]));
                if (++pos >= len) pos = 0;
            }
            reampPos = pos;
        }
    }
    inputPeak = std::max (inputPeak.load(), peakIn);

    tunerRing.push (L, n);
    if (n <= dryCopy.getNumSamples())
        dryCopy.copyFrom (0, 0, L, n);

    pushParametersToModules();

    // ---- Ganho de entrada e noise gate ----
    // Troca de estado (preset, A/B, desfazer): a entrada da cadeia desce a zero em ~6 ms e volta em ~40 ms,
    // escondendo os saltos dos parametros. Delay e reverb continuam soando (caudas).
    if (stateSwitched.exchange (false))
    {
        switchDuck.reset (currentSampleRate.load(), 0.006);
        switchDuck.setTargetValue (0.0f);
        duckGoingDown = true;
    }
    for (int i = 0; i < n; ++i)
    {
        if (duckGoingDown && ! switchDuck.isSmoothing())
        {
            duckGoingDown = false;
            switchDuck.reset (currentSampleRate.load(), 0.04);
            switchDuck.setTargetValue (1.0f);
        }
        const float g = inGainSm.getNextValue() * switchDuck.getNextValue();
        L[i] *= g;
        if (numCh > 1) R[i] = L[i];
    }
    if (gateOn->load() > 0.5f)
    {
        gate.process (buffer.getArrayOfWritePointers(), numCh, n);
        gateOpen = gate.isOpen();
    }
    else
    {
        gateOpen = true;
    }

    // ---- Cadeia de efeitos na ordem escolhida ----
    const auto order = unpackOrder (packedOrder.load());
    for (const auto m : order)
    {
        const auto idx = (size_t) m;
        auto& sm = moduleMix[idx];
        const bool on = bypass[idx]->load() > 0.5f;
        sm.setTargetValue (on ? 1.0f : 0.0f);
        const bool trails = hasTrails (m);

        if (! sm.isSmoothing() && sm.getCurrentValue() <= 0.0f)
        {
            // Delay e reverb desligados continuam tocando a cauda (sem entrada nova) ate silenciar
            if (trails && moduleActive[idx])
            {
                for (int c = 0; c < numCh; ++c) scratch.clear (c, 0, n);
                juce::AudioBuffer<float> tail (scratch.getArrayOfWritePointers(), numCh, n);
                processModule (m, tail);
                float peak = 0.0f;
                for (int c = 0; c < numCh; ++c)
                {
                    buffer.addFrom (c, 0, tail, c, 0, n);
                    peak = std::max (peak, tail.getMagnitude (c, 0, n));
                }
                // so desliga de vez depois de 2,5 s abaixo de -100 dB (cobre o vao entre ecos longos)
                tailSilence[idx] = peak < 1.0e-5f ? tailSilence[idx] + n : 0;
                if (tailSilence[idx] > (int) (2.5 * currentSampleRate.load()))
                    moduleActive[idx] = false;
                continue;
            }
            moduleActive[idx] = false;
            continue;
        }

        if (! moduleActive[idx])
        {
            resetModule (m);
            moduleActive[idx] = true;
        }
        tailSilence[idx] = 0;

        if (! sm.isSmoothing())
        {
            processModule (m, buffer);
            continue;
        }

        for (int c = 0; c < numCh; ++c)
            scratch.copyFrom (c, 0, buffer, c, 0, n);

        if (trails)
        {
            // liga/desliga: a ENTRADA do efeito e que faz o fade; a cauda ja gerada continua
            const int count = juce::jmin (n, (int) rampGains.size());
            for (int i = 0; i < count; ++i) rampGains[(size_t) i] = sm.getNextValue();
            for (int c = 0; c < numCh; ++c)
                juce::FloatVectorOperations::multiply (buffer.getWritePointer (c), rampGains.data(), count);
            processModule (m, buffer);
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                const float* dry = scratch.getReadPointer (c);
                for (int i = 0; i < count; ++i) d[i] += (1.0f - rampGains[(size_t) i]) * dry[i];
            }
            continue;
        }

        // crossfade ao ligar/desligar para nao estalar
        processModule (m, buffer);

        for (int i = 0; i < n; ++i)
        {
            const float g = sm.getNextValue();
            for (int c = 0; c < numCh; ++c)
            {
                float* d = buffer.getWritePointer (c);
                d[i] = d[i] * g + scratch.getSample (c, i) * (1.0f - g);
            }
        }
    }

    // ---- Looper (grava o som processado e toca por cima) ----
    looper.process (buffer.getWritePointer (0), numCh > 1 ? buffer.getWritePointer (1) : nullptr, n);

    // ---- Saida ----
    muteSm.setTargetValue (tunerMute.load() ? 0.0f : 1.0f);
    // Limitador de seguranca: acima de -1 dBFS reduz o ganho na hora (sem lookahead, sem latencia)
    // e volta suavemente em ~80 ms. Abaixo disso nao faz nada. Protege a interface e os ouvidos
    // contra ataques de palheta muito fortes que, somados ao ganho dos blocos, passariam de 0 dBFS.
    constexpr float ceiling = 0.891f;
    float peakOut = 0.0f, maxReduction = 1.0f;
    float* outL = buffer.getWritePointer (0);
    float* outR = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
    for (int i = 0; i < n; ++i)
    {
        const float g = outGainSm.getNextValue() * muteSm.getNextValue();
        float l = outL[i] * g, r = outR != nullptr ? outR[i] * g : 0.0f;
        const float peak = std::max (std::abs (l), std::abs (r));
        limiterGain += (1.0f - limiterGain) * limiterRelease;
        if (peak * limiterGain > ceiling) limiterGain = ceiling / peak;
        maxReduction = std::min (maxReduction, limiterGain);
        l = juce::jlimit (-1.0f, 1.0f, l * limiterGain);
        outL[i] = l;
        if (outR != nullptr) { r = juce::jlimit (-1.0f, 1.0f, r * limiterGain); outR[i] = r; }
        peakOut = std::max (peakOut, std::max (std::abs (l), std::abs (r)));
    }
    limiterReductionDb = std::max (limiterReductionDb.load(), -gainToDb (maxReduction));
    outputPeak = std::max (outputPeak.load(), peakOut);

    // Comparar (bloco Match): a referencia no lugar da guitarra, com o volume dela
    reference.process (outL, outR, n, reampFraction, reampSeconds);

    if (numCh == 1 && buffer.getNumChannels() > 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, n);

    // ---- Tocar junto: musica e bateria (depois do limitador da guitarra, com volume proprio) ----
    bool hasRec = false, hasMon = false;
    const int outCh = juce::jmin (2, buffer.getNumChannels());
    if (n <= practiceRec.getNumSamples())
    {
        practiceRec.clear (0, n);
        practiceMon.clear (0, n);
        auto& forTrack = playAlongInRecording.load() ? practiceRec : practiceMon;
        auto& forDrums = drumsInRecording.load() ? practiceRec : practiceMon;
        playAlong.process (forTrack.getWritePointer (0), forTrack.getWritePointer (1), n);
        // bateria seguindo a musica: mesmo andamento (ja com a velocidade) e batidas alinhadas
        if (drumSync.load())
        {
            const float songBpm = playAlong.getTrackBpm();
            if (playAlong.isPlaying() && songBpm > 0.0f && playAlong.getCountInBeat() == 0)   // na contagem, so o clique
            {
                drums.setBpm (songBpm * playAlong.getSpeed());
                if (! drums.isRunning()) { drums.setRunning (true); drumsStartedBySync = true; }
                drums.follow ((playAlong.getPrecisePositionSeconds() - playAlong.getTrackFirstBeat()) * songBpm / 60.0);
            }
            else if (drumsStartedBySync)
            {
                drums.setRunning (false);
                drumsStartedBySync = false;
            }
        }
        drums.process (forDrums.getWritePointer (0), forDrums.getWritePointer (1), n);
        hasRec = practiceRec.getMagnitude (0, n) > 0.0f || practiceRec.getMagnitude (1, n) > 0.0f;
        hasMon = practiceMon.getMagnitude (0, n) > 0.0f || practiceMon.getMagnitude (1, n) > 0.0f;
        if (hasRec)
            for (int c = 0; c < outCh; ++c)
            {
                auto* d = buffer.getWritePointer (c);
                const auto* s = practiceRec.getReadPointer (c);
                for (int i = 0; i < n; ++i) d[i] = juce::jlimit (-1.0f, 1.0f, d[i] + s[i]);
            }
    }

    // ---- Gravacao ----
    const juce::ScopedTryLock sl (writerLock);
    if (sl.isLocked())
    {
        if (auto* w = activeWet.load())
        {
            const float* chans[2] = { buffer.getReadPointer (0), buffer.getReadPointer (outCh > 1 ? 1 : 0) };
            w->write (chans, n);
            recordedSamples += n;
        }
        if (auto* d = activeDry.load())
        {
            const float* chans[1] = { dryCopy.getReadPointer (0) };
            d->write (chans, n);
        }
    }

    if (hasMon)
        for (int c = 0; c < outCh; ++c)
        {
            auto* d = buffer.getWritePointer (c);
            const auto* m = practiceMon.getReadPointer (c);
            for (int i = 0; i < n; ++i) d[i] = juce::jlimit (-1.0f, 1.0f, d[i] + m[i]);
        }
    if (hasRec || hasMon)
        outputPeak = std::max (outputPeak.load(), buffer.getMagnitude (0, n));
}

//==============================================================================
uint64_t GuitarProcessor::packOrder (const ChainOrder& o)
{
    uint64_t v = 0;
    for (int i = 0; i < kNumModules; ++i)
        v |= ((uint64_t) o[(size_t) i] & 15u) << (4 * i);
    return v;
}

ChainOrder GuitarProcessor::unpackOrder (uint64_t v)
{
    ChainOrder o {};
    for (int i = 0; i < kNumModules; ++i)
        o[(size_t) i] = (ModuleId) ((v >> (4 * i)) & 15u);
    return o;
}

/** Completa uma ordem parcial: cada bloco que falta entra logo depois do bloco que o precede na
    ordem padrao (ou no inicio). Assim ordens salvas por versoes antigas mantem a escolha do usuario. */
ChainOrder GuitarProcessor::completeOrder (std::vector<ModuleId> list)
{
    for (size_t d = 0; d < kDefaultOrder.size(); ++d)
    {
        const auto m = kDefaultOrder[d];
        if (std::find (list.begin(), list.end(), m) != list.end()) continue;
        auto at = list.begin();
        for (size_t back = d; back-- > 0;)
        {
            auto it = std::find (list.begin(), list.end(), kDefaultOrder[back]);
            if (it != list.end()) { at = it + 1; break; }
        }
        list.insert (at, m);
    }
    ChainOrder o {};
    for (size_t i = 0; i < o.size(); ++i) o[i] = list[i];
    return o;
}

/** Formato antigo: inteiro com 3 bits por bloco (5, 6 ou 8 blocos, ids 0..7). */
ChainOrder GuitarProcessor::legacyOrder (uint32_t v)
{
    for (const int k : { 8, 6, 5 })
    {
        if (k < 8 && (v >> (3 * k)) != 0u) continue;
        std::array<bool, 8> seen {};
        std::vector<ModuleId> list;
        bool ok = true;
        for (int i = 0; i < k && ok; ++i)
        {
            const int m = (int) ((v >> (3 * i)) & 7u);
            if (m >= k || seen[(size_t) m]) ok = false;
            else { seen[(size_t) m] = true; list.push_back ((ModuleId) m); }
        }
        if (ok) return completeOrder (list);
    }
    return kDefaultOrder;
}

juce::String GuitarProcessor::orderToString (const ChainOrder& o)
{
    juce::StringArray a;
    for (const auto m : o) a.add (modulePrefix (m));
    return a.joinIntoString (",");
}

ChainOrder GuitarProcessor::orderFromString (const juce::String& s)
{
    std::vector<ModuleId> list;
    for (const auto& tok : juce::StringArray::fromTokens (s, ",", ""))
        for (int m = 0; m < kNumModules; ++m)
            if (modulePrefix ((ModuleId) m) == tok.trim()
                && std::find (list.begin(), list.end(), (ModuleId) m) == list.end())
                list.push_back ((ModuleId) m);
    return completeOrder (list);
}

ChainOrder GuitarProcessor::getOrder() const { return unpackOrder (packedOrder.load()); }

void GuitarProcessor::setOrder (const ChainOrder& requested)
{
    // uma lista escrita a mao com blocos de menos (ou repetidos) vira uma ordem valida:
    // tira os repetidos e poe os que faltam nos lugares padrao
    std::vector<ModuleId> unique;
    for (const auto m : requested)
        if ((int) m >= 0 && (int) m < kNumModules && std::find (unique.begin(), unique.end(), m) == unique.end())
            unique.push_back (m);
    const auto o = completeOrder (unique);
    packedOrder = packOrder (o);
    apvts.state.setProperty (ids::chainOrderList, orderToString (o), nullptr);
}

void GuitarProcessor::setCabUserIr (const juce::File& f)
{
    apvts.state.setProperty (ids::cabIrPath, f.getFullPathName(), nullptr);
    if (auto* param = apvts.getParameter (ids::cabModel))
        param->setValueNotifyingHost (param->convertTo0to1 ((float) CabModule::kUserModel));
    triggerAsyncUpdate();
}

juce::String GuitarProcessor::getCabUserIrPath() const
{
    const auto path = apvts.state.getProperty (ids::cabIrPath).toString();
    const juce::File f (path);
    if (path.isNotEmpty() && ! f.existsAsFile())
    {
        // IR guardado com o caminho antigo (Documentos/Timbre/...): procura no mesmo lugar dentro da pasta nova
        const auto oldRoot = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Timbre");
        if (f.isAChildOf (oldRoot))
        {
            const auto moved = getAppFolder().getChildFile (f.getRelativePathFrom (oldRoot));
            if (moved.existsAsFile()) return moved.getFullPathName();
        }
    }
    return path;
}

void GuitarProcessor::parameterChanged (const juce::String&, float) { triggerAsyncUpdate(); }

void GuitarProcessor::refreshResources (bool synchronous)
{
    cab.updateImpulse ((int) p (ids::cabModel)->load(), getCabUserIrPath(), getMicSetup());
    tonematch::Curve curve {};
    const bool hasCurve = getMatchCurve (curve);
    match.update (curve, hasCurve, matchAmount->load());
    syncCapture (synchronous);
}

void GuitarProcessor::setMatchCurve (const tonematch::Curve& c, const juce::String& info)
{
    apvts.state.setProperty (ids::matchCurve, tonematch::toString (c), nullptr);
    apvts.state.setProperty (ids::matchInfo, info, nullptr);
    triggerAsyncUpdate();
}

void GuitarProcessor::clearMatchCurve()
{
    apvts.state.removeProperty (ids::matchCurve, nullptr);
    apvts.state.removeProperty (ids::matchInfo, nullptr);
    triggerAsyncUpdate();
}

bool GuitarProcessor::getMatchCurve (tonematch::Curve& c) const
{
    return tonematch::fromString (apvts.state.getProperty (ids::matchCurve).toString(), c);
}

bool GuitarProcessor::readAudioFile (const juce::File& file, juce::AudioBuffer<float>& out, double& rate, juce::String& error, double maxSeconds)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0) { error = "Could not read " + file.getFileName(); return false; }
    const int len = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * maxSeconds));
    out.setSize ((int) juce::jlimit (1u, 2u, reader->numChannels), len);
    reader->read (&out, 0, len, 0, true, out.getNumChannels() > 1);
    rate = reader->sampleRate;
    return true;
}

GuitarProcessor::ToneMatchResult GuitarProcessor::computeToneMatch (const juce::XmlElement& presetState, const juce::AudioBuffer<float>& di, double diRate,
                                                                    const juce::AudioBuffer<float>& reference, double referenceRate)
{
    ToneMatchResult res;
    if (di.getNumSamples() < (int) (diRate * 3.0)) { res.error = "The DI is too short (use at least 10 seconds of playing)"; return res; }
    const auto ref = tonematch::measure (reference, referenceRate);
    if (ref.frames < 8) { res.error = "The reference is too short or silent"; return res; }

    // toca o DI pelo preset num processador so para isso (o do app continua tocando)
    auto render = [&] (const tonematch::Curve* curve)
    {
        GuitarProcessor proc;
        proc.offline = true;
        proc.restoreStateXml (presetState);
        if (curve != nullptr) proc.setMatchCurve (*curve, {});
        else proc.clearMatchCurve();
        if (auto* on = proc.apvts.getParameter (ids::matchOn)) on->setValueNotifyingHost (curve != nullptr ? 1.0f : 0.0f);
        if (auto* amt = proc.apvts.getParameter (ids::matchAmount)) amt->setValueNotifyingHost (amt->convertTo0to1 (100.0f));
        constexpr int block = 512;
        proc.setPlayConfigDetails (2, 2, diRate, block);
        proc.prepareToPlay (diRate, block);
        proc.updateCabImpulseNow();
        juce::Thread::sleep (300);   // o convolver troca o IR numa thread propria
        juce::AudioBuffer<float> io (2, block);
        juce::MidiBuffer midi;
        // e so troca durante o processamento: um segundo de silencio antes
        for (int i = 0; i < (int) (diRate / block); ++i) { io.clear(); proc.processBlock (io, midi); }
        juce::AudioBuffer<float> out (2, di.getNumSamples());
        for (int pos = 0; pos < di.getNumSamples(); pos += block)
        {
            const int n = juce::jmin (block, di.getNumSamples() - pos);
            juce::AudioBuffer<float> view (io.getArrayOfWritePointers(), 2, n);
            for (int c = 0; c < 2; ++c) view.copyFrom (c, 0, di, juce::jmin (c, di.getNumChannels() - 1), pos, n);
            proc.processBlock (view, midi);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, view, c, 0, n);
        }
        proc.releaseResources();
        return tonematch::measure (out, diRate);
    };

    const auto mine = render (nullptr);
    if (mine.frames < 8) { res.error = "The preset is silent with this DI (check the DI file)"; return res; }
    res.curve = tonematch::compute (ref, mine);
    res.before = tonematch::distanceDb (ref, mine);
    res.after = tonematch::distanceDb (ref, render (&res.curve));
    res.ok = true;
    return res;
}

const juce::StringArray& GuitarProcessor::cabImpulseParams()
{
    static const juce::StringArray list { ids::cabModel, ids::cabMicPos, ids::cabMicDist, ids::cabMicType, ids::cabMic2On, ids::cabMic2Pos,
                                          ids::cabMic2Dist, ids::cabMic2Type, ids::cabMic2Level, ids::cabRoom, ids::cabRoomSize };
    return list;
}

MicSetup GuitarProcessor::getMicSetup()
{
    MicSetup m;
    m.pos = p (ids::cabMicPos)->load();
    m.distCm = p (ids::cabMicDist)->load();
    m.type = (int) p (ids::cabMicType)->load();
    m.mic2 = p (ids::cabMic2On)->load() > 0.5f;
    m.pos2 = p (ids::cabMic2Pos)->load();
    m.dist2Cm = p (ids::cabMic2Dist)->load();
    m.type2 = (int) p (ids::cabMic2Type)->load();
    m.mic2Db = p (ids::cabMic2Level)->load();
    m.room = p (ids::cabRoom)->load();
    m.roomSize = (int) p (ids::cabRoomSize)->load();
    return m;
}

void GuitarProcessor::startReamp (const juce::File& diFile)
{
    {
        const juce::ScopedLock sl (reampStatusLock);
        reampLoading = true;
        reampError.clear();
    }
    captureLoader.addJob ([this, diFile]
    {
        const double rate = currentSampleRate.load();
        auto src = std::make_shared<ReampSource>();
        src->rate = rate;
        src->name = diFile.getFileNameWithoutExtension();
        src->file = diFile;
        juce::String error;

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (diFile));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            error = "Could not read " + diFile.getFileName();
        else if (reader->lengthInSamples > (juce::int64) (reader->sampleRate * 600.0))
            error = "The DI is longer than 10 minutes";
        else
        {
            const int len = (int) reader->lengthInSamples;
            juce::AudioBuffer<float> raw ((int) juce::jmin (2u, reader->numChannels), len);
            reader->read (&raw, 0, len, 0, true, raw.getNumChannels() > 1);
            if (raw.getNumChannels() > 1) { raw.addFrom (0, 0, raw, 1, 0, len); raw.applyGain (0, 0, len, 0.5f); }
            const double ratio = reader->sampleRate / rate;
            if (std::abs (ratio - 1.0) < 1e-6)
            {
                src->audio.setSize (1, len);
                src->audio.copyFrom (0, 0, raw, 0, 0, len);
            }
            else
            {
                const int outLen = (int) std::floor (len / ratio);
                src->audio.setSize (1, outLen);
                juce::WindowedSincInterpolator interp;
                interp.process (ratio, raw.getReadPointer (0), src->audio.getWritePointer (0), outLen - 64);
                src->audio.clear (0, outLen - 64, 64);
            }
            // DIs chegam com niveis muito diferentes: pico em -8 dBFS, como uma guitarra
            // bem regulada na entrada (o mesmo nivel usado para acertar os presets)
            const float peak = src->audio.getMagnitude (0, 0, src->audio.getNumSamples());
            if (peak > 1e-6f) src->audio.applyGain (juce::Decibels::decibelsToGain (-8.0f) / peak);
            // emenda do loop sem estalo: 5 ms de fade no fim e no comeco
            const int fade = juce::jmin (src->audio.getNumSamples() / 4, (int) (0.005 * rate));
            src->audio.applyGainRamp (0, 0, fade, 0.0f, 1.0f);
            src->audio.applyGainRamp (0, src->audio.getNumSamples() - fade, fade, 1.0f, 0.0f);
        }

        if (error.isEmpty())
        {
            std::shared_ptr<ReampSource> old;
            {
                const juce::SpinLock::ScopedLockType sl (reampLock);
                old = std::move (reampSource);
                reampSource = src;
                reampPos = 0;
            }
            reampOn = true;
        }
        const juce::ScopedLock sl (reampStatusLock);
        reampLoading = false;
        reampError = error;
    });
}

void GuitarProcessor::stopReamp()
{
    reampOn = false;
    std::shared_ptr<ReampSource> old;
    const juce::SpinLock::ScopedLockType sl (reampLock);
    old = std::move (reampSource);
}

void GuitarProcessor::loadReference (const juce::File& file)
{
    {
        const juce::ScopedLock sl (referenceStatusLock);
        referenceLoading = true;
        referenceError.clear();
    }
    captureLoader.addJob ([this, file]
    {
        const double rate = currentSampleRate.load();
        juce::AudioBuffer<float> raw;
        double rawRate = 0;
        juce::String error;
        auto src = std::make_shared<ReferencePlayer::Source>();
        if (readAudioFile (file, raw, rawRate, error))
        {
            const double ratio = rawRate / rate;
            const bool same = std::abs (ratio - 1.0) < 1e-6;
            const int outLen = same ? raw.getNumSamples() : (int) std::floor (raw.getNumSamples() / ratio);
            src->audio.setSize (2, juce::jmax (1, outLen));
            src->audio.clear();
            for (int c = 0; c < 2; ++c)
            {
                const int from = juce::jmin (c, raw.getNumChannels() - 1);
                if (same) src->audio.copyFrom (c, 0, raw, from, 0, outLen);
                else if (outLen > 64)
                {
                    juce::WindowedSincInterpolator interp;
                    interp.process (ratio, raw.getReadPointer (from), src->audio.getWritePointer (c), outLen - 64);
                }
            }
            // emenda do loop sem estalo
            const int fade = juce::jmin (src->audio.getNumSamples() / 4, (int) (0.005 * rate));
            for (int c = 0; c < 2; ++c)
            {
                src->audio.applyGainRamp (c, 0, fade, 0.0f, 1.0f);
                src->audio.applyGainRamp (c, src->audio.getNumSamples() - fade, fade, 1.0f, 0.0f);
            }
            src->rate = rate;
            src->file = file;
            src->rms = ReferencePlayer::playedRms (src->audio, rate);
            src->peak = juce::jmax (src->audio.getMagnitude (0, 0, src->audio.getNumSamples()), src->audio.getMagnitude (1, 0, src->audio.getNumSamples()));
            if (src->rms <= 1e-6) error = "The reference is silent";
        }
        if (error.isEmpty()) reference.setSource (src);
        const juce::ScopedLock sl (referenceStatusLock);
        referenceLoading = false;
        referenceError = error;
    });
}

GuitarProcessor::ReferenceStatus GuitarProcessor::getReferenceStatus() const
{
    ReferenceStatus st;
    {
        const juce::ScopedLock sl (referenceStatusLock);
        st.loading = referenceLoading;
        st.error = referenceError;
    }
    if (auto src = reference.getSource())
    {
        st.file = src->file;
        st.ready = true;
        double reampSeconds = 0;
        {
            const juce::SpinLock::ScopedLockType sl (reampLock);
            if (reampSource != nullptr && reampOn.load()) reampSeconds = reampSource->audio.getNumSamples() / reampSource->rate;
        }
        st.synced = ReferencePlayer::sameTake (src->audio.getNumSamples() / src->rate, reampSeconds);
    }
    return st;
}

juce::File GuitarProcessor::getReampFile() const
{
    const juce::SpinLock::ScopedLockType sl (reampLock);
    return reampSource != nullptr ? reampSource->file : juce::File();
}

GuitarProcessor::ReampStatus GuitarProcessor::getReampStatus() const
{
    ReampStatus st;
    {
        const juce::ScopedLock sl (reampStatusLock);
        st.loading = reampLoading;
        st.error = reampError;
    }
    const juce::SpinLock::ScopedLockType sl (reampLock);
    if (reampSource != nullptr)
    {
        st.name = reampSource->name;
        st.active = reampOn.load();
        st.seconds = reampSource->audio.getNumSamples() / reampSource->rate;
        st.position = (double) reampPos.load() / reampSource->rate;
    }
    return st;
}

void GuitarProcessor::reloadReampIfRateChanged()
{
    juce::File file;
    {
        const juce::SpinLock::ScopedLockType sl (reampLock);
        if (reampSource == nullptr || std::abs (reampSource->rate - currentSampleRate.load()) < 1.0) return;
        file = reampSource->file;
    }
    if (reampOn.load()) startReamp (file);
}

juce::Array<juce::File> GuitarProcessor::findDiFiles()
{
    juce::Array<juce::File> list;
    ensureUserFolders();
    for (const auto& folder : { getDiFolder(), getAppFolder().getChildFile ("DI de teste") })
        if (folder.isDirectory())
            for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac"))
                list.add (f);
    return list;
}

void GuitarProcessor::ensureUserFolders()
{
    struct Entry { juce::File folder; const char* readme; };
    const Entry entries[] = {
        { getCapturesFolder(), "Put NAM captures (.nam) here - subfolders become submenus in Amp > Load capture.\r\n"
                               "Thousands of free captures: https://www.tone3000.com\r\n" },
        { getIrFolder(),       "Put cabinet IRs (.wav) here - subfolders become submenus in Cab > Load IR.\r\n" },
        { getDiFolder(),       "Put clean guitar recordings (DI, .wav) here to use them in Input > Reamp:\r\n"
                               "the file plays in a loop as if it were your guitar, so every knob is heard live.\r\n" },
    };
    for (const auto& e : entries)
    {
        if (! e.folder.isDirectory() && ! e.folder.createDirectory()) continue;
        const auto readme = e.folder.getChildFile ("README.txt");
        if (! readme.exists()) readme.replaceWithText (e.readme);
    }
}

void GuitarProcessor::clearAmpCapture()
{
    apvts.state.setProperty (ids::ampCapturePath, juce::String(), nullptr);
    if (auto* param = apvts.getParameter (ids::ampChannel))
        if ((int) param->convertFrom0to1 (param->getValue()) == (int) AmpModule::Channel::capture)
            param->setValueNotifyingHost (param->convertTo0to1 ((float) AmpModule::Channel::crunch));
    triggerAsyncUpdate();
}

void GuitarProcessor::clearCabUserIr()
{
    apvts.state.setProperty (ids::cabIrPath, juce::String(), nullptr);
    if (auto* param = apvts.getParameter (ids::cabModel))
        if ((int) param->convertFrom0to1 (param->getValue()) == CabModule::kUserModel)
            param->setValueNotifyingHost (param->convertTo0to1 (0.0f));
    triggerAsyncUpdate();
}

void GuitarProcessor::setAmpCapture (const juce::File& f)
{
    apvts.state.setProperty (ids::ampCapturePath, f.getFullPathName(), nullptr);
    if (auto* param = apvts.getParameter (ids::ampChannel))
        param->setValueNotifyingHost (param->convertTo0to1 ((float) AmpModule::Channel::capture));
    triggerAsyncUpdate();
}

void GuitarProcessor::syncCapture (bool synchronous)
{
    const auto path = getAmpCapturePath();
    if (path == requestedCapture) return;
    requestedCapture = path;
    const int generation = ++captureGeneration;

    if (path.isEmpty())
    {
        auto old = amp.swapCapture (nullptr);
        const juce::ScopedLock sl (captureStatusLock);
        captureStatus = {};
        return;
    }

    {
        const juce::ScopedLock sl (captureStatusLock);
        captureStatus.file = juce::File (path).getFileName();
        captureStatus.loading = true;
        captureStatus.error.clear();
    }

    auto job = [this, path, generation]
    {
        const double rate = amp.getPreparedRate();
        const int block = juce::jmax (16, amp.getPreparedBlock());
        std::string error;
        std::unique_ptr<NamModel> model;
        const juce::File file (path);
        if (! file.existsAsFile())
            error = "File not found";
        else
            model = NamModel::load (file.getFullPathName().toWideCharPointer(), rate, block, error);

        if (generation != captureGeneration.load()) return;   // outra captura foi pedida enquanto carregava

        CaptureStatus st;
        st.file = file.getFileName();
        if (model != nullptr)
        {
            st.loaded = true;
            st.description = juce::String (model->getDescription());
            st.resampling = model->isResampling();
            st.modelRate = model->getModelRate();
            // a placa mudou de taxa/bloco enquanto carregava: prepara de novo antes de entrar no audio
            if (rate != amp.getPreparedRate() || block != juce::jmax (16, amp.getPreparedBlock()))
                model->prepare (amp.getPreparedRate(), juce::jmax (16, amp.getPreparedBlock()));
            auto old = amp.swapCapture (std::move (model));
        }
        else
        {
            st.error = juce::String (error);
            auto old = amp.swapCapture (nullptr);
        }
        const juce::ScopedLock sl (captureStatusLock);
        captureStatus = st;
    };

    if (synchronous) job();
    else captureLoader.addJob (job);
}

//==============================================================================
// Cenas
static const juce::Identifier kScenes { "SCENES" }, kScene { "SCENE" }, kSceneCurrent { "current" },
                              kSceneIndex { "index" }, kSceneName { "name" };

int GuitarProcessor::getCurrentScene() const
{
    const auto scenes = apvts.state.getChildWithName (kScenes);
    return scenes.isValid() ? juce::jlimit (0, kNumScenes - 1, (int) scenes.getProperty (kSceneCurrent, 0)) : 0;
}

juce::ValueTree GuitarProcessor::sceneTree (int index) const
{
    const auto scenes = apvts.state.getChildWithName (kScenes);
    return scenes.isValid() ? scenes.getChildWithProperty (kSceneIndex, index) : juce::ValueTree();
}

bool GuitarProcessor::isSceneUsed (int index) const { return sceneTree (index).isValid(); }

juce::String GuitarProcessor::getSceneName (int index) const
{
    const auto name = sceneTree (index).getProperty (kSceneName).toString();
    return name.isNotEmpty() ? name : "Scene " + juce::String (index + 1);
}

/** Grava os valores atuais dos parametros na cena atual (criando-a). */
void GuitarProcessor::storeCurrentScene()
{
    auto scenes = apvts.state.getOrCreateChildWithName (kScenes, nullptr);
    const int cur = getCurrentScene();
    auto scene = scenes.getChildWithProperty (kSceneIndex, cur);
    if (! scene.isValid())
    {
        scene = juce::ValueTree (kScene);
        scene.setProperty (kSceneIndex, cur, nullptr);
        scenes.appendChild (scene, nullptr);
    }
    scene.removeAllChildren (nullptr);
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (isSceneParam (ranged->getParameterID()))
            {
                const auto id = ranged->getParameterID();
                const auto pending = spillover.find (id);
                juce::ValueTree v ("PARAM");
                v.setProperty ("id", id, nullptr);
                v.setProperty ("value", pending != spillover.end() ? pending->second : ranged->convertFrom0to1 (ranged->getValue()), nullptr);
                scene.appendChild (v, nullptr);
            }
}

ModuleId GuitarProcessor::moduleOfParam (const juce::String& id, bool& found)
{
    const auto prefix = id.upToFirstOccurrenceOf ("_", false, false);
    for (int m = 0; m < kNumModules; ++m)
        if (modulePrefix ((ModuleId) m) == prefix) { found = true; return (ModuleId) m; }
    found = false;
    return ModuleId::amp;
}

void GuitarProcessor::flushSceneSpillover (ModuleId m)
{
    for (auto it = spillover.begin(); it != spillover.end();)
    {
        bool found = false;
        if (moduleOfParam (it->first, found) == m && found)
        {
            if (auto* param = apvts.getParameter (it->first)) param->setValueNotifyingHost (param->convertTo0to1 (it->second));
            it = spillover.erase (it);
        }
        else ++it;
    }
}

void GuitarProcessor::updateSceneSpillover()
{
    if (spillover.empty()) return;
    for (const auto m : { ModuleId::delay, ModuleId::delay2, ModuleId::reverb })
        if (! moduleActive[(size_t) m].load() || bypass[(size_t) m]->load() > 0.5f)   // cauda acabou, ou religado
            flushSceneSpillover (m);
}

void GuitarProcessor::selectScene (int index)
{
    index = juce::jlimit (0, kNumScenes - 1, index);
    const int cur = getCurrentScene();
    if (index == cur) return;

    storeCurrentScene();   // o que voce mexeu na cena atual fica nela
    // ajustes ainda pendentes de uma troca anterior ja foram para a cena; aplica antes de seguir
    for (const auto m : { ModuleId::delay, ModuleId::delay2, ModuleId::reverb }) flushSceneSpillover (m);
    auto scenes = apvts.state.getOrCreateChildWithName (kScenes, nullptr);
    const auto target = scenes.getChildWithProperty (kSceneIndex, index);
    scenes.setProperty (kSceneCurrent, index, nullptr);
    if (! target.isValid())
    {
        storeCurrentScene();   // cena nova = copia do som atual
        return;
    }
    // delay/reverb ligados agora e desligados na cena nova: a cauda continua com os ajustes de agora
    std::array<bool, kNumModules> spill {};
    for (const auto m : { ModuleId::delay, ModuleId::delay2, ModuleId::reverb })
    {
        const auto onNode = target.getChildWithProperty ("id", bypassParamId (m));
        const bool nowOn = bypass[(size_t) m]->load() > 0.5f;
        const bool willBeOn = onNode.isValid() ? (float) onNode.getProperty ("value") > 0.5f : nowOn;
        spill[(size_t) m] = nowOn && ! willBeOn;
    }
    for (int i = 0; i < target.getNumChildren(); ++i)
    {
        const auto v = target.getChild (i);
        const auto id = v.getProperty ("id").toString();
        if (! isSceneParam (id)) continue;
        bool found = false;
        const auto owner = moduleOfParam (id, found);
        if (found && spill[(size_t) owner] && id != bypassParamId (owner))
        {
            spillover[id] = (float) v.getProperty ("value");
            continue;
        }
        if (auto* param = apvts.getParameter (id))
        {
            const float norm = param->convertTo0to1 ((float) v.getProperty ("value"));
            if (std::abs (norm - param->getValue()) > 1.0e-6f)
                param->setValueNotifyingHost (norm);
        }
    }
}

void GuitarProcessor::setSceneName (int index, const juce::String& name)
{
    if (! juce::isPositiveAndBelow (index, kNumScenes)) return;
    if (! isSceneUsed (index))
    {
        if (index == getCurrentScene()) storeCurrentScene();
        else copyCurrentSceneTo (index);
    }
    sceneTree (index).setProperty (kSceneName, name.trim(), nullptr);
}

void GuitarProcessor::copyCurrentSceneTo (int index)
{
    const int cur = getCurrentScene();
    if (! juce::isPositiveAndBelow (index, kNumScenes) || index == cur) return;
    storeCurrentScene();
    auto scenes = apvts.state.getChildWithName (kScenes);
    const auto oldName = sceneTree (index).getProperty (kSceneName);
    if (auto old = scenes.getChildWithProperty (kSceneIndex, index); old.isValid()) scenes.removeChild (old, nullptr);
    auto copy = scenes.getChildWithProperty (kSceneIndex, cur).createCopy();
    copy.setProperty (kSceneIndex, index, nullptr);
    if (oldName.toString().isNotEmpty()) copy.setProperty (kSceneName, oldName, nullptr);
    else copy.removeProperty (kSceneName, nullptr);
    scenes.appendChild (copy, nullptr);
}

void GuitarProcessor::clearScene (int index)
{
    if (index == getCurrentScene()) return;
    auto scenes = apvts.state.getChildWithName (kScenes);
    if (auto s = scenes.getChildWithProperty (kSceneIndex, index); s.isValid()) scenes.removeChild (s, nullptr);
}

void GuitarProcessor::resetScenes()
{
    if (auto scenes = apvts.state.getChildWithName (kScenes); scenes.isValid())
        apvts.state.removeChild (scenes, nullptr);
}

bool GuitarProcessor::isModuleUsed (ModuleId m) const
{
    const auto id = bypassParamId (m);
    if (auto* v = apvts.getRawParameterValue (id); v != nullptr && v->load() > 0.5f) return true;
    const auto scenes = apvts.state.getChildWithName (kScenes);
    for (int i = 0; i < scenes.getNumChildren(); ++i)
        if (const auto p = scenes.getChild (i).getChildWithProperty ("id", id); p.isValid() && (float) p.getProperty ("value") > 0.5f)
            return true;
    return false;
}

juce::String GuitarProcessor::getPresetPickup() const { return apvts.state.getProperty (ids::pickup).toString(); }

juce::String GuitarProcessor::getScenePickup (int index) const { return sceneTree (index).getProperty (ids::pickup).toString(); }

juce::String GuitarProcessor::getPickup() const
{
    const auto scene = getScenePickup (getCurrentScene());
    return scene.isNotEmpty() ? scene : getPresetPickup();
}

void GuitarProcessor::setPresetPickup (const juce::String& pickup)
{
    const auto text = Pickup::parse (pickup).toString();
    if (text.isEmpty()) apvts.state.removeProperty (ids::pickup, nullptr);
    else apvts.state.setProperty (ids::pickup, text, nullptr);
}

void GuitarProcessor::setScenePickup (int index, const juce::String& pickup)
{
    if (! juce::isPositiveAndBelow (index, kNumScenes)) return;
    const auto text = Pickup::parse (pickup).toString();
    if (! isSceneUsed (index))
    {
        if (text.isEmpty()) return;
        if (index == getCurrentScene()) storeCurrentScene();
        else copyCurrentSceneTo (index);
    }
    auto scene = sceneTree (index);
    if (text.isEmpty()) scene.removeProperty (ids::pickup, nullptr);
    else scene.setProperty (ids::pickup, text, nullptr);
}

//==============================================================================
std::unique_ptr<juce::XmlElement> GuitarProcessor::createStateXml()
{
    // com cenas em uso, a atual e regravada (o que voce mexeu nela vai junto)
    if (apvts.state.getChildWithName (kScenes).isValid()) storeCurrentScene();
    apvts.state.setProperty (ids::chainOrderList, orderToString (getOrder()), nullptr);
    apvts.state.removeProperty (ids::chainOrder, nullptr);
    auto xml = apvts.copyState().createXml();
    // cauda ainda tocando com os ajustes da cena anterior: o arquivo guarda os da cena atual
    if (xml != nullptr)
        for (const auto& [id, value] : spillover)
            if (auto* el = xml->getChildByAttribute ("id", id)) el->setAttribute ("value", (double) value);
    return xml;
}

void GuitarProcessor::restoreStateXml (const juce::XmlElement& xml)
{
    if (! xml.hasTagName (apvts.state.getType()))
        return;

    // Cada parametro recebe o valor final de uma vez (sem passar pelo padrao), para o audio nao
    // ouvir valores intermediarios. Parametros ausentes no XML (presets antigos) voltam ao padrao.
    std::map<juce::String, float> saved;
    for (auto* child : xml.getChildWithTagNameIterator ("PARAM"))
        saved[child->getStringAttribute ("id")] = (float) child->getDoubleAttribute ("value");

    // Presets de antes da 0.5 (bloco Drive): um bloco Drive so, com modo Overdrive/Distortion/Fuzz. O modo
    // Overdrive vira o bloco Overdrive (Mid-hump, o mesmo circuito); Distortion e Fuzz ficam no
    // bloco Distortion (Classic e Fuzz, tambem os mesmos circuitos).
    auto migrated = std::make_unique<juce::XmlElement> (xml);
    if (saved.count (ids::drvMode) > 0 && saved.count (ids::drvType) == 0)
    {
        const int oldMode = juce::roundToInt (saved[ids::drvMode]);
        const float on = saved.count (ids::drvOn) > 0 ? saved[ids::drvOn] : 1.0f;
        auto put = [&] (const juce::String& id, float v)
        {
            saved[id] = v;
            auto* el = migrated->getChildByAttribute ("id", id);
            if (el == nullptr) { el = migrated->createNewChildElement ("PARAM"); el->setAttribute ("id", id); }
            el->setAttribute ("value", (double) v);
        };
        if (oldMode == 0)
        {
            put (ids::odOn, on); put (ids::odType, 0.0f);
            put (ids::odDrive, saved.count (ids::drvGain) ? saved[ids::drvGain] : 4.0f);
            put (ids::odTone, saved.count (ids::drvTone) ? saved[ids::drvTone] : 5.5f);
            put (ids::odLevel, saved.count (ids::drvLevel) ? saved[ids::drvLevel] : 0.0f);
            put (ids::drvOn, 0.0f); put (ids::drvType, 0.0f);
        }
        else
        {
            put (ids::odOn, 0.0f);
            put (ids::drvType, oldMode == 2 ? 2.0f : 0.0f);
        }
        if (auto* old = migrated->getChildByAttribute ("id", ids::drvMode)) migrated->removeChildElement (old, true);
    }

    stateSwitched = true;
    spillover.clear();
    for (auto* param : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            const auto it = saved.find (ranged->getParameterID());
            ranged->setValueNotifyingHost (it != saved.end() ? ranged->convertTo0to1 (it->second) : ranged->getDefaultValue());
        }

    apvts.replaceState (juce::ValueTree::fromXml (*migrated));

    ChainOrder order = kDefaultOrder;
    if (xml.hasAttribute (ids::chainOrderList.toString()))
        order = orderFromString (xml.getStringAttribute (ids::chainOrderList.toString()));
    else if (xml.hasAttribute (ids::chainOrder.toString()))
        order = legacyOrder ((uint32_t) xml.getIntAttribute (ids::chainOrder.toString()));
    setOrder (order);
    triggerAsyncUpdate();
}

void GuitarProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = createStateXml())
        copyXmlToBinary (*xml, dest);
}

void GuitarProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        restoreStateXml (*xml);
}

//==============================================================================
juce::File GuitarProcessor::getAppFolder()
{
    const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    const auto folder = docs.getChildFile ("BundFx");
    const auto old = docs.getChildFile ("Timbre");

    // O app se chamava Timbre: na primeira vez, a pasta antiga (presets, IRs, gravacoes) passa a ser
    // a do BundFx, e os presets trocam a extensao .timbre por .bundfx.
    static std::once_flag once;
    std::call_once (once, [&]
    {
        if (folder.exists() || ! old.isDirectory()) return;
        if (! old.moveFileTo (folder)) return;
        for (const auto& f : folder.getChildFile ("Presets").findChildFiles (juce::File::findFiles, false, "*.timbre"))
            f.moveFileTo (f.withFileExtension ("bundfx"));
    });
    // se a pasta antiga nao pode ser movida (algum arquivo aberto), continua usando ela
    return (! folder.exists() && old.isDirectory()) ? old : folder;
}

juce::File GuitarProcessor::startRecording (bool includeDI)
{
    stopRecording();

    const double sr = currentSampleRate.load();
    auto folder = getRecordingsFolder();
    folder.createDirectory();
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S");

    auto makeWriter = [&] (const juce::File& file, int channels) -> std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        if (stream == nullptr) return {};

        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate (sr)
                                                       .withNumChannels (channels)
                                                       .withBitsPerSample (24));
        if (writer == nullptr) return {};
        return std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), recThread, 65536);
    };

    const auto wetFile = folder.getChildFile ("BundFx_" + stamp + ".wav");
    auto wet = makeWriter (wetFile, 2);
    if (wet == nullptr) return {};

    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> dry;
    if (includeDI)
        dry = makeWriter (folder.getChildFile ("BundFx_" + stamp + "_DI.wav"), 1);

    wetWriter = std::move (wet);
    dryWriter = std::move (dry);
    recordedSamples = 0;
    lastRecording = wetFile;

    const juce::ScopedLock sl (writerLock);
    activeWet = wetWriter.get();
    activeDry = dryWriter.get();
    return wetFile;
}

void GuitarProcessor::stopRecording()
{
    {
        const juce::ScopedLock sl (writerLock);
        activeWet = nullptr;
        activeDry = nullptr;
    }
    wetWriter.reset();
    dryWriter.reset();
}

double GuitarProcessor::getRecordedSeconds() const noexcept
{
    const double sr = currentSampleRate.load();
    return sr > 0 ? (double) recordedSamples.load() / sr : 0.0;
}

//==============================================================================
juce::Array<juce::File> PresetManager::getPresetFiles() const
{
    auto files = getFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension + ";*.timbre");
    files.sort();
    return files;
}

bool PresetManager::save (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    getFolder().createDirectory();
    auto xml = processor.createStateXml();
    if (xml == nullptr) return false;
    xml->setAttribute ("presetName", clean);
    if (! xml->writeTo (getFolder().getChildFile (clean + extension)))
        return false;
    currentName = clean;
    return true;
}

bool PresetManager::load (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr) return false;
    // preset feito em outro PC: o IR/captura pode estar aqui com o mesmo nome, em outra pasta
    for (const auto& [attr, folder] : { std::pair { ids::cabIrPath, GuitarProcessor::getIrFolder() },
                                        std::pair { ids::ampCapturePath, GuitarProcessor::getCapturesFolder() } })
        if (xml->hasAttribute (attr.toString()))
            xml->setAttribute (attr, resolveResource (xml->getStringAttribute (attr.toString()), folder));
    processor.restoreStateXml (*xml);
    if (processor.getCurrentScene() != 0)
        processor.selectScene (0);   // preset sempre abre na cena 1 (previsivel no palco)
    currentName = file.getFileNameWithoutExtension();
    return true;
}

juce::Array<juce::File> PresetManager::getUserPresetFiles() const
{
    juce::Array<juce::File> user;
    for (const auto& f : getPresetFiles())
        if (auto xml = juce::XmlDocument::parse (f); xml != nullptr && ! xml->hasAttribute ("factoryVersion"))
            user.add (f);
    return user;
}

//==============================================================================
namespace
{
    bool existsHere (const juce::String& path)
    {
        return path.isNotEmpty() && juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile();
    }

    juce::String fileNameOf (const juce::String& path)
    {
        // (fromLastOccurrenceOf devolve o texto todo quando nao acha o separador)
        auto name = path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
        if (name.startsWith ("pack:")) name = name.substring (5);
        return name.trim();
    }

    // para comparar presets: sem nome, sem versao de fabrica e com o IR/captura so pelo nome do arquivo
    juce::String comparable (juce::XmlElement xml)
    {
        xml.removeAttribute ("presetName");
        xml.removeAttribute ("factoryVersion");
        for (const auto& attr : { ids::cabIrPath, ids::ampCapturePath })
            if (xml.hasAttribute (attr.toString()))
                xml.setAttribute (attr, fileNameOf (xml.getStringAttribute (attr.toString())));
        return xml.toString();
    }

    // "Nome (2).ext", "Nome (3).ext"... (o do JUCE escreve "Nome(2)")
    juce::File numbered (const juce::File& folder, const juce::String& base, const juce::String& ext)
    {
        for (int n = 2;; ++n)
            if (auto f = folder.getChildFile (base + " (" + juce::String (n) + ")" + ext); ! f.exists()) return f;
    }

    // "Nome", "Nome (2)", "Nome (3)"... que ja existem: o mesmo pacote importado de novo cai num deles
    juce::Array<juce::File> sameNameFamily (const juce::File& folder, const juce::String& base, const juce::String& ext)
    {
        juce::Array<juce::File> family;
        if (auto f = folder.getChildFile (base + ext); f.existsAsFile()) family.add (f);
        for (int n = 2; n < 1000; ++n)
        {
            auto f = folder.getChildFile (base + " (" + juce::String (n) + ")" + ext);
            if (! f.existsAsFile()) break;
            family.add (f);
        }
        return family;
    }

    constexpr juce::int64 kMaxPackEntry = 200 * 1024 * 1024;   // capturas NAM tem poucos MB; nada de zip-bomba
}

juce::String PresetManager::resolveResource (const juce::String& path, const juce::File& folder)
{
    if (path.isEmpty() || existsHere (path)) return path;
    const auto name = fileNameOf (path);
    if (name.isEmpty() || name.containsAnyOf ("*?")) return path;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, name))
        return f.getFullPathName();
    return path;
}

bool PresetManager::isImportable (const juce::File& f)
{
    return f.existsAsFile() && f.hasFileExtension (juce::String (extension) + ";.timbre;" + packExtension + ";.zip;" + setlistExtension);
}

PresetManager::ExportResult PresetManager::exportPack (const juce::Array<juce::File>& presetFiles, const juce::File& destination,
                                                      const juce::Array<juce::File>& setlistFiles) const
{
    ExportResult result;
    juce::ZipFile::Builder zip;
    std::map<juce::String, juce::String> added;   // arquivo neste PC -> caminho dentro do pacote
    juce::StringArray usedNames;

    auto addResource = [&] (const juce::File& f, const juce::String& dir)
    {
        const auto key = f.getFullPathName();
        if (const auto it = added.find (key); it != added.end()) return it->second;
        auto name = f.getFileName();
        for (int n = 2; usedNames.contains (dir + "/" + name, true); ++n)
            name = f.getFileNameWithoutExtension() + " (" + juce::String (n) + ")" + f.getFileExtension();
        usedNames.add (dir + "/" + name);
        zip.addFile (f, 9, dir + "/" + name);
        ++result.files;
        return added[key] = "pack:" + dir + "/" + name;
    };

    for (const auto& file : presetFiles)
    {
        auto xml = juce::XmlDocument::parse (file);
        if (xml == nullptr || ! xml->hasTagName (processor.apvts.state.getType())) continue;
        const auto name = file.getFileNameWithoutExtension();
        xml->removeAttribute ("factoryVersion");   // quem recebe ganha uma copia sua, que a atualizacao nao mexe
        xml->setAttribute ("presetName", name);

        for (const auto& [attr, folder, dir] : { std::tuple { ids::cabIrPath, GuitarProcessor::getIrFolder(), juce::String ("IRs") },
                                                 std::tuple { ids::ampCapturePath, GuitarProcessor::getCapturesFolder(), juce::String ("Captures") } })
        {
            const auto path = xml->getStringAttribute (attr.toString());
            if (path.isEmpty()) continue;
            const auto here = resolveResource (path, folder);
            if (existsHere (here))
                xml->setAttribute (attr, addResource (juce::File (here), dir));
            else
            {
                result.missing.addIfNotAlreadyThere (fileNameOf (path));
                xml->setAttribute (attr, fileNameOf (path));   // quem tiver o arquivo com esse nome usa o dele
            }
        }

        const auto text = xml->toString();
        zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()), true),
                      9, "Presets/" + name + extension, juce::Time::getCurrentTime());
        ++result.presets;
    }

    for (const auto& file : setlistFiles)
    {
        auto xml = juce::XmlDocument::parse (file);
        if (xml == nullptr || ! xml->hasTagName ("SETLIST")) continue;
        const auto text = xml->toString();
        zip.addEntry (new juce::MemoryInputStream (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()), true),
                      9, "Setlists/" + file.getFileName(), juce::Time::getCurrentTime());
        ++result.setlists;
    }

    if (result.presets == 0 && result.setlists == 0) { result.error = "No preset to export"; return result; }
    destination.deleteFile();
    juce::FileOutputStream out (destination);
    if (! out.openedOk() || ! zip.writeToStream (out, nullptr))
    {
        result.error = "Could not write " + destination.getFileName();
        return result;
    }
    out.flush();
    result.ok = ! out.getStatus().failed();
    if (! result.ok) result.error = "Could not write " + destination.getFileName();
    return result;
}

juce::String PresetManager::importPresetXml (juce::XmlElement& xml, const juce::String& wantedName, ImportResult& result)
{
    xml.removeAttribute ("factoryVersion");
    auto clean = juce::File::createLegalFileName (wantedName.trim());
    if (clean.isEmpty()) clean = "Imported preset";

    getFolder().createDirectory();
    auto target = getFolder().getChildFile (clean + extension);
    if (target.existsAsFile())
    {
        const auto mine = comparable (xml);
        for (const auto& f : sameNameFamily (getFolder(), clean, extension))
            if (auto existing = juce::XmlDocument::parse (f); existing != nullptr && comparable (*existing) == mine)
            {
                result.unchanged.add (f.getFileNameWithoutExtension());
                return f.getFileNameWithoutExtension();
            }
        target = numbered (getFolder(), clean, extension);   // "Nome (2)"
    }
    xml.setAttribute ("presetName", target.getFileNameWithoutExtension());
    if (! xml.writeTo (target)) { result.errors.add ("Could not save " + target.getFileName()); return {}; }
    result.imported.add (target.getFileNameWithoutExtension());
    return target.getFileNameWithoutExtension();
}

void PresetManager::importSetlistXml (juce::XmlElement& xml, const juce::String& wantedName,
                                      const std::map<juce::String, juce::String>& presetNames, ImportResult& result)
{
    // preset que entrou como "Nome (2)": a musica passa a apontar para ele
    for (auto* song : xml.getChildWithTagNameIterator ("SONG"))
        if (const auto it = presetNames.find (song->getStringAttribute ("preset")); it != presetNames.end())
            song->setAttribute ("preset", it->second);

    auto clean = juce::File::createLegalFileName (wantedName.trim());
    if (clean.isEmpty()) clean = "Imported setlist";
    const auto folder = getSetlistFolder();
    folder.createDirectory();
    auto target = folder.getChildFile (clean + setlistExtension);
    if (target.existsAsFile())
    {
        auto withoutName = [] (juce::XmlElement x) { x.removeAttribute ("name"); return x.toString(); };
        const auto mine = withoutName (xml);
        for (const auto& f : sameNameFamily (folder, clean, setlistExtension))
            if (auto existing = juce::XmlDocument::parse (f); existing != nullptr && withoutName (*existing) == mine)
            {
                result.setlistsUnchanged.add (f.getFileNameWithoutExtension());
                return;
            }
        target = numbered (folder, clean, setlistExtension);
    }
    xml.setAttribute ("name", target.getFileNameWithoutExtension());
    if (xml.writeTo (target)) result.setlists.add (target.getFileNameWithoutExtension());
    else result.errors.add ("Could not save " + target.getFileName());
}

PresetManager::ImportResult PresetManager::importFiles (const juce::Array<juce::File>& files)
{
    ImportResult result;
    const auto stateTag = processor.apvts.state.getType().toString();

    for (const auto& file : files)
    {
        if (! isImportable (file)) { result.errors.add (file.getFileName() + ": not a BundFx preset"); continue; }

        if (file.hasFileExtension (setlistExtension))
        {
            auto xml = juce::XmlDocument::parse (file);
            if (xml == nullptr || ! xml->hasTagName ("SETLIST")) { result.errors.add (file.getFileName() + ": not a BundFx setlist"); continue; }
            if (file.getParentDirectory() == getSetlistFolder()) { result.setlistsUnchanged.add (file.getFileNameWithoutExtension()); continue; }
            importSetlistXml (*xml, file.getFileNameWithoutExtension(), {}, result);
            continue;
        }

        if (! file.hasFileExtension (juce::String (packExtension) + ";.zip"))
        {
            if (file.getParentDirectory() == getFolder()) { result.unchanged.add (file.getFileNameWithoutExtension()); continue; }
            auto xml = juce::XmlDocument::parse (file);
            if (xml == nullptr || xml->getTagName() != stateTag) { result.errors.add (file.getFileName() + ": not a BundFx preset"); continue; }
            for (const auto& [attr, folder] : { std::pair { ids::cabIrPath, GuitarProcessor::getIrFolder() },
                                                std::pair { ids::ampCapturePath, GuitarProcessor::getCapturesFolder() } })
                if (xml->hasAttribute (attr.toString()))
                    xml->setAttribute (attr, resolveResource (xml->getStringAttribute (attr.toString()), folder));
            importPresetXml (*xml, file.getFileNameWithoutExtension(), result);
            continue;
        }

        juce::ZipFile zip (file);
        std::map<juce::String, juce::String> extracted;   // caminho no pacote -> arquivo copiado aqui

        auto extract = [&] (const juce::String& packPath, const juce::File& destFolder) -> juce::String
        {
            if (const auto it = extracted.find (packPath); it != extracted.end()) return it->second;
            const int index = zip.getIndexOfFileName (packPath, true);
            const auto* entry = zip.getEntry (index);
            if (entry == nullptr || entry->uncompressedSize > kMaxPackEntry) return {};
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (index));
            if (in == nullptr) return {};
            juce::MemoryBlock data;
            in->readIntoMemoryBlock (data);

            // so o nome do arquivo (nunca as pastas do zip: nada sai da pasta de IRs/capturas)
            const auto name = juce::File::createLegalFileName (fileNameOf (packPath));
            if (name.isEmpty() || ! destFolder.createDirectory()) return {};
            auto target = destFolder.getChildFile (name);
            if (target.existsAsFile())
            {
                juce::MemoryBlock existing;
                if (target.loadFileAsData (existing) && existing == data) return extracted[packPath] = target.getFullPathName();
                target = numbered (destFolder, target.getFileNameWithoutExtension(), target.getFileExtension());
            }
            if (! target.replaceWithData (data.getData(), data.getSize())) return {};
            ++result.files;
            return extracted[packPath] = target.getFullPathName();
        };

        int found = 0;
        std::map<juce::String, juce::String> presetNames;   // nome no pacote -> nome que ficou aqui
        juce::Array<int> setlistEntries;
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* entry = zip.getEntry (i);
            const auto entryName = entry->filename;
            if (entryName.startsWithIgnoreCase ("__MACOSX") || entry->uncompressedSize > kMaxPackEntry) continue;
            if (entryName.endsWithIgnoreCase (setlistExtension)) { setlistEntries.add (i); continue; }
            if (! (entryName.endsWithIgnoreCase (extension) || entryName.endsWithIgnoreCase (".timbre"))) continue;

            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            if (in == nullptr) continue;
            auto xml = juce::XmlDocument::parse (in->readEntireStreamAsString());
            if (xml == nullptr || xml->getTagName() != stateTag) continue;
            ++found;

            for (const auto& [attr, folder] : { std::pair { ids::cabIrPath, GuitarProcessor::getIrFolder() },
                                                std::pair { ids::ampCapturePath, GuitarProcessor::getCapturesFolder() } })
            {
                const auto path = xml->getStringAttribute (attr.toString());
                if (path.isEmpty()) continue;
                juce::String local;
                if (path.startsWith ("pack:")) local = extract (path.substring (5), folder.getChildFile ("Imported"));
                if (local.isEmpty()) local = resolveResource (path, folder);
                xml->setAttribute (attr, local);
            }
            const auto packName = fileNameOf (entryName).upToLastOccurrenceOf (".", false, false);
            if (const auto finalName = importPresetXml (*xml, packName, result); finalName.isNotEmpty())
                presetNames[packName] = finalName;
        }

        // setlists depois dos presets, para saber com que nome cada preset ficou
        for (const int i : setlistEntries)
        {
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            if (in == nullptr) continue;
            auto xml = juce::XmlDocument::parse (in->readEntireStreamAsString());
            if (xml == nullptr || ! xml->hasTagName ("SETLIST")) continue;
            ++found;
            importSetlistXml (*xml, fileNameOf (zip.getEntry (i)->filename).upToLastOccurrenceOf (".", false, false), presetNames, result);
        }
        if (found == 0) result.errors.add (file.getFileName() + ": no BundFx presets inside");
    }
    return result;
}

juce::StringArray PresetManager::missingResources() const
{
    juce::StringArray missing;
    auto value = [this] (const juce::String& id) { auto* v = processor.apvts.getRawParameterValue (id); return v != nullptr ? (int) v->load() : -1; };

    if (value (ids::cabModel) == CabModule::kUserModel && ! existsHere (processor.getCabUserIrPath()))
    {
        const auto name = fileNameOf (processor.getCabUserIrPath());
        missing.add ("Missing IR " + (name.isNotEmpty() ? "\"" + name + "\" " : juce::String()) + "- using the 4x12");
    }
    if (value (ids::ampChannel) == (int) AmpModule::Channel::capture && ! existsHere (processor.getAmpCapturePath()))
    {
        const auto name = fileNameOf (processor.getAmpCapturePath());
        missing.add ("Missing capture " + (name.isNotEmpty() ? "\"" + name + "\" " : juce::String()) + "- using Crunch");
    }
    return missing;
}

bool PresetManager::remove (const juce::File& file)
{
    if (! file.existsAsFile()) return false;
    if (currentName == file.getFileNameWithoutExtension()) currentName.clear();
    return file.moveToTrash();
}

namespace
{
    struct FactoryPreset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> values;
        ChainOrder order;
        int since = 1;  // versao de fabrica em que o preset apareceu
        // cenas: nome e o que muda em relacao a cena 1 (que e o proprio preset)
        std::vector<std::pair<const char*, std::vector<std::pair<const char*, float>>>> scenes {};
    };

    // Nomes antigos (em portugues, ate a v3) -> nomes atuais. Arquivos de fabrica com o nome
    // antigo sao substituidos; os que o usuario salvou por cima ficam como estao.
    const std::pair<const char*, const char*> kRenamed[] = {
        { "01 Clean Cristalino", "01 Crystal Clean" }, { "02 Crunch Classico", "02 Classic Crunch" },
        { "05 Fuzz Vintage", "05 Vintage Fuzz" },      { "06 Ambiente", "06 Ambient" },
        { "07 Chorus Anos 80", "07 80s Chorus" },      { "08 Tremolo Vintage", "08 Vintage Tremolo" } };

    // Aumente quando mudar os presets de fabrica: arquivos gravados por uma versao anterior
    // (atributo factoryVersion menor) sao atualizados ao abrir o app. Presets que o usuario
    // salvou por cima (sem o atributo) nunca sao tocados.
    // v2: volumes equilibrados com DIs de guitarra reais (Crunch -4 dB, Clean +1 dB).
    // v3: bloco Mod na cadeia; novos presets 07 (chorus) e 08 (tremolo).
    // v4: app em ingles; presets renomeados (kRenamed).
    // v5: volumes do 07 (+2,5 dB) e do 08 (-1 dB) medidos com DIs reais.
    // v6: blocos Comp e EQ; 07 ganha compressor; novo 09 (Funk Clean).
    // v7: volume do 09 (+3 dB).
    // v8: novo 10 (Jangle Clean): clean brilhante e "jangly" dos anos 80 (estilo indie britanico).
    // v9: volume do 10 (+1,5 dB).
    // v10: cadeia com 10 blocos (Pitch e Wah entram desligados nos presets antigos).
    // v11: ajuste interno. v12: novos 11 Octave Fuzz, 12 Funk Wah, 13 Surf Spring. v13: volume do 12 (+2 dB).
    // v24: presets de artistas 24-31 (siglas e trocadilhos com as musicas). v25: 32-41, mais generos.
    // v26: captador recomendado em todos (kFactoryPickups). v27: terceiro lote, 42-51.
    constexpr int kFactoryVersion = 35;   // v28: pop punk e Arctic Monkeys, 52-61. v29: anos 80 e Men I Trust, 62-71. v30: 69 com o bloco Special. v31: solo do 66 no Mark Lead. v32: efeitos novos em destaque, 72-81. v33: Whammy, Ring Mod e Ducking, 82-91. v34: auditoria de timbre (graves do treble booster, 89 mais quente, volumes, 14 sem susto). v35: 18 e 19 menos abafados

    // Captador recomendado de cada preset de fabrica (Pickup.h) e, quando muda, por cena.
    // Preset fora da lista (14 First Amp) = qualquer captador, sem icone.
    struct FactoryPickup
    {
        const char* preset;
        const char* pickup;
        std::vector<std::pair<const char*, const char*>> scenes {};   // nome da cena -> captador
    };

    const std::vector<FactoryPickup>& factoryPickups()
    {
        static const std::vector<FactoryPickup> list {
            { "01 Crystal Clean", "sc:neck+middle" },    { "02 Classic Crunch", "hb:bridge" },
            { "03 Lead Solo", "hb:neck" },               { "04 Hi-Gain Riff", "hb:bridge" },
            { "05 Vintage Fuzz", "sc:neck" },            { "06 Ambient", "sc:neck" },
            { "07 80s Chorus", "sc:neck+middle" },       { "08 Vintage Tremolo", "sc:neck" },
            { "09 Funk Clean", "sc:middle+bridge" },     { "10 Jangle Clean", "sc:bridge" },
            { "11 Octave Fuzz", "sc:neck" },             { "12 Funk Wah", "sc:neck+middle" },
            { "13 Surf Spring", "sc:bridge" },           { "15 Blues Breaker", "hb:neck" },
            { "16 Treble Boost Rock", "hb:bridge" },     { "17 Muff Sustain", "hb:neck" },
            { "18 Swedish Death", "hb:bridge" },         { "19 Modern Metal", "hb:bridge" },
            { "20 Live Scenes", "hb:bridge", { { "Solo", "hb:neck" }, { "Big lead", "hb:neck" } } },
            { "21 Rotary Speaker", "sc:neck" },          { "22 Vibe Lead", "sc:neck" },
            { "23 Violin Lead", "hb:neck;tone rolled back" },
            { "24 Comfortably Dumb", "sc:bridge;Strat" },
            { "25 EVH Brown", "hb:bridge" },             { "26 Texas Puddle", "sc:neck" },
            { "27 Smells Like Teen Sprite", "hb:bridge" },
            { "28 Enter Sandwich", "hb:bridge;active" },
            { "29 Where the Streets Have No Shame", "any:bridge" },
            { "30 Little Ping", "sc:neck" },             { "31 November Downpour", "hb:neck" },
            { "32 Do I Wanna Snow", "hb:bridge" },       { "33 Biscuit Case", "hb:bridge" },
            { "34 Don't Look Back in Hangar", "hb:bridge", { { "Solo", "hb:neck" } } },
            { "35 Last Byte", "any:bridge" },
            { "36 Crazy Drain", "hb:bridge", { { "Solo", "hb:neck" } } },
            { "37 Folsom Prism Blues", "sc:bridge;Tele" },
            { "38 Autumn Sleeves", "hb:neck;hollow body" },
            { "39 Is This Glove", "sc:bridge" },         { "40 Only Swallow", "any:bridge" },
            { "41 The Chill Is Gone", "hb:neck+bridge" },
            { "42 Highway to Shell", "hb:bridge" },
            { "43 Sweet Child O' Lime", "hb:neck", { { "Solo", "hb:bridge" } } },
            { "44 Killer Quiche", "sc:middle+bridge" },  { "45 Under the Fridge", "sc:neck" },
            { "46 Crepe", "any:neck", { { "Chorus", "any:bridge" } } },
            { "47 Sultans of Swine", "sc:neck+middle;fingers, no pick" },
            { "48 Iron Pan", "hb:bridge" },              { "49 Cowboys from Shell", "hb:bridge" },
            { "50 Samba Pa Tea", "hb:neck" },            { "51 Plug In Gravy", "hb:bridge" },
            { "52 All the Small Strings", "hb:bridge" },  { "53 Shelf Esteem", "hb:bridge" },
            { "54 Misery Busyness", "hb:bridge" },        { "55 Sugar, We're Goin' Brown", "hb:bridge" },
            { "56 Welcome to the Black Charade", "hb:bridge", { { "Intro", "hb:neck" }, { "Solo", "hb:neck" } } },
            { "57 I Bet You Look Good on the Dance Flour", "sc:bridge" },
            { "58 506", "any:neck", { { "Climax", "any:bridge" } } },
            { "59 Frying Lightning", "any:neck" },         { "60 R U Wine", "any:bridge" },
            { "61 Tranquility Bass Hotel", "sc:neck" },
            { "62 Hungry Like the Golf", "hb:bridge" },   { "63 Everywear", "any:bridge;fingers, no pick" },
            { "64 Every Bread You Bake", "any:neck" },    { "65 Pictures of Ewe", "sc:bridge" },
            { "66 Purple Drain", "sc:bridge" },
            { "67 Billie Choppy", "sc:neck" },            { "68 Ring of Pasta", "sc:neck" },
            { "69 Tea Among Shrubs", "sc:neck+middle" },  { "70 Steven", "sc:neck" },
            { "71 Plum", "sc:neck" },
            { "72 Paint It Back", "sc:bridge" },          { "73 Are You Inexperienced", "sc:neck" },
            { "74 With or Without Shoe", "any:neck" },    { "75 The Toys Are Back in Town", "hb:neck" },
            { "76 The Snooper", "hb:bridge" },            { "77 Wonderwool", "any:neck" },
            { "78 Fish You Were Here", "any:neck" },      { "79 Hoppy Pollo", "any:neck" },
            { "80 Rock This Gown", "any:bridge;hollow body" },
            { "81 Master of Muppets", "hb:bridge" },
            { "82 Killing in the Mane", "hb:bridge" },    { "83 Seven Nation Armchair", "any:bridge" },
            { "84 Supermassive Black Mole", "hb:bridge" }, { "85 Wok", "hb:bridge" },
            { "86 Armadillo by Morning", "sc:bridge;Tele" },
            { "87 Pearanoid", "hb:bridge" },              { "88 Shells Bells", "hb:bridge" },
            { "89 Slow Dancing in a Burning Broom", "sc:neck" },
            { "90 For the Love of Cod", "hb:neck" },      { "91 Still Got the Brews", "hb:neck" },
        };
        return list;
    }

    std::vector<FactoryPreset> factoryPresets()
    {
        const ChainOrder std = kDefaultOrder;
        // fuzz antes do overdrive (como nos pedais de verdade: o fuzz quer a guitarra direto)
        const ChainOrder fuzzFirst { ModuleId::pitch, ModuleId::comp, ModuleId::wah, ModuleId::drive, ModuleId::od, ModuleId::eq2,
                                     ModuleId::amp, ModuleId::cab, ModuleId::match, ModuleId::eq, ModuleId::mod, ModuleId::mod2,
                                     ModuleId::delay, ModuleId::delay2, ModuleId::reverb };
        // Whammy depois do fuzz: o fuzz recebe a guitarra direto e o pitch transpoe o som ja distorcido
        const ChainOrder pitchAfterDrive { ModuleId::comp, ModuleId::wah, ModuleId::special, ModuleId::od, ModuleId::drive, ModuleId::pitch,
                                           ModuleId::eq2, ModuleId::amp, ModuleId::cab, ModuleId::match, ModuleId::eq, ModuleId::mod,
                                           ModuleId::mod2, ModuleId::delay, ModuleId::delay2, ModuleId::reverb };
        return {
            { "01 Crystal Clean", {
                { "out_level", -5.0f },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.0f },
                { "amp_treble", 6.0f }, { "amp_presence", 6.0f }, { "amp_master", 5.0f }, { "cab_model", 0 },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 420 }, { "dly_feedback", 25 }, { "dly_mix", 16 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 2.4f }, { "rev_mix", 22 } }, std },
            { "02 Classic Crunch", {
                { "out_level", -10.0f },
                { "drv_on", 0 }, { "amp_channel", 1 }, { "amp_gain", 6.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.5f },
                { "amp_treble", 6.0f }, { "amp_presence", 5.5f }, { "amp_master", 6.0f }, { "cab_model", 1 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 15 } }, std },
            { "03 Lead Solo", {
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 2.0f }, { "od_tone", 6.0f }, { "od_level", 4.0f },
                { "amp_channel", 2 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 6.0f }, { "amp_master", 5.5f }, { "cab_model", 2 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 450 }, { "dly_feedback", 35 }, { "dly_mix", 22 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.4f }, { "rev_mix", 16 } }, std },
            { "04 Hi-Gain Riff", {
                { "gate_thresh", -55.0f }, { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 1.0f }, { "od_tone", 6.0f },
                { "od_level", 6.0f }, { "amp_channel", 2 }, { "amp_gain", 7.5f }, { "amp_bass", 6.0f }, { "amp_mid", 4.0f },
                { "amp_treble", 6.0f }, { "amp_presence", 6.5f }, { "amp_master", 5.0f }, { "cab_model", 2 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 8 } }, std },
            { "05 Vintage Fuzz", {
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 6.0f }, { "drv_tone", 5.0f }, { "drv_level", -4.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.0f }, { "amp_mid", 6.0f }, { "cab_model", 1 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 12 } }, std },
            { "06 Ambient", {
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 3.5f }, { "amp_treble", 6.0f }, { "cab_model", 0 },
                { "dly_on", 1 }, { "dly_mode", 2 }, { "dly_time", 500 }, { "dly_feedback", 45 }, { "dly_mix", 30 },
                { "dly_mod", 4.0f }, { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 6.0f }, { "rev_predelay", 40 },
                { "rev_size", 8.0f }, { "rev_mix", 35 } }, std },
            { "07 80s Chorus", {
                { "out_level", -2.5f },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 5.0f }, { "amp_mid", 4.5f },
                { "amp_treble", 6.5f }, { "amp_presence", 6.5f }, { "cab_model", 0 },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 12.0f }, { "cmp_blend", 80 },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.7f }, { "mod_depth", 6.0f }, { "mod_mix", 50 },
                { "mod_texture", 4.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 380 }, { "dly_feedback", 22 }, { "dly_mix", 14 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.2f }, { "rev_mix", 20 } }, std, 3 },
            { "08 Vintage Tremolo", {
                { "out_level", -6.0f },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f },
                { "amp_treble", 6.0f }, { "amp_presence", 5.0f }, { "amp_master", 6.0f }, { "cab_model", 0 },
                { "mod_on", 1 }, { "mod_mode", 2 }, { "mod_rate", 4.5f }, { "mod_depth", 6.0f }, { "mod_texture", 3.0f },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.6f }, { "rev_mix", 22 } }, std, 3 },
            { "09 Funk Clean", {
                { "out_level", -2.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 6.5f }, { "cmp_attack", 6.0f }, { "cmp_blend", 85 },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 4.5f }, { "amp_mid", 5.5f },
                { "amp_treble", 6.5f }, { "amp_presence", 6.0f }, { "cab_model", 0 },
                { "eq_on", 1 }, { "eq_low", -2.0f }, { "eq_lowmid", -3.0f }, { "eq_highmid", 3.0f }, { "eq_high", 2.0f },
                { "eq_lowcut", 90.0f },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, std, 6 },
            // Clean cristalino de arpejos: amp limpo com bastante headroom, compressor leve que deixa a
            // palheta passar (attack lento) e iguala as cordas, EQ tirando o embolado e abrindo o brilho,
            // chorus discreto e lento, um eco curto bem baixo e um plate curto.
            { "10 Jangle Clean", {
                { "out_level", -1.5f },
                { "cmp_on", 1 }, { "cmp_sustain", 3.5f }, { "cmp_attack", 18.0f }, { "cmp_blend", 70 },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 3.5f }, { "amp_bass", 4.0f }, { "amp_mid", 5.0f },
                { "amp_treble", 7.0f }, { "amp_presence", 6.5f }, { "amp_master", 4.5f }, { "cab_model", 0 },
                { "eq_on", 1 }, { "eq_low", -1.5f }, { "eq_lowmid", -3.5f }, { "eq_highmid", 2.0f }, { "eq_high", 3.5f },
                { "eq_lowcut", 90.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.5f }, { "mod_depth", 3.5f }, { "mod_mix", 35 },
                { "mod_texture", 3.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 340 }, { "dly_feedback", 18 }, { "dly_mix", 10 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.6f }, { "rev_mix", 16 } }, std, 8 },
            // Oitava abaixo (motor de baixa latencia) antes de um fuzz: som gordo, quase de baixo+guitarra.
            { "11 Octave Fuzz", {
                { "pit_on", 1 }, { "pit_mode", 0 }, { "pit_engine", 0 }, { "pit_sub", 75 }, { "pit_up", 0 }, { "pit_dry", 100 },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 6.5f }, { "drv_tone", 5.5f }, { "drv_level", -5.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.0f }, { "amp_mid", 6.0f }, { "cab_model", 1 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, std, 12 },
            // Wah de envelope (a palhetada abre o filtro) sobre o clean de funk.
            { "12 Funk Wah", {
                { "out_level", 0.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 6.0f }, { "cmp_attack", 6.0f }, { "cmp_blend", 85 },
                { "wah_on", 1 }, { "wah_mode", 0 }, { "wah_pos", 1.5f }, { "wah_sens", 7.0f }, { "wah_q", 6.0f }, { "wah_mix", 100 },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 4.5f }, { "amp_mid", 5.5f },
                { "amp_treble", 6.0f }, { "amp_presence", 5.5f }, { "cab_model", 0 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 10 } }, std, 12 },
            // Clean brilhante com mola encharcada e tremolo: o som de surf dos anos 60.
            { "13 Surf Spring", {
                { "out_level", -3.0f },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 4.0f }, { "amp_mid", 5.0f },
                { "amp_treble", 7.0f }, { "amp_presence", 6.0f }, { "amp_master", 5.0f }, { "cab_model", 0 },
                { "mod_on", 1 }, { "mod_mode", 2 }, { "mod_rate", 5.5f }, { "mod_depth", 4.5f }, { "mod_texture", 2.0f },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 2.8f }, { "rev_size", 6.0f },
                { "rev_tone", 6.5f }, { "rev_mix", 32 } }, std, 12 },
            // Preset de comedia: o primeiro amp do adolescente. Distorcao enfiada no canal Lead, o medio
            // zerado ("assim fica mais metal") e um EQ grafico em sorriso, o alto-falante pequeno com o mic
            // colado no centro, no quarto, e muita mola. Continua a piada, mas sem susto: volume no nivel dos
            // outros, gate ligado (o chiado nao entra junto com o preset) e agudos fora do talo.
            { "14 First Amp (Teen)", {
                { "out_level", -12.5f }, { "gate_on", 1 }, { "gate_thresh", -55.0f },
                { "drv_on", 1 }, { "drv_type", 0 }, { "drv_gain", 7.0f }, { "drv_tone", 6.0f }, { "drv_level", 4.0f },
                { "amp_channel", 2 }, { "amp_gain", 8.0f }, { "amp_bass", 7.0f }, { "amp_mid", 0.0f },
                { "amp_treble", 6.5f }, { "amp_presence", 6.0f }, { "amp_master", 8.0f },
                { "cab_model", 0 }, { "cab_lowcut", 20.0f }, { "cab_highcut", 10000.0f },
                { "cab_micpos", 0.0f }, { "cab_micdist", 0.0f }, { "cab_room", 25.0f }, { "cab_roomsize", 0 },
                { "eq_on", 1 }, { "eq_low", 2.0f }, { "eq_lowmid", 5.0f }, { "eq_mid", -9.0f }, { "eq_highmid", -3.0f },
                { "eq_high", -2.0f }, { "eq_lowcut", 20.0f }, { "eq_highcut", 20000.0f },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 4.0f }, { "rev_size", 4.0f },
                { "rev_tone", 6.0f }, { "rev_mix", 20 } }, std, 15 },
            // Overdrive "Blues" na beira: o amp limpo quase quebrando, o pedal faz o resto.
            { "15 Blues Breaker", {
                { "out_level", -13.0f },
                { "od_on", 1 }, { "od_type", 2 }, { "od_drive", 6.0f }, { "od_tone", 6.0f }, { "od_level", 2.0f },
                { "drv_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f },
                { "amp_treble", 6.0f }, { "amp_presence", 5.5f }, { "amp_master", 6.0f }, { "cab_model", 1 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 14 } }, std, 17 },
            // Treble booster no amp ja crocante: o rock britanico do fim dos anos 60.
            { "16 Treble Boost Rock", {
                { "out_level", -8.0f },
                { "od_on", 1 }, { "od_type", 4 }, { "od_drive", 7.0f }, { "od_tone", 6.0f }, { "od_level", 0.0f },
                { "drv_on", 0 }, { "amp_channel", 1 }, { "amp_gain", 6.5f }, { "amp_bass", 7.0f }, { "amp_mid", 6.5f },
                { "amp_treble", 5.0f }, { "amp_presence", 4.0f }, { "amp_master", 6.5f }, { "cab_model", 2 },
                // o treble booster corta muito grave: o amp e o EQ devolvem o corpo
                { "eq_on", 1 }, { "eq_low", 8.0f }, { "eq_lowmid", 5.0f }, { "eq_highmid", -2.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 20 }, { "dly_mix", 10 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.4f }, { "rev_mix", 12 } }, std, 17 },
            // Big Muff num amp limpo, com analog delay: sustain infinito para solos.
            { "17 Muff Sustain", {
                { "out_level", -8.0f },
                { "drv_on", 1 }, { "drv_type", 3 }, { "drv_gain", 7.0f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.5f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "cab_model", 1 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 30 }, { "dly_mix", 18 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.0f }, { "rev_mix", 14 } }, std, 17 },
            // O pedal sueco no talo (Tone tambem) num amp quase limpo, como no death metal de Estocolmo.
            { "18 Swedish Death", {
                { "out_level", -8.0f }, { "gate_thresh", -50.0f },
                { "drv_on", 1 }, { "drv_type", 4 }, { "drv_gain", 8.5f }, { "drv_tone", 10.0f }, { "drv_level", 0.0f },
                { "amp_channel", 1 }, { "amp_gain", 3.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 5.0f }, { "cab_model", 2 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 8 } }, std, 17 },
            // High-gain moderno e apertado: grave firme, medio um pouco cavado, gate fechado.
            { "19 Modern Metal", {
                { "out_level", -8.0f }, { "gate_thresh", -52.0f },
                { "drv_on", 1 }, { "drv_type", 5 }, { "drv_gain", 7.0f }, { "drv_level", 0.0f },
                { "drv_bass", 6.0f }, { "drv_mid", 4.0f }, { "drv_treble", 7.5f },
                { "amp_channel", 1 }, { "amp_gain", 3.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 7.0f }, { "amp_master", 5.0f }, { "cab_model", 2 },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 8 } }, std, 17 },
            // Um preset, quatro sons: base, solo, limpo e solo atmosferico, trocados sem corte (F1-F4 ou pedal MIDI).
            { "20 Live Scenes", {
                { "out_level", -10.0f },
                { "od_on", 0 }, { "od_type", 0 }, { "od_drive", 2.0f }, { "od_tone", 6.0f }, { "od_level", 5.0f },
                { "drv_on", 0 }, { "amp_channel", 1 }, { "amp_gain", 6.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.5f },
                { "amp_treble", 6.0f }, { "amp_presence", 5.5f }, { "amp_master", 6.0f }, { "cab_model", 1 },
                { "mod_on", 0 }, { "mod_mode", 0 }, { "mod_rate", 0.7f }, { "mod_depth", 5.0f }, { "mod_mix", 45 },
                { "dly_on", 0 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 30 }, { "dly_mix", 20 },
                { "dly2_on", 0 }, { "dly2_mode", 0 }, { "dly2_time", 110 }, { "dly2_feedback", 8 }, { "dly2_mix", 18 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 14 } }, std, 20,
              { { "Rhythm", {} },
                { "Solo", { { "od_on", 1 }, { "dly_on", 1 }, { "out_level", -9.0f } } },
                { "Clean", { { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_treble", 6.5f }, { "amp_master", 5.0f },
                             { "mod_on", 1 }, { "rev_type", 2 }, { "rev_decay", 2.4f }, { "rev_mix", 22 }, { "out_level", -2.5f } } },
                { "Big lead", { { "od_on", 1 }, { "dly_on", 1 }, { "dly_mix", 24 }, { "dly2_on", 1 },
                                { "rev_type", 1 }, { "rev_decay", 3.0f }, { "rev_mix", 24 }, { "out_level", -10.5f } } } } },
            // Caixa giratoria num crunch leve: cena 1 = lento, cena 2 = rapido (acelera com inercia, como o pedal do orgao).
            { "21 Rotary Speaker", {
                { "out_level", -6.5f },
                { "amp_channel", 1 }, { "amp_gain", 4.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 5.5f }, { "cab_model", 1 },
                { "mod_on", 1 }, { "mod_mode", 5 }, { "mod_rate", 0.8f }, { "mod_depth", 6.0f }, { "mod_mix", 100 }, { "mod_texture", 3.0f },
                { "dly_on", 0 }, { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.4f }, { "rev_mix", 14 } }, std, 22,
              { { "Slow", {} }, { "Fast", { { "mod_rate", 6.7f } } } } },
            // Lead psicodelico: fuzz macio, Uni-Vibe pulsando e um delay analogico.
            { "22 Vibe Lead", {
                { "out_level", -9.0f },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 6.0f }, { "drv_tone", 5.0f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f }, { "cab_model", 1 },
                { "mod_on", 1 }, { "mod_mode", 6 }, { "mod_rate", 1.3f }, { "mod_depth", 6.0f }, { "mod_mix", 50 }, { "mod_texture", 5.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 30 }, { "dly_mix", 18 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.2f }, { "rev_mix", 16 } }, std, 21 },
            // Lead "de violino" do guitar hero texano dos anos 90: fuzz macio -> overdrive valvulado -> Marshall
            // crocante num 4x12, tom da guitarra fechado (sem agudo aspero, medio na frente) e dois delays.
            { "23 Violin Lead", {
                { "out_level", -9.8f }, { "gate_thresh", -60.0f },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 5.0f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "od_on", 1 }, { "od_type", 1 }, { "od_drive", 3.5f }, { "od_tone", 5.5f }, { "od_level", 3.0f },
                { "amp_channel", 1 }, { "amp_gain", 6.0f }, { "amp_bass", 3.5f }, { "amp_mid", 7.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.0f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 40.0f },
                { "eq_on", 1 }, { "eq_lowcut", 100.0f }, { "eq_low", -1.0f }, { "eq_lowmid", -4.5f }, { "eq_mid", 2.5f }, { "eq_highmid", 1.5f }, { "eq_high", -1.5f },
                { "mod_on", 0 }, { "mod_mode", 0 }, { "mod_rate", 0.6f }, { "mod_depth", 4.0f }, { "mod_mix", 35 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 22 }, { "dly_mix", 20 }, { "dly_tone", 4.5f }, { "dly_mod", 2.5f },
                { "dly2_on", 1 }, { "dly2_mode", 2 }, { "dly2_time", 640 }, { "dly2_feedback", 18 }, { "dly2_mix", 14 }, { "dly2_tone", 5.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.0f }, { "rev_predelay", 25 }, { "rev_mix", 14 } }, fuzzFirst, 23,
              { { "Lead", {} },
                { "Intro", { { "out_level", -10.6f }, { "dly_mix", 28 }, { "dly_feedback", 32 }, { "dly2_mix", 20 }, { "rev_decay", 2.8f }, { "rev_mix", 22 } } },
                { "Rhythm", { { "drv_on", 0 }, { "od_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 4.5f },
                              { "amp_mid", 5.5f }, { "amp_treble", 6.5f }, { "amp_presence", 5.5f }, { "amp_master", 5.5f },
                              { "cab_model", 1 }, { "cab_highcut", 9000.0f }, { "eq_on", 0 }, { "mod_on", 1 },
                              { "dly_mix", 12 }, { "dly2_on", 0 }, { "rev_mix", 16 }, { "out_level", -4.0f } } } } },

            // ---- v24: timbres de artistas (sigla do guitarrista ou trocadilho com a musica) ----
            // Solo de estadio do floydiano: Big Muff macio num amp limpo de muita folga, 4x12, delay longo e hall.
            { "24 Comfortably Dumb", {
                { "out_level", -6.2f }, { "gate_thresh", -62.0f },
                { "drv_on", 1 }, { "drv_type", 3 }, { "drv_gain", 5.5f }, { "drv_tone", 4.5f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 4.5f }, { "amp_mid", 6.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 6500.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_lowmid", -2.0f }, { "eq_mid", 2.0f }, { "eq_high", -2.5f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 440 }, { "dly_feedback", 32 }, { "dly_mix", 24 }, { "dly_tone", 5.0f }, { "dly_mod", 1.5f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 3.2f }, { "rev_predelay", 30 }, { "rev_mix", 20 } }, fuzzFirst, 24,
              { { "Solo", {} },
                { "Verse clean", { { "drv_on", 0 }, { "amp_gain", 4.0f }, { "amp_treble", 6.0f }, { "eq_on", 0 },
                                   { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.7f }, { "mod_depth", 4.5f }, { "mod_mix", 35 },
                                   { "dly_mix", 16 }, { "rev_mix", 22 }, { "out_level", -4.4f } } } } },
            // O "brown sound": Marshall plexi no talo (sem pedal de drive), 4x12, phaser laranja e o eco curto do Echoplex.
            { "25 EVH Brown", {
                { "out_level", -10.0f }, { "gate_thresh", -55.0f },
                { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "amp_bass", 4.0f }, { "amp_mid", 6.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.5f }, { "amp_master", 7.5f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f }, { "cab_room", 12 },
                { "mod_on", 0 }, { "mod_mode", 1 }, { "mod_rate", 0.45f }, { "mod_depth", 4.0f }, { "mod_mix", 45 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 290 }, { "dly_feedback", 18 }, { "dly_mix", 12 }, { "dly_tone", 4.5f },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.8f }, { "rev_mix", 14 } }, std, 24,
              { { "Brown", {} },
                { "Phaser", { { "mod_on", 1 }, { "out_level", -7.7f } } },
                { "Solo", { { "amp_gain", 7.8f }, { "dly_mix", 20 }, { "dly_feedback", 30 }, { "rev_mix", 18 }, { "out_level", -8.3f } } } } },
            // Texas blues: Tube Screamer na frente de um Fender limpo quase quebrando, mola e nada mais.
            { "26 Texas Puddle", {
                { "out_level", -14.5f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 3.0f }, { "od_tone", 6.0f }, { "od_level", 6.0f },
                { "amp_channel", 0 }, { "amp_gain", 6.5f }, { "amp_bass", 6.5f }, { "amp_mid", 5.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 7.0f },
                { "cab_model", 1 }, { "cab_lowcut", 70.0f }, { "cab_highcut", 8500.0f }, { "cab_micpos", 25.0f },
                { "eq_on", 1 }, { "eq_low", 3.5f }, { "eq_lowmid", 6.5f }, { "eq_mid", -2.0f },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 2.0f }, { "rev_mix", 18 } }, std, 24,
              { { "Lead", {} },
                { "Rhythm", { { "od_drive", 1.5f }, { "od_level", 3.0f }, { "out_level", -14.0f } } } } },
            // Grunge de 91: estrofe limpa com chorus aguado, refrao com o distortion laranja num amp crocante.
            { "27 Smells Like Teen Sprite", {
                { "out_level", -2.3f },
                { "drv_on", 0 }, { "drv_type", 0 }, { "drv_gain", 7.5f }, { "drv_tone", 5.0f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 4.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 5.5f },
                { "cab_model", 2 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 8000.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 1.2f }, { "mod_depth", 6.5f }, { "mod_mix", 50 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, std, 24,
              { { "Verse", {} },
                { "Chorus", { { "drv_on", 1 }, { "amp_channel", 1 }, { "amp_gain", 5.5f }, { "amp_mid", 5.0f }, { "mod_on", 0 },
                              { "gate_thresh", -55.0f }, { "out_level", -9.2f } } },
                { "Solo", { { "drv_on", 1 }, { "drv_gain", 8.5f }, { "amp_channel", 1 }, { "amp_gain", 6.0f }, { "amp_mid", 6.0f }, { "mod_on", 0 },
                            { "gate_thresh", -55.0f }, { "out_level", -7.6f } } } } },
            // Thrash do inicio dos 90: canal lead com boost apertado na frente, medios cavados, gate fechado.
            { "28 Enter Sandwich", {
                { "out_level", -4.5f }, { "gate_thresh", -48.0f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 0.5f }, { "od_tone", 6.5f }, { "od_level", 7.0f },
                { "amp_channel", 2 }, { "amp_gain", 7.5f }, { "amp_bass", 6.0f }, { "amp_mid", 3.5f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 6500.0f }, { "cab_micpos", 40.0f },
                { "eq_on", 1 }, { "eq_lowcut", 80.0f }, { "eq_low", 1.5f }, { "eq_mid", -3.0f }, { "eq_highmid", -1.0f }, { "eq_high", -2.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 8 } }, std, 24,
              { { "Riff", {} },
                { "Clean intro", { { "od_on", 0 }, { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_mid", 5.0f }, { "eq_on", 0 },
                                   { "gate_thresh", -60.0f }, { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 25 },
                                   { "dly_mix", 18 }, { "rev_decay", 1.8f }, { "rev_mix", 18 }, { "out_level", -4.9f } } },
                { "Solo", { { "amp_mid", 5.5f }, { "eq_mid", 0.0f }, { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 },
                            { "dly_feedback", 25 }, { "dly_mix", 16 }, { "rev_mix", 12 }, { "out_level", -4.3f } } } } },
            // O eco de colcheia pontuada do guitarrista irlandes: Vox brilhante na beira, delay a 126 BPM (357 ms).
            { "29 Where the Streets Have No Shame", {
                { "out_level", -10.4f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 15.0f }, { "cmp_blend", 70 },
                { "amp_channel", 1 }, { "amp_gain", 4.5f }, { "amp_bass", 4.0f }, { "amp_mid", 5.5f }, { "amp_treble", 7.5f },
                { "amp_presence", 6.5f }, { "amp_master", 5.5f },
                { "cab_model", 1 }, { "cab_lowcut", 110.0f }, { "cab_highcut", 9500.0f }, { "cab_micpos", 20.0f },
                { "eq_on", 1 }, { "eq_lowmid", -1.0f }, { "eq_mid", -2.5f }, { "eq_highmid", 3.0f }, { "eq_high", 2.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 357 }, { "dly_feedback", 42 }, { "dly_mix", 40 }, { "dly_tone", 6.0f },
                { "dly2_on", 1 }, { "dly2_mode", 2 }, { "dly2_time", 476 }, { "dly2_feedback", 20 }, { "dly2_mix", 14 }, { "dly2_tone", 5.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.6f }, { "rev_mix", 18 } }, std, 24 },
            // Balada psicodelica de 67: captador do braco, Marshall limpo e a caixa Leslie girando devagar.
            { "30 Little Ping", {
                { "out_level", -3.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 8500.0f }, { "cab_micpos", 40.0f },
                { "mod_on", 1 }, { "mod_mode", 5 }, { "mod_rate", 0.8f }, { "mod_depth", 5.0f }, { "mod_mix", 60 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.4f }, { "rev_mix", 16 } }, std, 24,
              { { "Intro", {} },
                { "Solo", { { "od_on", 1 }, { "od_type", 2 }, { "od_drive", 4.5f }, { "od_tone", 5.5f }, { "od_level", 4.0f },
                            { "mod_rate", 6.5f }, { "mod_mix", 45 }, { "out_level", -6.8f } } } } },
            // Solo de balada de estadio do cartola: Les Paul no captador do braco num JCM800, medio gordo, delay e hall.
            { "31 November Downpour", {
                { "out_level", -6.4f }, { "gate_thresh", -60.0f },
                { "amp_channel", 2 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 7.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 40.0f },
                { "eq_on", 1 }, { "eq_lowmid", -1.5f }, { "eq_mid", 2.0f }, { "eq_high", -1.5f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 25 }, { "dly_mix", 20 }, { "dly_tone", 4.5f }, { "dly_mod", 2.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.6f }, { "rev_predelay", 25 }, { "rev_mix", 18 } }, std, 24,
              { { "Solo", {} },
                { "Rhythm", { { "amp_gain", 5.5f }, { "amp_mid", 6.0f }, { "eq_on", 0 }, { "dly_on", 0 }, { "rev_mix", 12 }, { "out_level", -7.4f } } },
                { "Outro", { { "amp_gain", 7.2f }, { "dly_mix", 26 }, { "dly_feedback", 32 }, { "rev_mix", 22 }, { "out_level", -6.6f } } } } },

            // ---- v25: mais generos ----
            // Indie de Sheffield, 2013: fuzz seco e meio "quebrado" num amp morno, quase sem ambiencia.
            { "32 Do I Wanna Snow", {
                { "out_level", -11.4f }, { "gate_thresh", -52.0f },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 6.0f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "amp_channel", 1 }, { "amp_gain", 4.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 5.5f }, { "amp_master", 5.5f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 35.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 8 } }, fuzzFirst, 25,
              { { "Riff", {} },
                { "Chorus", { { "drv_gain", 7.5f }, { "amp_gain", 5.5f }, { "rev_type", 2 }, { "rev_decay", 1.8f }, { "rev_mix", 18 } } } } },
            // Pop punk de 94: plexi modificado no talo, medio na cara, palhetada abafada apertada e seca.
            { "33 Biscuit Case", {
                { "out_level", -9.2f }, { "gate_thresh", -52.0f },
                { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "amp_bass", 5.5f }, { "amp_mid", 7.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 7.0f },
                { "cab_model", 2 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_lowcut", 90.0f }, { "eq_low", 1.0f }, { "eq_lowmid", -1.5f }, { "eq_mid", 1.5f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.7f }, { "rev_mix", 7 } }, std, 25,
              { { "Verse", {} },
                { "Chorus", { { "amp_gain", 7.6f }, { "eq_low", 2.0f }, { "out_level", -9.7f } } } } },
            // Britpop de Manchester: Les Paul num Marshall com muito medio, parede de base e solo com eco.
            { "34 Don't Look Back in Hangar", {
                { "out_level", -10.0f },
                { "amp_channel", 1 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 7.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 40.0f },
                { "dly_on", 0 }, { "dly_mode", 1 }, { "dly_time", 400 }, { "dly_feedback", 25 }, { "dly_mix", 20 }, { "dly_tone", 4.5f },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 2.0f }, { "rev_mix", 16 } }, std, 25,
              { { "Rhythm", {} },
                { "Solo", { { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 3.0f }, { "od_tone", 5.0f }, { "od_level", 5.0f },
                            { "dly_on", 1 }, { "rev_mix", 20 }, { "out_level", -8.6f } } } } },
            // Garage rock de Nova York, 2001: Fender com pouca folga, timbre fino e meio "lo-fi", seco e no meio.
            { "35 Last Byte", {
                { "out_level", -9.0f },
                { "od_on", 1 }, { "od_type", 2 }, { "od_drive", 3.5f }, { "od_tone", 6.0f }, { "od_level", 2.0f },
                { "amp_channel", 1 }, { "amp_gain", 5.0f }, { "amp_bass", 4.5f }, { "amp_mid", 7.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 5.0f }, { "amp_master", 5.5f },
                { "cab_model", 1 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 6000.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_lowcut", 110.0f }, { "eq_lowmid", -2.0f }, { "eq_mid", 2.5f }, { "eq_highcut", 6500.0f },
                { "rev_on", 0 } }, std, 25,
              { { "Rhythm", {} },
                { "Lead", { { "od_drive", 5.5f }, { "od_level", 3.5f }, { "amp_gain", 6.0f }, { "eq_highmid", 2.0f }, { "out_level", -8.2f } } } } },
            // Metal neoclassico de 1980: Marshall modificado + distorcao do pedal amarelo como empurrao, medio alto.
            { "36 Crazy Drain", {
                { "out_level", -9.5f }, { "gate_thresh", -52.0f },
                { "drv_on", 1 }, { "drv_type", 0 }, { "drv_gain", 3.5f }, { "drv_tone", 6.0f }, { "drv_level", 3.0f },
                { "amp_channel", 2 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 7.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_lowmid", -2.0f }, { "eq_mid", 3.0f }, { "eq_highmid", 1.5f }, { "eq_high", -1.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 1.6f }, { "rev_mix", 10 } }, std, 25,
              { { "Riff", {} },
                { "Solo", { { "drv_gain", 4.5f }, { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.8f }, { "mod_depth", 3.0f }, { "mod_mix", 25 },
                            { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 28 }, { "dly_mix", 20 },
                            { "rev_mix", 16 }, { "out_level", -7.0f } } } } },
            // Country do "boom-chicka-boom": Telecaster limpa e estalada, compressor, slapback curto e mola.
            { "37 Folsom Prism Blues", {
                { "out_level", -8.5f },
                { "cmp_on", 1 }, { "cmp_sustain", 6.0f }, { "cmp_attack", 20.0f }, { "cmp_blend", 80 },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 4.5f }, { "amp_mid", 5.0f }, { "amp_treble", 7.0f },
                { "amp_presence", 6.5f }, { "amp_master", 5.5f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 10000.0f }, { "cab_micpos", 20.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 110 }, { "dly_feedback", 10 }, { "dly_mix", 22 }, { "dly_tone", 5.5f },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 1.6f }, { "rev_mix", 14 } }, std, 25 },
            // Jazz de standard: guitarra de caixa no captador do braco, limpo, sem agudo, sala pequena.
            { "38 Autumn Sleeves", {
                { "out_level", -1.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 6.5f }, { "amp_mid", 5.5f }, { "amp_treble", 3.0f },
                { "amp_presence", 3.0f }, { "amp_master", 5.0f },
                { "cab_model", 0 }, { "cab_lowcut", 70.0f }, { "cab_highcut", 4500.0f }, { "cab_micpos", 50.0f },
                { "eq_on", 1 }, { "eq_lowmid", 1.5f }, { "eq_highmid", -2.0f }, { "eq_high", -3.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 14 } }, std, 25 },
            // Reggae de raiz: o "skank" seco e fino no contratempo, sem grave, mola curta.
            { "39 Is This Glove", {
                { "out_level", -2.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 5.0f }, { "cmp_attack", 1.5f }, { "cmp_blend", 100 },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 3.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 5.0f },
                { "cab_model", 1 }, { "cab_lowcut", 220.0f }, { "cab_highcut", 8000.0f },
                { "eq_on", 1 }, { "eq_lowcut", 250.0f }, { "eq_mid", 2.0f },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 0.9f }, { "rev_mix", 12 } }, std, 25 },
            // Shoegaze: fuzz gordo, vibrato que "entorta" a afinacao e um hall enorme lavando tudo.
            { "40 Only Swallow", {
                { "out_level", -11.0f },
                { "drv_on", 1 }, { "drv_type", 3 }, { "drv_gain", 7.5f }, { "drv_tone", 4.0f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 7000.0f },
                { "mod_on", 1 }, { "mod_mode", 4 }, { "mod_rate", 4.5f }, { "mod_depth", 4.0f }, { "mod_mix", 100 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 520 }, { "dly_feedback", 35 }, { "dly_mix", 22 }, { "dly_tone", 4.0f }, { "dly_mod", 4.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 6.0f }, { "rev_predelay", 40 }, { "rev_mix", 40 } }, fuzzFirst, 25 },
            // Blues de Memphis: limpo gordo quase quebrando, muito medio, vibrato de mao e um hall curto.
            { "41 The Chill Is Gone", {
                { "out_level", -11.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 15.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 6.0f }, { "amp_bass", 5.0f }, { "amp_mid", 7.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.0f }, { "amp_master", 6.5f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 35.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 1.8f }, { "rev_mix", 16 } }, std, 25 },
            // ---- v27: terceiro lote (hard rock, classic rock, funk rock, alternativo, doom, groove metal, latino) ----
            // Hard rock australiano: SG na ponte direto num Marshall pouco saturado. Sem pedal.
            { "42 Highway to Shell", {
                { "out_level", -10.6f },
                { "amp_channel", 1 }, { "amp_gain", 5.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 7.0f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f }, { "cab_room", 15 },
                { "dly_on", 0 }, { "dly_mode", 1 }, { "dly_time", 300 }, { "dly_feedback", 15 }, { "dly_mix", 10 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, std, 27,
              { { "Riff", {} },
                { "Solo", { { "amp_gain", 6.5f }, { "dly_on", 1 }, { "out_level", -8.8f } } } } },
            // Les Paul no captador do braco num Marshall modificado; no solo, o wah meio aberto.
            { "43 Sweet Child O' Lime", {
                { "out_level", -6.0f },
                { "amp_channel", 2 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 7.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.5f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "wah_on", 0 }, { "wah_mode", 2 }, { "wah_pos", 6.5f }, { "wah_q", 6.0f }, { "wah_mix", 100 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 25 }, { "dly_mix", 15 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.6f }, { "rev_mix", 12 } }, std, 27,
              { { "Intro", {} },
                { "Solo", { { "wah_on", 1 }, { "amp_gain", 7.5f }, { "dly_mix", 20 }, { "out_level", -5.0f } } } } },
            // Treble booster num combo classe A no talo, delays longos para as harmonias.
            { "44 Killer Quiche", {
                { "out_level", -12.6f },
                { "od_on", 1 }, { "od_type", 4 }, { "od_drive", 6.0f }, { "od_tone", 5.0f }, { "od_level", 6.0f },
                { "amp_channel", 1 }, { "amp_gain", 6.5f }, { "amp_bass", 7.5f }, { "amp_mid", 6.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 5.5f }, { "amp_master", 7.5f },
                { "cab_model", 1 }, { "cab_lowcut", 75.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_low", 7.0f }, { "eq_lowmid", 5.0f }, { "eq_highmid", -2.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 600 }, { "dly_feedback", 30 }, { "dly_mix", 22 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.0f }, { "rev_mix", 15 } }, std, 27 },
            // Strat limpa no braco, compressor leve e um pouco de chorus.
            { "45 Under the Fridge", {
                { "out_level", -8.1f },
                { "cmp_on", 1 }, { "cmp_sustain", 3.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 50 },
                { "amp_channel", 0 }, { "amp_gain", 5.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 9000.0f }, { "cab_micpos", 25.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.6f }, { "mod_depth", 3.0f }, { "mod_mix", 25 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 14 } }, std, 27 },
            // Verso limpo e o "chunk" de distorcao no refrao.
            { "46 Crepe", {
                { "out_level", -6.9f },
                { "drv_on", 0 }, { "drv_type", 0 }, { "drv_gain", 8.0f }, { "drv_tone", 6.0f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.6f }, { "rev_mix", 16 } }, std, 27,
              { { "Verse", {} },
                { "Chorus", { { "drv_on", 1 }, { "amp_channel", 1 }, { "amp_gain", 5.5f }, { "gate_thresh", -55.0f },
                              { "rev_mix", 10 }, { "out_level", -11.7f } } } } },
            // Strat na posicao 4, dedos e quase nada de efeito: ataque e medio.
            { "47 Sultans of Swine", {
                { "out_level", -9.2f },
                { "cmp_on", 1 }, { "cmp_sustain", 3.5f }, { "cmp_attack", 15.0f }, { "cmp_blend", 50 },
                { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 4.5f }, { "amp_mid", 6.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.5f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 8500.0f }, { "cab_micpos", 25.0f },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.4f }, { "rev_mix", 12 } }, std, 27 },
            // Doom: treble booster num amp grave e cheio, 4x12 fechado.
            { "48 Iron Pan", {
                { "out_level", -7.9f }, { "gate_thresh", -55.0f },
                { "od_on", 1 }, { "od_type", 4 }, { "od_drive", 7.0f }, { "od_tone", 5.0f }, { "od_level", 5.0f },
                { "amp_channel", 2 }, { "amp_gain", 6.5f }, { "amp_bass", 7.0f }, { "amp_mid", 6.0f }, { "amp_treble", 4.5f },
                { "amp_presence", 4.5f }, { "amp_master", 7.0f },
                { "cab_model", 2 }, { "cab_lowcut", 70.0f }, { "cab_highcut", 6000.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_low", 2.0f }, { "eq_lowmid", 2.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 10 } }, std, 27 },
            // Groove metal: muito ganho, medio cavado, gate apertado.
            { "49 Cowboys from Shell", {
                { "out_level", -5.5f }, { "gate_thresh", -50.0f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 1.0f }, { "od_tone", 7.0f }, { "od_level", 6.0f },
                { "amp_channel", 2 }, { "amp_gain", 8.0f }, { "amp_bass", 6.5f }, { "amp_mid", 2.5f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 6500.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_low", 2.0f }, { "eq_mid", -3.0f }, { "eq_high", -1.0f },
                { "dly_on", 0 }, { "dly_mode", 0 }, { "dly_time", 350 }, { "dly_feedback", 25 }, { "dly_mix", 15 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 6 } }, std, 27,
              { { "Riff", {} },
                { "Solo", { { "dly_on", 1 }, { "eq_mid", 0.0f }, { "amp_mid", 4.5f }, { "out_level", -4.6f } } } } },
            // Boogie no canal de solo, braco, medio na frente: sustain macio e cantado.
            { "50 Samba Pa Tea", {
                { "out_level", -5.5f },
                { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "amp_bass", 4.5f }, { "amp_mid", 7.5f }, { "amp_treble", 5.0f },
                { "amp_presence", 4.5f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 6500.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_mid", 2.0f }, { "eq_high", -1.5f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 25 }, { "dly_mix", 14 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.2f }, { "rev_mix", 18 } }, std, 27 },
            // Fuzz rasgado e brilhante num Marshall para o riff rapido.
            { "51 Plug In Gravy", {
                { "out_level", -11.9f }, { "gate_thresh", -50.0f },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 8.0f }, { "drv_tone", 6.0f }, { "drv_level", 0.0f },
                { "amp_channel", 1 }, { "amp_gain", 5.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_highmid", 2.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, std, 27 },
            // ---- v28: pop punk e as fases do Arctic Monkeys ----
            // Pop punk californiano: humbucker unico na ponte, Marshall com boost, medio na frente.
            { "52 All the Small Strings", {
                { "out_level", -7.5f }, { "gate_thresh", -55.0f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 1.0f }, { "od_tone", 6.0f }, { "od_level", 6.0f },
                { "amp_channel", 2 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 8 } }, std, 28 },
            // Punk dos anos 90: verso contido, refrao com tudo.
            { "53 Shelf Esteem", {
                { "out_level", -8.9f }, { "gate_thresh", -55.0f },
                { "amp_channel", 1 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 8 } }, std, 28,
              { { "Verse", {} },
                { "Chorus", { { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "out_level", -7.5f } } } } },
            // Pop punk dos anos 2000: apertado e brilhante, boost na frente.
            { "54 Misery Busyness", {
                { "out_level", -8.2f }, { "gate_thresh", -52.0f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 1.5f }, { "od_tone", 6.5f }, { "od_level", 6.0f },
                { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_lowcut", 90.0f }, { "eq_highmid", 1.5f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 8 } }, std, 28 },
            // Les Paul num Mesa: grave cheio e medio um pouco cavado.
            { "55 Sugar, We're Goin' Brown", {
                { "out_level", -6.9f }, { "gate_thresh", -55.0f },
                { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "amp_bass", 6.0f }, { "amp_mid", 5.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_mid", -1.5f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, std, 28 },
            // Emo de opera rock: intro limpa e solene, a marcha pesada e o solo com delay.
            { "56 Welcome to the Black Charade", {
                { "out_level", -7.5f }, { "gate_thresh", -80.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 6.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 0 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 30 }, { "dly_mix", 18 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.5f }, { "rev_mix", 25 } }, std, 28,
              { { "Intro", {} },
                { "March", { { "amp_channel", 2 }, { "amp_gain", 7.5f }, { "gate_thresh", -55.0f }, { "rev_decay", 1.6f },
                             { "rev_mix", 12 }, { "out_level", -9.0f } } },
                { "Solo", { { "amp_channel", 2 }, { "amp_gain", 8.0f }, { "gate_thresh", -55.0f }, { "rev_decay", 1.6f },
                            { "rev_mix", 12 }, { "dly_on", 1 }, { "out_level", -6.6f } } } } },
            // Arctic Monkeys 2006: Strat na ponte num Marshall pouco saturado, brilhante e seco.
            { "57 I Bet You Look Good on the Dance Flour", {
                { "out_level", -11.3f },
                { "amp_channel", 1 }, { "amp_gain", 5.5f }, { "amp_bass", 4.0f }, { "amp_mid", 6.0f }, { "amp_treble", 7.0f },
                { "amp_presence", 6.5f }, { "amp_master", 6.5f },
                { "cab_model", 1 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 8 } }, std, 28 },
            // Arctic Monkeys 2007: intro limpa com mola e o final explodindo no fuzz.
            { "58 506", {
                { "out_level", -6.8f },
                { "drv_on", 0 }, { "drv_type", 3 }, { "drv_gain", 6.5f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 2.0f }, { "rev_mix", 22 } }, fuzzFirst, 28,
              { { "Intro", {} },
                { "Climax", { { "drv_on", 1 }, { "amp_channel", 1 }, { "amp_gain", 5.0f }, { "rev_mix", 14 },
                              { "out_level", -10.7f } } } } },
            // Arctic Monkeys 2009 (fase do deserto): fuzz escuro, mola e um eco curto.
            { "59 Frying Lightning", {
                { "out_level", -12.5f },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 6.5f }, { "drv_tone", 5.0f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 5.5f }, { "amp_bass", 6.0f }, { "amp_mid", 6.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 35.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 300 }, { "dly_feedback", 20 }, { "dly_mix", 12 },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 2.0f }, { "rev_mix", 22 } }, fuzzFirst, 28 },
            // Arctic Monkeys 2012: fuzz com oitava e o riff grande.
            { "60 R U Wine", {
                { "out_level", -10.3f }, { "gate_thresh", -52.0f },
                { "drv_on", 1 }, { "drv_type", 6 }, { "drv_gain", 7.5f }, { "drv_tone", 5.0f }, { "drv_level", 0.0f },
                { "amp_channel", 1 }, { "amp_gain", 5.0f }, { "amp_bass", 5.5f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 10 } }, fuzzFirst, 28 },
            // Arctic Monkeys 2018: limpo vintage e quente, tremolo leve e placa.
            { "61 Tranquility Bass Hotel", {
                { "out_level", -3.5f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.0f }, { "amp_treble", 5.0f },
                { "amp_presence", 4.5f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 6500.0f }, { "cab_micpos", 35.0f },
                { "mod_on", 1 }, { "mod_mode", 2 }, { "mod_rate", 4.0f }, { "mod_depth", 3.0f }, { "mod_mix", 30 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 2.2f }, { "rev_mix", 22 } }, std, 28 },
            // ---- v29: anos 80 e Men I Trust ----
            // New wave: crunch brilhante e apertado, chorus e um eco curto.
            { "62 Hungry Like the Golf", {
                { "out_level", -7.4f },
                { "cmp_on", 1 }, { "cmp_sustain", 3.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 50 },
                { "amp_channel", 9 }, { "amp_gain", 4.5f }, { "amp_bass", 4.5f }, { "amp_mid", 6.0f }, { "amp_treble", 7.0f },
                { "amp_presence", 6.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.8f }, { "mod_depth", 4.0f }, { "mod_mix", 30 },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 380 }, { "dly_feedback", 20 }, { "dly_mix", 12 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.6f }, { "rev_mix", 14 } }, std, 29 },
            // Limpo cristalino e comprimido, chorus e eco: o brilho dos anos 80 tocado com os dedos.
            { "63 Everywear", {
                { "out_level", -7.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 5.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 4.5f }, { "amp_mid", 5.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.5f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 9000.0f }, { "cab_micpos", 25.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.7f }, { "mod_depth", 3.5f }, { "mod_mix", 35 },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 330 }, { "dly_feedback", 25 }, { "dly_mix", 15 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.2f }, { "rev_mix", 20 } }, std, 29 },
            // Arpejos limpos com chorus largo e eco: o trio de reggae branco virando pop.
            { "64 Every Bread You Bake", {
                { "out_level", -7.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 3.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 50 },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 4.5f }, { "amp_mid", 5.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 9000.0f }, { "cab_micpos", 25.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.5f }, { "mod_depth", 5.0f }, { "mod_mix", 45 },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 310 }, { "dly_feedback", 25 }, { "dly_mix", 18 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.8f }, { "rev_mix", 18 } }, std, 29 },
            // Pos-punk melancolico: limpo fino, chorus fundo, eco longo e hall grande.
            { "65 Pictures of Ewe", {
                { "out_level", -6.3f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 50 },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 4.5f }, { "amp_mid", 4.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 8500.0f }, { "cab_micpos", 30.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.9f }, { "mod_depth", 6.0f }, { "mod_mix", 50 },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 450 }, { "dly_feedback", 35 }, { "dly_mix", 22 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 3.0f }, { "rev_mix", 28 } }, std, 29 },
            // Arpejo limpo com chorus e o solo distorcido que vai ate o ceu.
            { "66 Purple Drain", {
                { "out_level", -4.5f },
                { "drv_on", 0 }, { "drv_type", 0 }, { "drv_gain", 7.0f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.6f }, { "mod_depth", 4.0f }, { "mod_mix", 35 },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 450 }, { "dly_feedback", 25 }, { "dly_mix", 12 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.5f }, { "rev_mix", 22 } }, std, 29,
              { { "Verse", {} },
                { "Solo", { { "drv_on", 1 }, { "amp_channel", 12 }, { "amp_gain", 5.5f }, { "amp_bass", 3.0f }, { "cab_lowcut", 150.0f }, { "mod_on", 0 },
                            { "dly_feedback", 35 }, { "dly_mix", 22 }, { "out_level", -5.0f } } } } },
            // Men I Trust: limpo quente e redondo, agudo fechado, compressor e chorus leve; no solo, um drive suave.
            { "67 Billie Choppy", {
                { "out_level", -4.4f },
                { "od_on", 0 }, { "od_type", 2 }, { "od_drive", 3.0f }, { "od_tone", 4.5f }, { "od_level", 5.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 6.0f }, { "amp_treble", 4.5f },
                { "amp_presence", 4.0f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 5500.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_high", -2.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.7f }, { "mod_depth", 3.0f }, { "mod_mix", 30 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 14 } }, std, 29,
              { { "Groove", {} },
                { "Solo", { { "amp_channel", 4 }, { "amp_gain", 6.5f }, { "out_level", -4.4f } } } } },
            // Limpo morno com vibrato lento e leve (a "fita" que desafina), eco e placa.
            { "68 Ring of Pasta", {
                { "out_level", -5.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.5f }, { "amp_treble", 4.5f },
                { "amp_presence", 4.0f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 5500.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_high", -2.0f },
                { "mod_on", 1 }, { "mod_mode", 4 }, { "mod_rate", 0.6f }, { "mod_depth", 2.0f }, { "mod_mix", 100 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 350 }, { "dly_feedback", 25 }, { "dly_mix", 15 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 2.0f }, { "rev_mix", 20 } }, std, 29 },
            // Intro: nota sem ataque que chega deslizando (Defretter), afinacao ondulando (vibrato de fita) e eco
            // com "wow". Swell: as notas sobem do silencio (Slow Gear). Groove: o limpo seco e funkeado.
            { "69 Tea Among Shrubs", {
                { "out_level", -5.8f },
                { "cmp_on", 1 }, { "cmp_sustain", 5.0f }, { "cmp_attack", 15.0f }, { "cmp_blend", 60 },
                { "spc_on", 1 }, { "spc_mode", 1 }, { "spc_sens", 5.0f }, { "spc_attack", 6.0f }, { "spc_tone", 4.5f },
                { "spc_glide", 4.0f }, { "spc_level", 0.5f },
                { "amp_channel", 0 }, { "amp_gain", 5.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.5f }, { "amp_treble", 5.0f },
                { "amp_presence", 4.5f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 6000.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_high", -1.5f },
                { "mod_on", 1 }, { "mod_mode", 4 }, { "mod_rate", 1.2f }, { "mod_depth", 4.5f }, { "mod_mix", 100 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 30 }, { "dly_mix", 18 }, { "dly_mod", 5.0f },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.8f }, { "rev_mix", 16 } }, std, 29,
              { { "Intro", {} },
                { "Swell", { { "spc_mode", 0 }, { "spc_rise", 450.0f }, { "spc_level", 0.0f }, { "dly_mix", 24 }, { "rev_mix", 22 } } },
                { "Groove", { { "spc_on", 0 }, { "mod_mode", 0 }, { "mod_rate", 0.7f }, { "mod_depth", 2.5f }, { "mod_mix", 20 }, { "dly_on", 0 },
                              { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 10 } } } } },
            // Limpo quente com ensemble, eco analogico e hall; no final, o solo bem distorcido (fuzz tipo Big Muff).
            { "70 Steven", {
                { "out_level", -4.2f },
                { "drv_on", 0 }, { "drv_type", 3 }, { "drv_gain", 7.0f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 5.5f }, { "amp_treble", 4.5f },
                { "amp_presence", 4.0f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 5500.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_high", -2.0f },
                { "mod_on", 1 }, { "mod_mode", 7 }, { "mod_rate", 0.5f }, { "mod_depth", 4.0f }, { "mod_mix", 35 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 25 }, { "dly_mix", 12 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.4f }, { "rev_mix", 22 } }, fuzzFirst, 29,
              { { "Verse", {} },
                { "Solo", { { "drv_on", 1 }, { "drv_tone", 4.0f }, { "mod_mix", 20 }, { "dly_mix", 16 }, { "out_level", -5.0f } } } } },
            // Sonhador: chorus fundo e lento, eco longo e muito reverb.
            { "71 Plum", {
                { "out_level", -4.0f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 5.5f }, { "amp_mid", 5.0f }, { "amp_treble", 4.5f },
                { "amp_presence", 4.0f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 5500.0f }, { "cab_micpos", 35.0f },
                { "eq_on", 1 }, { "eq_high", -2.0f },
                { "mod_on", 1 }, { "mod_mode", 0 }, { "mod_rate", 0.5f }, { "mod_depth", 6.0f }, { "mod_mix", 45 },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 480 }, { "dly_feedback", 35 }, { "dly_mix", 22 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 3.5f }, { "rev_mix", 30 } }, std, 29 },
            // ---- v32: efeitos novos em destaque (sitar, reverse, shimmer, harmonist, violao, freeze, fita, Mark Lead) ----
            // Citara: o zumbido da ponte sobre um limpo seco, como na gravacao de 1966.
            { "72 Paint It Back", {
                { "out_level", -8.2f },
                { "spc_on", 1 }, { "spc_mode", 4 }, { "spc_buzz", 6.5f }, { "spc_tone", 5.5f }, { "spc_mix", 100 },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 4.5f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.2f }, { "rev_mix", 14 } }, std, 32 },
            // Psicodelia de 1967: fuzz num Marshall e a fita ao contrario.
            { "73 Are You Inexperienced", {
                { "out_level", -9.5f },
                { "drv_on", 1 }, { "drv_type", 2 }, { "drv_gain", 6.0f }, { "drv_tone", 5.5f }, { "drv_level", 0.0f },
                { "amp_channel", 1 }, { "amp_gain", 5.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 4 }, { "dly_time", 600 }, { "dly_feedback", 30 }, { "dly_mix", 40 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.8f }, { "rev_mix", 14 } }, std, 32 },
            // Sustain infinito: notas entrando sem ataque, eco pontuado e reverb que sobe uma oitava.
            { "74 With or Without Shoe", {
                { "out_level", 1.5f },
                { "spc_on", 1 }, { "spc_mode", 0 }, { "spc_sens", 5.0f }, { "spc_rise", 600.0f },
                { "amp_channel", 0 }, { "amp_gain", 4.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f }, { "amp_treble", 7.0f },
                { "amp_presence", 7.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 9500.0f }, { "cab_micpos", 25.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 450 }, { "dly_feedback", 40 }, { "dly_mix", 25 },
                { "rev_on", 1 }, { "rev_type", 4 }, { "rev_decay", 6.0f }, { "rev_shimmer", 6.0f }, { "rev_mix", 35 } }, std, 32 },
            // Guitarras gemeas em tercas: Les Paul num Plexi e o harmonizador na escala de La maior.
            { "75 The Toys Are Back in Town", {
                { "out_level", -7.4f },
                { "pit_on", 1 }, { "pit_mode", 3 }, { "pit_key", 9 }, { "pit_scale", 0 }, { "pit_interval", 0 },
                { "pit_dry", 100 }, { "pit_mix", 80 },
                { "amp_channel", 8 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.5f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 350 }, { "dly_feedback", 20 }, { "dly_mix", 12 },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 1.6f }, { "rev_mix", 12 } }, std, 32 },
            // Metal britanico galopante: harmonia em tercas em Mi menor, boost num Marshall dos anos 80.
            { "76 The Snooper", {
                { "out_level", -6.8f }, { "gate_thresh", -55.0f },
                { "pit_on", 1 }, { "pit_mode", 3 }, { "pit_key", 4 }, { "pit_scale", 1 }, { "pit_interval", 0 },
                { "pit_dry", 100 }, { "pit_mix", 80 },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 1.5f }, { "od_tone", 6.0f }, { "od_level", 6.0f },
                { "amp_channel", 9 }, { "amp_gain", 6.5f }, { "amp_bass", 5.0f }, { "amp_mid", 7.5f }, { "amp_treble", 5.0f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 380 }, { "dly_feedback", 20 }, { "dly_mix", 10 },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 1.6f }, { "rev_mix", 10 } }, std, 32 },
            // Violao de batida dos anos 90: simulador de violao, compressor e pouca sala.
            { "77 Wonderwool", {
                { "out_level", -1.8f },
                { "cmp_on", 1 }, { "cmp_sustain", 4.0f }, { "cmp_attack", 10.0f }, { "cmp_blend", 50 },
                { "spc_on", 1 }, { "spc_mode", 3 }, { "spc_body", 6.0f }, { "spc_tone", 5.5f }, { "spc_mix", 100 },
                { "amp_channel", 0 }, { "amp_gain", 3.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 10000.0f }, { "cab_micpos", 25.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 12 } }, std, 32 },
            // Violao da intro famosa (e o mesmo violao no solo): corpo cheio, brilho de corda e hall curto.
            { "78 Fish You Were Here", {
                { "out_level", -2.5f },
                { "cmp_on", 1 }, { "cmp_sustain", 3.5f }, { "cmp_attack", 10.0f }, { "cmp_blend", 50 },
                { "spc_on", 1 }, { "spc_mode", 3 }, { "spc_body", 7.0f }, { "spc_tone", 6.0f }, { "spc_mix", 100 },
                { "amp_channel", 0 }, { "amp_gain", 3.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 0 }, { "cab_lowcut", 80.0f }, { "cab_highcut", 10000.0f }, { "cab_micpos", 25.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 1.6f }, { "rev_mix", 16 } }, std, 32 },
            // Pos-rock islandes: cada nota congela e vira um colchao; shimmer por cima.
            { "79 Hoppy Pollo", {
                { "out_level", -10.5f },
                { "spc_on", 1 }, { "spc_mode", 5 }, { "spc_rise", 800.0f }, { "spc_mix", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 5.0f }, { "amp_mid", 5.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 500 }, { "dly_feedback", 35 }, { "dly_mix", 20 },
                { "rev_on", 1 }, { "rev_type", 4 }, { "rev_decay", 7.0f }, { "rev_shimmer", 5.0f }, { "rev_mix", 40 } }, std, 32 },
            // Rockabilly: Gretsch num tweed quase quebrando e o slapback de fita.
            { "80 Rock This Gown", {
                { "out_level", -9.8f },
                { "amp_channel", 4 }, { "amp_gain", 5.0f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 3 }, { "dly_time", 110 }, { "dly_feedback", 15 }, { "dly_mix", 28 },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 1.4f }, { "rev_mix", 14 } }, std, 32 },
            // Thrash de 1986: Mark Lead com boost, gate apertado; no solo, mais ganho e delay.
            { "81 Master of Muppets", {
                { "out_level", -7.3f }, { "gate_thresh", -50.0f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 1.0f }, { "od_tone", 6.0f }, { "od_level", 6.0f },
                { "amp_channel", 12 }, { "amp_gain", 7.0f }, { "amp_bass", 4.0f }, { "amp_mid", 5.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 0 }, { "dly_mode", 0 }, { "dly_time", 400 }, { "dly_feedback", 25 }, { "dly_mix", 15 },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 6 } }, std, 32,
              { { "Riff", {} },
                { "Solo", { { "amp_gain", 8.0f }, { "dly_on", 1 }, { "out_level", -5.5f } } } } },
            // ---- v33: Whammy, Ring Mod e Ducking em destaque ----
            // Rap metal: JCM800 com medios, Whammy pronto para o pedal de expressao (MIDI learn no Pedal);
            // a cena Solo deixa o pedal no fim (uma oitava acima) e liga o delay.
            { "82 Killing in the Mane", {
                { "out_level", -8.1f }, { "gate_thresh", -55.0f },
                { "pit_on", 1 }, { "pit_mode", 4 }, { "pit_bend", 0 }, { "pit_bendto", 12 }, { "pit_mix", 100 },
                { "amp_channel", 9 }, { "amp_gain", 6.0f }, { "amp_bass", 5.0f }, { "amp_mid", 7.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 0 }, { "dly_mode", 0 }, { "dly_time", 320 }, { "dly_feedback", 20 }, { "dly_mix", 14 }, { "dly_duck", 5.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 6 } }, std, 33,
              { { "Riff", {} },
                { "Solo", { { "pit_bend", 100 }, { "dly_on", 1 }, { "out_level", -4.1f } } } } },
            // Garage rock: Whammy uma oitava abaixo (o riff que parece baixo) num Big Muff e num Twin limpo.
            // No refrao, a guitarra na altura normal.
            { "83 Seven Nation Armchair", {
                { "out_level", -3.2f },
                { "pit_on", 1 }, { "pit_mode", 4 }, { "pit_bend", 100 }, { "pit_bendto", -12 }, { "pit_mix", 100 },
                { "drv_on", 1 }, { "drv_type", 3 }, { "drv_gain", 6.5f }, { "drv_tone", 5.0f }, { "drv_level", 0.0f },
                { "amp_channel", 5 }, { "amp_gain", 4.5f }, { "amp_bass", 5.5f }, { "amp_mid", 6.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 70.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 8 } }, std, 33,
              { { "Riff", {} },
                { "Chorus", { { "pit_on", 0 }, { "out_level", -3.0f } } } } },
            // Rock espacial: fuzz que corta (gated) e, depois dele, o Whammy somando uma oitava acima.
            { "84 Supermassive Black Mole", {
                { "out_level", -8.5f }, { "gate_thresh", -55.0f },
                { "drv_on", 1 }, { "drv_type", 7 }, { "drv_gain", 7.0f }, { "drv_tone", 6.0f }, { "drv_level", 0.0f },
                { "pit_on", 1 }, { "pit_mode", 4 }, { "pit_bend", 100 }, { "pit_bendto", 12 }, { "pit_mix", 50 },
                { "amp_channel", 1 }, { "amp_gain", 4.5f }, { "amp_bass", 5.0f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.9f }, { "rev_mix", 8 } }, pitchAfterDrive, 33 },
            // Groove metal: high-gain sem medios e gate apertado; no solo, o Whammy grita uma oitava acima.
            { "85 Wok", {
                { "out_level", -7.2f }, { "gate_thresh", -50.0f },
                { "pit_on", 1 }, { "pit_mode", 4 }, { "pit_bend", 0 }, { "pit_bendto", 12 }, { "pit_mix", 100 },
                { "amp_channel", 13 }, { "amp_gain", 7.0f }, { "amp_bass", 4.5f }, { "amp_mid", 3.5f }, { "amp_treble", 6.5f },
                { "amp_presence", 6.0f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 110.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 0 }, { "dly_mode", 0 }, { "dly_time", 380 }, { "dly_feedback", 25 }, { "dly_mix", 14 }, { "dly_duck", 6.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 0.8f }, { "rev_mix", 6 } }, std, 33,
              { { "Riff", {} },
                { "Solo", { { "pit_bend", 100 }, { "dly_on", 1 }, { "out_level", -3.6f } } } } },
            // Country: Tele limpa, compressor, slapback e mola; o Pedal (com MIDI learn) sobe o acorde um tom,
            // como as dobras de uma pedal steel.
            { "86 Armadillo by Morning", {
                { "out_level", -6.6f },
                { "pit_on", 1 }, { "pit_mode", 4 }, { "pit_bend", 0 }, { "pit_bendto", 2 }, { "pit_mix", 100 },
                { "cmp_on", 1 }, { "cmp_sustain", 5.0f }, { "cmp_attack", 8.0f }, { "cmp_blend", 60 },
                { "amp_channel", 0 }, { "amp_gain", 4.0f }, { "amp_bass", 4.5f }, { "amp_mid", 5.5f }, { "amp_treble", 7.0f },
                { "amp_presence", 6.5f }, { "amp_master", 5.5f },
                { "cab_model", 1 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 9500.0f }, { "cab_micpos", 25.0f },
                { "dly_on", 1 }, { "dly_mode", 3 }, { "dly_time", 120 }, { "dly_feedback", 10 }, { "dly_mix", 20 },
                { "rev_on", 1 }, { "rev_type", 3 }, { "rev_decay", 1.5f }, { "rev_mix", 14 } }, std, 33 },
            // Doom de 1970: treble booster num Plexi; no solo, o ring modulator seguindo a nota (portadora 2x).
            { "87 Pearanoid", {
                { "out_level", -7.0f },
                { "spc_on", 0 }, { "spc_mode", 6 }, { "spc_carrier", 1 }, { "spc_ratio", 2.0f }, { "spc_tone", 5.0f }, { "spc_mix", 50 },
                { "od_on", 1 }, { "od_type", 4 }, { "od_drive", 5.0f }, { "od_tone", 4.5f }, { "od_level", 3.0f },
                { "amp_channel", 8 }, { "amp_gain", 7.0f }, { "amp_bass", 7.5f }, { "amp_mid", 6.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 4.5f }, { "amp_master", 6.5f },
                // o treble booster corta muito grave: o amp e o EQ devolvem o peso do riff
                { "eq_on", 1 }, { "eq_low", 6.0f }, { "eq_lowmid", 2.5f },
                { "cab_model", 2 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 8 } }, std, 33,
              { { "Riff", {} },
                { "Solo", { { "spc_on", 1 }, { "out_level", -3.8f } } } } },
            // Sinos: o ring mod com portadora fixa transforma o arpejo em badaladas (cena Bells, limpo e hall);
            // depois o crunch classico de SG num Plexi.
            { "88 Shells Bells", {
                { "out_level", -5.1f },
                { "spc_on", 1 }, { "spc_mode", 6 }, { "spc_carrier", 0 }, { "spc_freq", 880.0f }, { "spc_tone", 6.0f }, { "spc_mix", 70 },
                { "amp_channel", 0 }, { "amp_gain", 3.5f }, { "amp_bass", 5.0f }, { "amp_mid", 5.5f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 130.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 3.5f }, { "rev_mix", 30 } }, std, 33,
              { { "Bells", {} },
                { "Riff", { { "spc_on", 0 }, { "out_level", -7.8f }, { "cab_lowcut", 90.0f }, { "amp_channel", 8 }, { "amp_gain", 5.0f }, { "amp_bass", 4.5f }, { "amp_mid", 6.5f },
                            { "amp_treble", 6.5f }, { "amp_presence", 6.0f }, { "rev_type", 0 }, { "rev_decay", 1.0f }, { "rev_mix", 8 } } } } },
            // Blues moderno: Strat no braco, um overdrive transparente (tipo Klon) de leve num amp "boutique",
            // medio-agudo contido para ficar quente, e um eco que se abaixa enquanto voce toca e aparece nas pausas (Ducking).
            { "89 Slow Dancing in a Burning Broom", {
                { "out_level", -6.4f },
                { "od_on", 1 }, { "od_type", 1 }, { "od_drive", 3.0f }, { "od_tone", 4.5f }, { "od_level", 3.0f },
                { "amp_channel", 11 }, { "amp_gain", 4.0f }, { "amp_bass", 6.0f }, { "amp_mid", 5.0f }, { "amp_treble", 5.5f },
                { "amp_presence", 5.0f }, { "amp_master", 6.0f },
                { "cab_model", 1 }, { "cab_lowcut", 85.0f }, { "cab_highcut", 8000.0f }, { "cab_micpos", 30.0f },
                { "eq_on", 1 }, { "eq_highmid", -3.5f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 420 }, { "dly_feedback", 25 }, { "dly_mix", 25 }, { "dly_duck", 6.0f },
                { "rev_on", 1 }, { "rev_type", 2 }, { "rev_decay", 2.0f }, { "rev_mix", 16 } }, std, 33 },
            // Lead virtuoso: muito sustain, delay longo com Ducking (as notas ficam limpas, o eco enche as pausas) e hall.
            { "90 For the Love of Cod", {
                { "out_level", -6.6f }, { "gate_thresh", -58.0f },
                { "amp_channel", 2 }, { "amp_gain", 7.0f }, { "amp_bass", 4.5f }, { "amp_mid", 6.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 100.0f }, { "cab_highcut", 7500.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 0 }, { "dly_time", 460 }, { "dly_feedback", 35 }, { "dly_mix", 30 }, { "dly_duck", 7.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 3.0f }, { "rev_mix", 22 } }, std, 33 },
            // Blues-rock de Les Paul: overdrive num Marshall com medios, delay com Ducking e hall.
            { "91 Still Got the Brews", {
                { "out_level", -7.2f },
                { "od_on", 1 }, { "od_type", 0 }, { "od_drive", 4.0f }, { "od_tone", 5.5f }, { "od_level", 5.0f },
                { "amp_channel", 8 }, { "amp_gain", 7.0f }, { "amp_bass", 4.5f }, { "amp_mid", 7.0f }, { "amp_treble", 6.0f },
                { "amp_presence", 5.5f }, { "amp_master", 6.0f },
                { "cab_model", 2 }, { "cab_lowcut", 90.0f }, { "cab_highcut", 7000.0f }, { "cab_micpos", 30.0f },
                { "dly_on", 1 }, { "dly_mode", 1 }, { "dly_time", 480 }, { "dly_feedback", 30 }, { "dly_mix", 25 }, { "dly_duck", 6.0f },
                { "rev_on", 1 }, { "rev_type", 1 }, { "rev_decay", 2.5f }, { "rev_mix", 20 } }, std, 33 },
        };
    }
}

juce::StringArray PresetManager::unknownFactoryParamIds() const
{
    juce::StringArray bad;
    for (const auto& fp : factoryPresets())
    {
        auto checkAll = [&] (const std::vector<std::pair<const char*, float>>& values)
        {
            for (const auto& [id, value] : values)
                if (processor.apvts.getParameter (id) == nullptr) bad.addIfNotAlreadyThere (juce::String (fp.name) + ": " + id);
        };
        checkAll (fp.values);
        for (const auto& sc : fp.scenes) checkAll (sc.second);
        // a cena 1 e o proprio preset: as outras cenas nascem dela, entao ajustes nela vazariam para todas
        if (! fp.scenes.empty() && ! fp.scenes.front().second.empty())
            bad.add (juce::String (fp.name) + ": scene 1 must be empty (put its settings in the preset itself)");
    }
    // captadores: preset e cena que existem, texto valido
    const auto all = factoryPresets();
    for (const auto& pk : factoryPickups())
    {
        const FactoryPreset* found = nullptr;
        for (const auto& fp : all) if (juce::String (fp.name) == pk.preset) found = &fp;
        if (found == nullptr) { bad.add (juce::String ("pickup of a missing preset: ") + pk.preset); continue; }
        if (Pickup::parse (pk.pickup).toString() != pk.pickup) bad.add (juce::String (pk.preset) + ": pickup " + pk.pickup);
        for (const auto& [sceneName, pickup] : pk.scenes)
        {
            bool sceneFound = false;
            for (const auto& sc : found->scenes) sceneFound |= juce::String (sc.first) == sceneName;
            if (! sceneFound) bad.add (juce::String (pk.preset) + ": pickup of a missing scene " + sceneName);
            if (Pickup::parse (pickup).toString() != pickup) bad.add (juce::String (pk.preset) + ": pickup " + pickup);
        }
    }
    return bad;
}

void PresetManager::restoreFactoryPresets (bool onlyOutdated, bool recreateDeleted)
{
    getFolder().createDirectory();
    auto previous = processor.createStateXml();

    // Versao de fabrica ja instalada = maior factoryVersion entre os arquivos existentes
    int installed = 0;
    for (const auto& f : getPresetFiles())
        if (auto x = juce::XmlDocument::parse (f))
            installed = juce::jmax (installed, x->getIntAttribute ("factoryVersion", 0));

    for (const auto& fp : factoryPresets())
    {
        const auto file = getFolder().getChildFile (juce::String (fp.name) + extension);
        if (onlyOutdated && ! file.existsAsFile())
        {
            // Renomeado? Se o arquivo com o nome antigo e de fabrica, vai para a Lixeira e o novo e criado.
            // Se o usuario salvou por cima do nome antigo, o dele fica e o de fabrica e criado ao lado.
            juce::File legacy;
            for (const auto& [oldName, newName] : kRenamed)
                if (juce::String (newName) == fp.name)
                    legacy = getFolder().getChildFile (juce::String (oldName) + extension);

            if (legacy.existsAsFile())
            {
                auto old = juce::XmlDocument::parse (legacy);
                if (old != nullptr && old->hasAttribute ("factoryVersion"))
                    legacy.moveToTrash();
            }
            else if (fp.since <= installed && ! recreateDeleted)
            {
                continue;  // ja existia na versao instalada e nao esta mais la: o usuario excluiu
            }
        }
        else if (onlyOutdated)
        {
            auto old = juce::XmlDocument::parse (file);
            if (old == nullptr || ! old->hasAttribute ("factoryVersion")) continue;  // salvo pelo usuario
            if (old->getIntAttribute ("factoryVersion") >= kFactoryVersion) continue;
        }

        for (auto* param : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                ranged->setValueNotifyingHost (ranged->getDefaultValue());

        for (const auto& [id, value] : fp.values)
            if (auto* param = processor.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (value));

        processor.setOrder (fp.order);
        processor.resetScenes();
        for (size_t i = 0; i < fp.scenes.size(); ++i)
        {
            processor.selectScene (0);
            processor.selectScene ((int) i);   // nasce como copia da cena 1
            for (const auto& [id, value] : fp.scenes[i].second)
                if (auto* param = processor.apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (value));
            processor.setSceneName ((int) i, fp.scenes[i].first);
        }
        processor.selectScene (0);
        processor.setPresetPickup ({});   // nao herda o do preset aberto
        for (const auto& pk : factoryPickups())
            if (juce::String (pk.preset) == fp.name)
            {
                processor.setPresetPickup (pk.pickup);
                for (const auto& [sceneName, pickup] : pk.scenes)
                    for (int i = 0; i < GuitarProcessor::kNumScenes; ++i)
                        if (processor.isSceneUsed (i) && processor.getSceneName (i) == sceneName)
                            processor.setScenePickup (i, pickup);
            }
        processor.apvts.state.setProperty (ids::cabIrPath, juce::String(), nullptr);
        processor.apvts.state.setProperty (ids::ampCapturePath, juce::String(), nullptr);
        processor.apvts.state.removeProperty (ids::matchCurve, nullptr);   // nao herda a curva do preset aberto
        processor.apvts.state.removeProperty (ids::matchInfo, nullptr);

        auto xml = processor.createStateXml();
        xml->setAttribute ("presetName", fp.name);
        xml->setAttribute ("factoryVersion", kFactoryVersion);
        xml->writeTo (file);
    }

    if (previous != nullptr)
        processor.restoreStateXml (*previous);
}

void PresetManager::ensureFactoryPresets()
{
    restoreFactoryPresets (! getPresetFiles().isEmpty());
}

} // namespace timbre
