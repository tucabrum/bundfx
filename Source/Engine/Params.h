#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace timbre
{
/** Os blocos reordenaveis da cadeia. Novos blocos entram sempre no fim (os numeros ficam salvos em presets). */
// A ordem da cadeia e guardada com 4 bits por bloco num inteiro de 64 bits: cabem 16 blocos (special e o ultimo).
enum class ModuleId { drive = 0, amp, cab, delay, reverb, mod, comp, eq, pitch, wah, od, delay2, mod2, eq2, match, special, count };

constexpr int kNumModules = (int) ModuleId::count;

/** Delay 2, Mod 2 e EQ 2 sao segundas copias: mesmo efeito, parametros proprios (dly2_*, mod2_*, eq2_*). */
inline ModuleId baseModule (ModuleId m)
{
    switch (m)
    {
        case ModuleId::delay2: return ModuleId::delay;
        case ModuleId::mod2:   return ModuleId::mod;
        case ModuleId::eq2:    return ModuleId::eq;
        default: break;
    }
    return m;
}

inline juce::String moduleName (ModuleId m)
{
    switch (m)
    {
        case ModuleId::drive:  return "Distortion";
        case ModuleId::od:     return "Overdrive";
        case ModuleId::amp:    return "Amp";
        case ModuleId::cab:    return "Cab";
        case ModuleId::delay:  return "Delay";
        case ModuleId::reverb: return "Reverb";
        case ModuleId::mod:    return "Mod";
        case ModuleId::comp:   return "Comp";
        case ModuleId::eq:     return "EQ";
        case ModuleId::pitch:  return "Pitch";
        case ModuleId::wah:    return "Wah";
        case ModuleId::delay2: return "Delay 2";
        case ModuleId::mod2:   return "Mod 2";
        case ModuleId::eq2:    return "EQ 2";
        case ModuleId::match:  return "Match";
        case ModuleId::special: return "Special";
        default: break;
    }
    return {};
}

inline juce::String modulePrefix (ModuleId m)
{
    switch (m)
    {
        case ModuleId::drive:  return "drv";
        case ModuleId::od:     return "od";
        case ModuleId::amp:    return "amp";
        case ModuleId::cab:    return "cab";
        case ModuleId::delay:  return "dly";
        case ModuleId::reverb: return "rev";
        case ModuleId::mod:    return "mod";
        case ModuleId::comp:   return "cmp";
        case ModuleId::eq:     return "eq";
        case ModuleId::pitch:  return "pit";
        case ModuleId::wah:    return "wah";
        case ModuleId::delay2: return "dly2";
        case ModuleId::mod2:   return "mod2";
        case ModuleId::eq2:    return "eq2";
        case ModuleId::match:  return "match";
        case ModuleId::special: return "spc";
        default: break;
    }
    return {};
}

inline juce::String bypassParamId (ModuleId m) { return modulePrefix (m) + "_on"; }

/** O parametro de um bloco a partir do ID do bloco original: paramFor (delay2, "dly_time") = "dly2_time". */
inline juce::String paramFor (ModuleId m, const juce::String& baseId)
{
    if (baseModule (m) == m) return baseId;
    return modulePrefix (m) + baseId.fromFirstOccurrenceOf ("_", true, false);
}

namespace ids
{
    // Entrada / saida
    inline const juce::String inChannel   { "in_channel" };
    inline const juce::String inGain      { "in_gain" };
    inline const juce::String gateOn      { "gate_on" };
    inline const juce::String gateThresh  { "gate_thresh" };
    inline const juce::String gateRelease { "gate_release" };
    inline const juce::String outLevel    { "out_level" };

    // Drive
    inline const juce::String drvOn    { "drv_on" };
    inline const juce::String drvMode  { "drv_mode" };   // so em presets antigos (migrado para od_* / drv_type)
    inline const juce::String drvType  { "drv_type" };
    inline const juce::String drvBass  { "drv_bass" };
    inline const juce::String drvMid   { "drv_mid" };
    inline const juce::String drvTreble { "drv_treble" };
    inline const juce::String drvStarve { "drv_starve" };
    inline const juce::String odOn     { "od_on" };
    inline const juce::String odType   { "od_type" };
    inline const juce::String odDrive  { "od_drive" };
    inline const juce::String odTone   { "od_tone" };
    inline const juce::String odLevel  { "od_level" };
    inline const juce::String drvGain  { "drv_gain" };
    inline const juce::String drvTone  { "drv_tone" };
    inline const juce::String drvLevel { "drv_level" };

    // Amp
    inline const juce::String ampOn       { "amp_on" };
    inline const juce::String ampChannel  { "amp_channel" };
    inline const juce::String ampGain     { "amp_gain" };
    inline const juce::String ampBass     { "amp_bass" };
    inline const juce::String ampMid      { "amp_mid" };
    inline const juce::String ampTreble   { "amp_treble" };
    inline const juce::String ampPresence { "amp_presence" };
    inline const juce::String ampMaster   { "amp_master" };

    // Gabinete
    inline const juce::String cabOn      { "cab_on" };
    inline const juce::String cabModel   { "cab_model" };
    inline const juce::String cabLowCut  { "cab_lowcut" };
    inline const juce::String cabHighCut { "cab_highcut" };
    inline const juce::String cabMix     { "cab_mix" };
    inline const juce::String cabLevel   { "cab_level" };
    inline const juce::String cabMicPos    { "cab_micpos" };
    inline const juce::String cabMicDist   { "cab_micdist" };
    inline const juce::String cabMicType   { "cab_mictype" };
    inline const juce::String cabMic2On    { "cab_mic2on" };
    inline const juce::String cabMic2Pos   { "cab_mic2pos" };
    inline const juce::String cabMic2Dist  { "cab_mic2dist" };
    inline const juce::String cabMic2Type  { "cab_mic2type" };
    inline const juce::String cabMic2Level { "cab_mic2level" };
    inline const juce::String cabRoom      { "cab_room" };
    inline const juce::String cabRoomSize  { "cab_roomsize" };

    // Delay
    inline const juce::String dlyOn       { "dly_on" };
    inline const juce::String dlyMode     { "dly_mode" };
    inline const juce::String dlyTime     { "dly_time" };
    inline const juce::String dlyFeedback { "dly_feedback" };
    inline const juce::String dlyMix      { "dly_mix" };
    inline const juce::String dlyTone     { "dly_tone" };
    inline const juce::String dlyMod      { "dly_mod" };

    // Reverb
    inline const juce::String revOn       { "rev_on" };
    inline const juce::String revType     { "rev_type" };
    inline const juce::String revDecay    { "rev_decay" };
    inline const juce::String revPreDelay { "rev_predelay" };
    inline const juce::String revSize     { "rev_size" };
    inline const juce::String revTone     { "rev_tone" };
    inline const juce::String revMix      { "rev_mix" };

    // Modulacao
    inline const juce::String modOn      { "mod_on" };
    inline const juce::String modMode    { "mod_mode" };
    inline const juce::String modRate    { "mod_rate" };
    inline const juce::String modDepth   { "mod_depth" };
    inline const juce::String modMix     { "mod_mix" };
    inline const juce::String modTexture { "mod_texture" };
    inline const juce::String modPattern { "mod_pattern" };

    // Compressor
    inline const juce::String cmpOn      { "cmp_on" };
    inline const juce::String cmpSustain { "cmp_sustain" };
    inline const juce::String cmpAttack  { "cmp_attack" };
    inline const juce::String cmpBlend   { "cmp_blend" };
    inline const juce::String cmpLevel   { "cmp_level" };

    // EQ
    inline const juce::String eqOn      { "eq_on" };
    inline const juce::String eqLow     { "eq_low" };
    inline const juce::String eqLowMid  { "eq_lowmid" };
    inline const juce::String eqMid     { "eq_mid" };
    inline const juce::String eqHighMid { "eq_highmid" };
    inline const juce::String eqHigh    { "eq_high" };
    inline const juce::String eqLowCut  { "eq_lowcut" };
    inline const juce::String eqHighCut { "eq_highcut" };
    inline const juce::String eqLevel   { "eq_level" };

    // Pitch
    inline const juce::String pitOn     { "pit_on" };
    inline const juce::String pitMode   { "pit_mode" };
    inline const juce::String pitEngine { "pit_engine" };
    inline const juce::String pitSemis  { "pit_semis" };
    inline const juce::String pitCents  { "pit_cents" };
    inline const juce::String pitSub    { "pit_sub" };
    inline const juce::String pitUp     { "pit_up" };
    inline const juce::String pitDry    { "pit_dry" };
    inline const juce::String pitMix    { "pit_mix" };

    // Wah
    inline const juce::String wahOn    { "wah_on" };
    inline const juce::String wahMode  { "wah_mode" };
    inline const juce::String wahPos   { "wah_pos" };
    inline const juce::String wahSens  { "wah_sens" };
    inline const juce::String wahRate  { "wah_rate" };
    inline const juce::String wahQ     { "wah_q" };
    inline const juce::String wahMix   { "wah_mix" };

    // Match (tone match com uma referencia)
    inline const juce::String matchOn     { "match_on" };
    inline const juce::String matchAmount { "match_amount" };
    inline const juce::String matchLevel  { "match_level" };

    // Special (Slow Gear, Defretter, Lo-fi / Tape, Acoustic, Sitar, Freeze)
    inline const juce::String spcOn      { "spc_on" };
    inline const juce::String spcMode    { "spc_mode" };
    inline const juce::String spcSens    { "spc_sens" };
    inline const juce::String spcRise    { "spc_rise" };
    inline const juce::String spcAttack  { "spc_attack" };
    inline const juce::String spcTone    { "spc_tone" };
    inline const juce::String spcGlide   { "spc_glide" };
    inline const juce::String spcWow     { "spc_wow" };
    inline const juce::String spcFlutter { "spc_flutter" };
    inline const juce::String spcAge     { "spc_age" };
    inline const juce::String spcNoise   { "spc_noise" };
    inline const juce::String spcMix     { "spc_mix" };
    inline const juce::String spcLevel   { "spc_level" };
    inline const juce::String spcBody    { "spc_body" };
    inline const juce::String spcBuzz    { "spc_buzz" };

    // Shimmer (Reverb) e Harmonist (Pitch)
    inline const juce::String revShimmer  { "rev_shimmer" };
    inline const juce::String pitKey      { "pit_key" };
    inline const juce::String pitScale    { "pit_scale" };
    inline const juce::String pitInterval { "pit_interval" };

    // Whammy (Pitch), Ducking (Delay e Delay 2) e Ring Mod (Special)
    inline const juce::String pitBend     { "pit_bend" };
    inline const juce::String pitBendTo   { "pit_bendto" };
    inline const juce::String dlyDuck     { "dly_duck" };
    inline const juce::String spcFreq     { "spc_freq" };
    inline const juce::String spcCarrier  { "spc_carrier" };
    inline const juce::String spcRatio    { "spc_ratio" };

    // Propriedades de estado (nao sao parametros)
    inline const juce::Identifier chainOrder { "chainOrder" };          // formato antigo (ate 8 blocos, 3 bits cada)
    inline const juce::Identifier chainOrderList { "chainOrderList" };  // formato atual: "pit,cmp,wah,drv,..." 
    inline const juce::Identifier cabIrPath  { "cabIrPath" };
    inline const juce::Identifier ampCapturePath { "ampCapturePath" };
    inline const juce::Identifier matchCurve { "matchCurve" };   // 53 valores em dB (1/6 de oitava, 40 Hz-16 kHz)
    inline const juce::Identifier matchInfo  { "matchInfo" };    // "referencia.wav|DI.wav" (para mostrar no painel)
    inline const juce::Identifier pickup     { "pickup" };       // captador recomendado (Pickup.h); tambem em cada SCENE
}

inline const juce::StringArray& cabModelNames()
{
    static const juce::StringArray names { "1x12 Open", "2x12 Vintage", "4x12 Closed", "User IR" };
    return names;
}

/** Nome do bloco pelo prefixo do ID ("amp_gain" -> "Amp"); vazio para entrada/saida. */
inline juce::String blockNameForParamId (const juce::String& id)
{
    static const std::pair<const char*, const char*> blocks[] = {
        { "pit", "Pitch" }, { "cmp", "Comp" }, { "wah", "Wah" }, { "od", "Overdrive" }, { "drv", "Distortion" }, { "amp", "Amp" }, { "cab", "Cab" },
        { "eq", "EQ" }, { "mod", "Mod" }, { "dly", "Delay" }, { "rev", "Reverb" },
        { "dly2", "Delay 2" }, { "mod2", "Mod 2" }, { "eq2", "EQ 2" }, { "match", "Match" }, { "spc", "Special" } };
    const auto prefix = id.upToFirstOccurrenceOf ("_", false, false);
    for (const auto& [pre, name] : blocks)
        if (prefix == pre) return name;
    return {};
}

/** Nome curto para o rotulo do knob: "Amp Gain" -> "Gain" (o painel ja diz de qual bloco e). */
inline juce::String shortParamName (const juce::RangedAudioParameter& p)
{
    const auto full = p.getName (64);
    const auto block = blockNameForParamId (p.getParameterID());
    return block.isNotEmpty() && full.startsWith (block + " ") ? full.substring (block.length() + 1) : full;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto knob = [] (float) { return NormalisableRange<float> (0.0f, 10.0f, 0.01f); };
    auto pct  = NormalisableRange<float> (0.0f, 100.0f, 0.1f);

    // Na DAW a lista de automacao nao tem contexto: o nome leva o bloco na frente ("Amp Gain").
    // Os IDs nao mudam, entao presets e projetos antigos continuam valendo.
    auto fullName = [] (const String& id, const String& name)
    {
        const auto block = blockNameForParamId (id);
        return block.isEmpty() || name.startsWith (block) ? name : block + " " + name;
    };
    auto addFloat = [&p, fullName] (const String& id, const String& name, NormalisableRange<float> range, float def, const String& label)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, fullName (id, name), range, def,
                                                            AudioParameterFloatAttributes().withLabel (label)));
    };
    auto addBool = [&p, fullName] (const String& id, const String& name, bool def)
    {
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, fullName (id, name), def));
    };
    auto addChoice = [&p, fullName] (const String& id, const String& name, const StringArray& choices, int def)
    {
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, fullName (id, name), choices, def));
    };
    auto skewed = [] (float lo, float hi, float centre, float step)
    {
        NormalisableRange<float> r (lo, hi, step);
        r.setSkewForCentre (centre);
        return r;
    };

    // Entrada / saida
    addChoice (ids::inChannel, "Input channel", { "Left", "Right", "Sum L+R" }, 0);
    addFloat (ids::inGain, "Input gain", { -24.0f, 24.0f, 0.1f }, 0.0f, "dB");
    addBool  (ids::gateOn, "Noise gate", true);
    addFloat (ids::gateThresh, "Gate threshold", { -90.0f, -20.0f, 0.1f }, -62.0f, "dB");
    addFloat (ids::gateRelease, "Gate release", skewed (5.0f, 500.0f, 80.0f, 1.0f), 80.0f, "ms");
    addFloat (ids::outLevel, "Output level", { -60.0f, 12.0f, 0.1f }, -6.0f, "dB");

    // Overdrive
    addBool   (ids::odOn, "Overdrive on", false);
    addChoice (ids::odType, "Type", { "Mid-hump", "Transparent", "Blues", "Clean boost", "Treble booster" }, 0);
    addFloat  (ids::odDrive, "Drive", knob (5), 3.0f, "");
    addFloat  (ids::odTone, "Tone", knob (5), 5.5f, "");
    addFloat  (ids::odLevel, "Level", { -24.0f, 12.0f, 0.1f }, 0.0f, "dB");

    // Distortion (o antigo bloco Drive: os ids drv_* continuam, para os presets e mapas MIDI antigos)
    addBool   (ids::drvOn, "Distortion on", false);
    addChoice (ids::drvType, "Type", { "Classic", "Metal", "Fuzz", "Big Muff", "Swedish chainsaw",
                                       "Modern high-gain", "Octave fuzz", "Gated fuzz" }, 0);
    addFloat  (ids::drvGain, "Gain", knob (5), 5.0f, "");
    addFloat  (ids::drvTone, "Tone", knob (5), 5.5f, "");
    addFloat  (ids::drvLevel, "Level", { -24.0f, 12.0f, 0.1f }, 0.0f, "dB");
    addFloat  (ids::drvBass, "Bass", knob (5), 5.0f, "");
    addFloat  (ids::drvMid, "Mid", knob (5), 5.0f, "");
    addFloat  (ids::drvTreble, "Treble", knob (5), 5.0f, "");
    addFloat  (ids::drvStarve, "Starve", knob (5), 4.0f, "");

    // Amp
    addBool   (ids::ampOn, "Amp on", true);
    addChoice (ids::ampChannel, "Channel", { "Clean", "Crunch", "Lead", "Capture (NAM)", "Tweed", "US Clean", "Jazz Solid",
                                               "Top Boost", "Plexi", "Brit 800", "Fat Brit", "Smooth OD", "Mark Lead", "Modern Hi-Gain" }, 1);
    addFloat  (ids::ampGain, "Gain", knob (5), 5.0f, "");
    addFloat  (ids::ampBass, "Bass", knob (5), 5.0f, "");
    addFloat  (ids::ampMid, "Mid", knob (5), 5.5f, "");
    addFloat  (ids::ampTreble, "Treble", knob (5), 5.5f, "");
    addFloat  (ids::ampPresence, "Presence", knob (5), 5.0f, "");
    addFloat  (ids::ampMaster, "Master", knob (5), 5.0f, "");

    // Gabinete
    addBool   (ids::cabOn, "Cab on", true);
    addChoice (ids::cabModel, "Model", cabModelNames(), 2);
    addFloat  (ids::cabLowCut, "Low cut", skewed (20.0f, 400.0f, 80.0f, 1.0f), 70.0f, "Hz");
    addFloat  (ids::cabHighCut, "High cut", skewed (2000.0f, 20000.0f, 7000.0f, 10.0f), 9000.0f, "Hz");
    addFloat  (ids::cabMix, "Mix", pct, 100.0f, "%");
    addFloat  (ids::cabLevel, "Level", { -24.0f, 12.0f, 0.1f }, 0.0f, "dB");
    // Sala: microfones e ambiente (os padroes reproduzem o gabinete original)
    const StringArray micTypes { "Dynamic", "Condenser", "Ribbon" };
    addFloat  (ids::cabMicPos, "Mic position", pct, 30.0f, "%");
    addFloat  (ids::cabMicDist, "Mic distance", skewed (0.0f, 30.0f, 6.0f, 0.1f), 2.5f, "cm");
    addChoice (ids::cabMicType, "Mic type", micTypes, 0);
    addBool   (ids::cabMic2On, "Mic 2", false);
    addFloat  (ids::cabMic2Pos, "Mic 2 position", pct, 70.0f, "%");
    addFloat  (ids::cabMic2Dist, "Mic 2 distance", skewed (0.0f, 30.0f, 6.0f, 0.1f), 8.0f, "cm");
    addChoice (ids::cabMic2Type, "Mic 2 type", micTypes, 2);
    addFloat  (ids::cabMic2Level, "Mic 2 level", { -24.0f, 6.0f, 0.1f }, -3.0f, "dB");
    addFloat  (ids::cabRoom, "Room", pct, 0.0f, "%");
    addChoice (ids::cabRoomSize, "Room size", { "Small", "Medium", "Large" }, 1);

    // Delay (e o Delay 2: um slapback curto por padrao, para somar com um delay longo)
    auto addDelay = [&] (ModuleId m, float time, float feedback, float mix)
    {
        auto id = [m] (const String& base) { return paramFor (m, base); };
        addBool   (id (ids::dlyOn), moduleName (m) + " on", false);
        addChoice (id (ids::dlyMode), "Mode", { "Digital", "Analog", "Ping-Pong", "Tape", "Reverse" }, 1);
        addFloat  (id (ids::dlyTime), "Time", skewed (20.0f, 2000.0f, 400.0f, 1.0f), time, "ms");
        addFloat  (id (ids::dlyFeedback), "Feedback", { 0.0f, 95.0f, 0.1f }, feedback, "%");
        addFloat  (id (ids::dlyMix), "Mix", pct, mix, "%");
        addFloat  (id (ids::dlyTone), "Tone", knob (5), 6.0f, "");
        addFloat  (id (ids::dlyMod), "Modulation", knob (5), 2.0f, "");
    };
    addDelay (ModuleId::delay, 380.0f, 35.0f, 25.0f);

    // Reverb
    addBool   (ids::revOn, "Reverb on", true);
    addChoice (ids::revType, "Type", { "Room", "Hall", "Plate", "Spring", "Shimmer" }, 1);
    addFloat  (ids::revDecay, "Decay", skewed (0.2f, 12.0f, 2.0f, 0.01f), 2.2f, "s");
    addFloat  (ids::revPreDelay, "Pre-delay", { 0.0f, 200.0f, 1.0f }, 20.0f, "ms");
    addFloat  (ids::revSize, "Size", knob (5), 5.0f, "");
    addFloat  (ids::revTone, "Tone", knob (5), 6.0f, "");
    addFloat  (ids::revMix, "Mix", pct, 18.0f, "%");

    // Modulacao (desligada por padrao: presets antigos continuam soando igual)
    auto addMod = [&] (ModuleId m, int mode, float rate)
    {
        auto id = [m] (const String& base) { return paramFor (m, base); };
        addBool   (id (ids::modOn), moduleName (m) + " on", false);
        addChoice (id (ids::modMode), "Mode", { "Chorus", "Phaser", "Tremolo", "Flanger", "Vibrato",
                                                "Rotary", "Uni-Vibe", "Ensemble", "Harmonic tremolo", "Pattern tremolo" }, mode);
        addFloat  (id (ids::modRate), "Rate", skewed (0.05f, 10.0f, 1.5f, 0.01f), rate, "Hz");
        addFloat  (id (ids::modDepth), "Depth", knob (5), 5.0f, "");
        addFloat  (id (ids::modMix), "Mix", pct, 50.0f, "%");
        addFloat  (id (ids::modTexture), "Texture", knob (5), 4.0f, "");
        addChoice (id (ids::modPattern), "Pattern", { "16ths", "8ths", "Gallop", "Reverse gallop", "3-3-2", "Accents" }, 0);
    };
    addMod (ModuleId::mod, 0, 0.8f);

    // Compressor e EQ (desligados por padrao)
    addBool  (ids::cmpOn, "Comp on", false);
    addFloat (ids::cmpSustain, "Sustain", knob (5), 5.0f, "");
    addFloat (ids::cmpAttack, "Attack", skewed (0.5f, 50.0f, 8.0f, 0.1f), 10.0f, "ms");
    addFloat (ids::cmpBlend, "Blend", pct, 100.0f, "%");
    addFloat (ids::cmpLevel, "Level", { -12.0f, 12.0f, 0.1f }, 0.0f, "dB");

    auto band = NormalisableRange<float> (-12.0f, 12.0f, 0.1f);
    auto addEq = [&] (ModuleId m)
    {
        auto id = [m] (const String& base) { return paramFor (m, base); };
        addBool  (id (ids::eqOn), moduleName (m) + " on", false);
        addFloat (id (ids::eqLow), "Low", band, 0.0f, "dB");
        addFloat (id (ids::eqLowMid), "Low-mid", band, 0.0f, "dB");
        addFloat (id (ids::eqMid), "Mid", band, 0.0f, "dB");
        addFloat (id (ids::eqHighMid), "High-mid", band, 0.0f, "dB");
        addFloat (id (ids::eqHigh), "High", band, 0.0f, "dB");
        addFloat (id (ids::eqLowCut), "Low cut", skewed (20.0f, 400.0f, 80.0f, 1.0f), 20.0f, "Hz");
        addFloat (id (ids::eqHighCut), "High cut", skewed (2000.0f, 20000.0f, 7000.0f, 10.0f), 20000.0f, "Hz");
        addFloat (id (ids::eqLevel), "Level", { -12.0f, 12.0f, 0.1f }, 0.0f, "dB");
    };
    addEq (ModuleId::eq);

    // Pitch (desligado por padrao)
    addBool   (ids::pitOn, "Pitch on", false);
    addChoice (ids::pitMode, "Mode", { "Octave", "Transpose", "Detune", "Harmonist", "Whammy" }, 1);
    addChoice (ids::pitEngine, "Engine", { "Low latency", "Quality" }, 0);
    addFloat  (ids::pitSemis, "Semitones", { -12.0f, 12.0f, 1.0f }, -1.0f, "st");
    addFloat  (ids::pitCents, "Detune", { 1.0f, 30.0f, 1.0f }, 8.0f, "cents");
    addFloat  (ids::pitSub, "Octave down", pct, 70.0f, "%");
    addFloat  (ids::pitUp, "Octave up", pct, 0.0f, "%");
    addFloat  (ids::pitDry, "Dry", pct, 100.0f, "%");
    addFloat  (ids::pitMix, "Mix", pct, 100.0f, "%");

    // Wah (desligado por padrao)
    addBool   (ids::wahOn, "Wah on", false);
    addChoice (ids::wahMode, "Mode", { "Envelope", "LFO", "Fixed" }, 0);
    addFloat  (ids::wahPos, "Position", knob (5), 2.0f, "");
    addFloat  (ids::wahSens, "Sensitivity", knob (5), 6.0f, "");
    addFloat  (ids::wahRate, "Rate", skewed (0.1f, 8.0f, 1.5f, 0.01f), 1.5f, "Hz");
    addFloat  (ids::wahQ, "Resonance", knob (5), 5.0f, "");
    addFloat  (ids::wahMix, "Mix", pct, 100.0f, "%");

    // Segundas copias (no fim da lista: a ordem dos parametros na DAW continua a mesma para os antigos)
    addDelay (ModuleId::delay2, 110.0f, 10.0f, 20.0f);
    addMod (ModuleId::mod2, 1, 0.5f);
    addEq (ModuleId::eq2);

    // Match: desligado; a curva vem de "Match to reference..." (fica no estado, nao e parametro)
    addBool  (ids::matchOn, "Match on", false);
    addFloat (ids::matchAmount, "Amount", pct, 100.0f, "%");
    addFloat (ids::matchLevel, "Level", { -12.0f, 12.0f, 0.1f }, 0.0f, "dB");

    // Special: desligado (presets antigos continuam iguais)
    addBool   (ids::spcOn, "Special on", false);
    addChoice (ids::spcMode, "Mode", { "Slow Gear", "Defretter", "Lo-fi / Tape", "Acoustic", "Sitar", "Freeze", "Ring Mod" }, 0);
    addFloat  (ids::spcSens, "Sens", knob (5), 5.0f, "");
    addFloat  (ids::spcRise, "Rise", skewed (10.0f, 2000.0f, 300.0f, 1.0f), 300.0f, "ms");
    addFloat  (ids::spcAttack, "Attack", knob (5), 5.0f, "");
    addFloat  (ids::spcTone, "Tone", knob (5), 5.0f, "");
    addFloat  (ids::spcGlide, "Glide", knob (5), 3.0f, "");
    addFloat  (ids::spcWow, "Wow", knob (5), 4.0f, "");
    addFloat  (ids::spcFlutter, "Flutter", knob (5), 3.0f, "");
    addFloat  (ids::spcAge, "Age", knob (5), 5.0f, "");
    addFloat  (ids::spcNoise, "Noise", knob (5), 0.0f, "");
    addFloat  (ids::spcMix, "Mix", pct, 100.0f, "%");
    addFloat  (ids::spcLevel, "Level", { -12.0f, 12.0f, 0.1f }, 0.0f, "dB");
    addFloat  (ids::spcBody, "Body", knob (5), 5.0f, "");
    addFloat  (ids::spcBuzz, "Buzz", knob (5), 6.0f, "");

    // Shimmer e Harmonist (no fim: a ordem dos parametros na DAW continua a mesma para os antigos)
    addFloat  (ids::revShimmer, "Shimmer", knob (5), 5.0f, "");
    addChoice (ids::pitKey, "Key", { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, 9);
    addChoice (ids::pitScale, "Scale", { "Major", "Minor" }, 1);
    addChoice (ids::pitInterval, "Interval", { "3rd up", "4th up", "5th up", "6th up", "Octave up", "3rd down", "4th down", "6th down",
                                                  "5th up (any key)", "4th up (any key)", "4th down (any key)", "Octave down" }, 0);   // = PitchModule::intervalNames()

    // Whammy, Ducking e Ring Mod (0.15.0), tambem no fim
    addFloat  (ids::pitBend, "Pedal", pct, 0.0f, "%");
    addFloat  (ids::pitBendTo, "Bend to", { -24.0f, 24.0f, 1.0f }, 12.0f, "st");
    addFloat  (ids::dlyDuck, "Ducking", knob (5), 0.0f, "");
    addFloat  (paramFor (ModuleId::delay2, ids::dlyDuck), "Ducking", knob (5), 0.0f, "");
    addFloat  (ids::spcFreq, "Freq", skewed (20.0f, 2000.0f, 300.0f, 1.0f), 330.0f, "Hz");
    addChoice (ids::spcCarrier, "Carrier", { "Fixed", "Follow note" }, 0);
    addFloat  (ids::spcRatio, "Ratio", skewed (0.25f, 4.0f, 1.0f, 0.01f), 1.5f, "x");

    return { p.begin(), p.end() };
}

} // namespace timbre
