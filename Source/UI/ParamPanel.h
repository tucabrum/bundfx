#pragma once

#include "ChainView.h"
#include "Visuals.h"
#include "CabRoomView.h"

namespace timbre
{
//==============================================================================
/** Clique direito num knob: a janela principal (que implementa isto) mostra o menu de MIDI learn. */
struct ParamMenuHost
{
    virtual ~ParamMenuHost() = default;
    virtual void showParamMenu (const juce::String& paramId) = 0;
};

/** Slider que nao responde ao clique direito (ele abre o menu de MIDI, sem mexer no valor). */
class KnobSlider : public juce::Slider
{
public:
    juce::String paramId;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (auto* host = findParentComponentOfClass<ParamMenuHost>()) host->showParamMenu (paramId); return; }
        juce::Slider::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }
};

//==============================================================================
/** Knob com nome em cima e valor embaixo, ligado a um parametro. Duplo clique volta ao padrao. */
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId, juce::Colour accent)
        : param (state.getParameter (paramId))
    {
        slider.paramId = paramId;
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
        slider.setMouseDragSensitivity (220);
        addAndMakeVisible (slider);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, slider);
        slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));

        name.setText (shortParamName (*param), juce::dontSendNotification);
        name.setJustificationType (juce::Justification::centred);
        name.setColour (juce::Label::textColourId, colours::neutral);
        name.setFont (juce::FontOptions (14.0f));
        name.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (name);

        value.setJustificationType (juce::Justification::centred);
        value.setFont (fonts::heading (15.0f));
        value.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (value);

        slider.onValueChange = [this] { updateValueText(); };
        updateValueText();
    }

    void resized() override
    {
        auto b = getLocalBounds();
        name.setBounds (b.removeFromTop (20));
        value.setBounds (b.removeFromBottom (20));
        slider.setBounds (b.reduced (2));
    }

private:
    void updateValueText()
    {
        const float v = (float) slider.getValue();
        const auto range = param->getNormalisableRange();
        const auto label = param->getLabel();
        const float span = range.end - range.start;
        const int decimals = span >= 100.0f || (label == "Hz" && v >= 100.0f) || label == "ms" || label == "%" ? 0 : (label == "Hz" && v < 1.0f ? 2 : 1);
        juce::String txt;
        const auto id = param->getParameterID();
        const bool isLowCut = id == ids::eqLowCut || id == paramFor (ModuleId::eq2, ids::eqLowCut);
        const bool isHighCut = id == ids::eqHighCut || id == paramFor (ModuleId::eq2, ids::eqHighCut);
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
            txt = choice->choices[juce::jlimit (0, choice->choices.size() - 1, juce::roundToInt (v))];   // Key, Scale, Carrier...: o nome, nao o indice
        else if ((isLowCut && v <= 21.0f) || (isHighCut && v >= 19900.0f)) txt = "Off";
        else if (label == "st")
        {
            // semitons: inteiro com sinal e o nome do intervalo, como num pedal de pitch
            static const char* intervals[] = { "unison", "m2", "M2", "m3", "M3", "4th", "tritone", "5th", "m6", "M6", "m7", "M7", "octave" };
            const int st = juce::roundToInt (v);
            const int a = std::abs (st);
            const juce::String ivName = a <= 12 ? juce::String (intervals[a]) : (a == 24 ? juce::String ("2 octaves") : juce::String (intervals[a - 12]) + " + oct");
            txt = (st > 0 ? "+" : "") + juce::String (st) + " st  " + ivName;
        }
        else if (label == "cents") txt = juce::String (juce::roundToInt (v)) + " cents";
        else if (label == "Hz" && v >= 1000.0f) txt = juce::String (v / 1000.0f, 1) + " kHz";
        else txt = juce::String (v, decimals) + (label.isNotEmpty() ? " " + label : juce::String());
        value.setText (txt, juce::dontSendNotification);
    }

    juce::RangedAudioParameter* param;
    KnobSlider slider;
    juce::Label name, value;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
/** Painel de parametros do bloco selecionado. */
class ParamPanel : public juce::Component,
                   private juce::Timer
{
public:
    explicit ParamPanel (GuitarProcessor& p) : processor (p) { startTimerHz (4); }

    std::function<void()> onChainNeedsRepaint;

    void show (Selection s)
    {
        selection = s;
        rebuild();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f, 0.0f).withTrimmedBottom (6.0f);
        draw::shadow (g, r, 16.0f, 8.0f, 2.0f, 0.9f);
        draw::raisedSurface (g, r, 16.0f, juce::Colour (0xff22252b), juce::Colour (0xff17191d), juce::Colour (0xff30343b));

        auto header = getLocalBounds().reduced (24, 18).removeFromTop (34).toFloat();
        draw::glowDot (g, header.removeFromLeft (12.0f).withSizeKeepingCentre (12.0f, 12.0f), accent, 7.0f);
        header.removeFromLeft (12.0f);
        g.setColour (colours::text);
        g.setFont (fonts::heading (24.0f));
        g.drawText (title, header, juce::Justification::centredLeft);

        if (hint.isNotEmpty())
        {
            g.setColour (colours::textFaint);
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText (hint, getLocalBounds().reduced (24, 14).removeFromBottom (20), juce::Justification::centredLeft, 1);
        }
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (24, 18);
        auto header = b.removeFromTop (34);

        // controles do cabecalho (da direita para a esquerda)
        if (powerToggle != nullptr) powerToggle->setBounds (header.removeFromRight (100).reduced (0, 2));
        header.removeFromRight (12);
        if (modeBox != nullptr) modeBox->setBounds (header.removeFromRight (180).reduced (0, 1));
        header.removeFromRight (12);
        if (engineBox != nullptr && engineBox->isVisible()) { engineBox->setBounds (header.removeFromRight (150).reduced (0, 1)); header.removeFromRight (12); }
        for (auto* extra : headerExtras)
        {
            if (! extra->isVisible()) continue;
            extra->setBounds (header.removeFromRight (extra->getProperties()["w"]).reduced (0, 1));
            header.removeFromRight (10);
        }

        b.removeFromTop (16);
        if (hint.isNotEmpty()) b.removeFromBottom (24);

        // visual grande ao lado (sala do gabinete): knobs numa grade a direita
        if (visual != nullptr && visualBeside)
        {
            visual->setBounds (b.removeFromLeft ((int) (b.getWidth() * 0.66f)));
            b.removeFromLeft (16);
            juce::Array<Knob*> shown;
            for (auto* k : knobs) if (k->isVisible()) shown.add (k);
            const int cols = 3, rows = juce::jmax (1, (shown.size() + cols - 1) / cols);
            const int cellW = b.getWidth() / cols, cellH = juce::jmin (b.getHeight() / rows, cellW + 40);
            auto grid = b.withSizeKeepingCentre (b.getWidth(), cellH * rows);
            for (int i = 0; i < shown.size(); ++i)
                shown[i]->setBounds (grid.getX() + (i % cols) * cellW, grid.getY() + (i / cols) * cellH, cellW, cellH);
            return;
        }

        // area visual (curva do EQ / medidor do compressor) acima dos knobs
        if (visual != nullptr)
        {
            const int knobRowH = 152;
            const int h = juce::jlimit (60, visualMaxHeight, b.getHeight() - knobRowH - 12);
            visual->setBounds (b.removeFromTop (h).withSizeKeepingCentre (juce::jmin (b.getWidth(), visualMaxWidth), h));
            b.removeFromTop (12);
        }

        // knobs visiveis centralizados, tamanho limitado (os que nao valem no modo atual ficam escondidos)
        int n = 0;
        for (auto* k : knobs) if (k->isVisible()) ++n;
        if (n == 0) return;
        const int knobW = juce::jlimit (90, 132, b.getWidth() / n);
        const int knobH = juce::jmin (b.getHeight(), knobW + 44);
        auto row = b.withSizeKeepingCentre (knobW * n, knobH);
        for (auto* k : knobs)
            if (k->isVisible())
                k->setBounds (row.removeFromLeft (knobW).reduced (6, 0));
    }

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    void clear()
    {
        modMixKnob = nullptr;
        modTap = nullptr;
        reampButton = nullptr;
        compareButton = nullptr;
        modeKnobs.clear();
        engineAttachment.reset();
        engineBox.reset();
        visual.reset();
        knobs.clear();
        headerExtras.clear();
        comboAttachment.reset();
        ampModelAttachment.reset();
        buttonAttachment.reset();
        gateAttachment.reset();
        modeBox.reset();
        powerToggle.reset();
        ownedExtras.clear();
        hint.clear();
    }

    /** Bloco cujos knobs o painel mostra: em Delay 2/Mod 2/EQ 2 os ids do original viram dly2_*, etc. */
    ModuleId idModule = ModuleId::amp;
    juce::String pid (const juce::String& id) const { return paramFor (idModule, id); }

    Knob* addKnob (const juce::String& baseId)
    {
        const auto id = pid (baseId);
        auto* k = knobs.add (new Knob (processor.apvts, id, accent));
        addAndMakeVisible (k);
        return k;
    }

    /** Acende ou apaga (35%) um knob de modo que existe mas nao faz efeito na configuracao atual. */
    void setKnobActive (const juce::String& id, bool active)
    {
        for (auto& mk : modeKnobs)
            if (mk.id == id && mk.knob->isEnabled() != active)
            {
                mk.knob->setEnabled (active);
                mk.knob->setAlpha (active ? 1.0f : 0.35f);
            }
    }

    /** Harmonist: Key e Scale apagados quando o intervalo nao depende do tom (fixos e oitavas). */
    void updateHarmonyKeyKnobs()
    {
        const bool needsKey = ! PitchModule::intervalIgnoresKey ((int) processor.apvts.getRawParameterValue (ids::pitInterval)->load());
        setKnobActive (ids::pitKey, needsKey);
        setKnobActive (ids::pitScale, needsKey);
    }

    /** Ring Mod: Freq vale na portadora fixa, Ratio quando ela segue a nota. */
    void updateRingKnobs()
    {
        const bool follow = processor.apvts.getRawParameterValue (ids::spcCarrier)->load() > 0.5f;
        setKnobActive (ids::spcFreq, ! follow);
        setKnobActive (ids::spcRatio, follow);
    }

    /** Knob que so aparece em alguns modos do bloco (indices da lista de escolhas do parametro modeId). */
    void addModeKnob (const juce::String& id, const juce::String& modeId, std::initializer_list<int> modes)
    {
        modeKnobs.push_back ({ addKnob (id), pid (modeId), std::vector<int> (modes), pid (id) });
    }

    void addEngineBox (const juce::String& id)
    {
        engineBox = std::make_unique<juce::ComboBox>();
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.apvts.getParameter (id)))
            engineBox->addItemList (choice->choices, 1);
        addAndMakeVisible (*engineBox);
        engineAttachment = std::make_unique<APVTS::ComboBoxAttachment> (processor.apvts, id, *engineBox);
        engineBox->onChange = [this] { updateEnablement(); if (onChainNeedsRepaint) onChainNeedsRepaint(); };
    }

    void setVisual (juce::Component* c, int maxHeight, int maxWidth, bool beside = false)
    {
        visual.reset (c);
        visualBeside = beside;
        visualMaxHeight = maxHeight;
        visualMaxWidth = maxWidth;
        addAndMakeVisible (*visual);
    }

    /** Esconde controles que nao se aplicam ao modo atual (ex.: Mix no Tremolo) e atualiza a dica. */
    void updateEnablement()
    {
        bool changed = false;
        for (auto& mk : modeKnobs)
        {
            const int mode = (int) processor.apvts.getRawParameterValue (mk.modeId)->load();
            const bool show = std::find (mk.modes.begin(), mk.modes.end(), mode) != mk.modes.end();
            if (mk.knob->isVisible() != show) { mk.knob->setVisible (show); changed = true; }
        }
        if (selection.kind == Selection::Kind::module && selection.module == ModuleId::pitch)
        {
            const int mode = (int) processor.apvts.getRawParameterValue (ids::pitMode)->load();
            const int engine = (int) processor.apvts.getRawParameterValue (ids::pitEngine)->load();
            const juce::String lat = "Adds about " + juce::String (juce::roundToInt (processor.getPitchLatencyMsFor (mode, engine))) + " ms. ";
            hint = mode == 0 ? lat + "Octave: adds the octave below/above to your note (levels in %). Low latency = best live; Quality = spectral, a different texture."
                 : mode == 1 ? lat + "Transpose: whole semitones (+7 = a fifth up, -12 = an octave down; -1 = Eb tuning, -2 = D tuning). Low latency = best live; Quality = spectral."
                 : mode == 4 ? lat + "Whammy: the Pedal knob bends your pitch from unison (0%) to Bend to (100%), smoothly. MIDI-learn it to an expression pedal (right-click the knob) for the classic sweeps; +12 = octave up, -24 = two octaves down. Mix below 100% keeps your note under the bend."
                 : mode == 3 ? juce::String ("Harmonist: a second guitar playing in harmony, following the Key and Scale of the song (a 3rd up becomes major or minor as needed). "
                                             "The \"any key\" intervals and the octaves stay the same in every key, so Key and Scale don't matter. Single notes only. Mix = harmony volume.")
                             : juce::String ("Detune: a slightly detuned copy on each side for a wide, doubled sound.");
            if (engineBox != nullptr) engineBox->setEnabled (mode == 0 || mode == 1);
            updateHarmonyKeyKnobs();
            repaint();
        }
        if (selection.kind == Selection::Kind::module && baseModule (selection.module) == ModuleId::mod)
        {
            static const char* tips[] = {
                "Chorus: a detuned copy for a thicker, wider sound. Texture = thickness.",
                "Phaser: sweeping notches. Texture = resonance.",
                "Tremolo: the volume goes up and down. Texture = smooth (tube amp) to choppy (square). Tap sets one cycle per beat.",
                "Flanger: the jet sweep. Texture = resonance.",
                "Vibrato: only the pitch wobbles (no dry signal). Texture = sine to triangle.",
                "Rotary: the spinning organ speaker. Rate about 0.8 Hz = slow (chorale), about 6.5 Hz = fast; change it with a scene and it speeds up/slows down like the real one. Mix 100% for the classic. Texture = tube preamp drive.",
                "Uni-Vibe: the throbbing 60s vibe (psychedelic leads). Mix 50% = its chorus mode, 100% = vibrato. Texture = how much it throbs.",
                "Ensemble: three chorus voices spread across the stereo field - wide and lush without the seasick wobble. Texture = base delay.",
                "Harmonic tremolo: lows and highs pulse in opposite directions (the 60s brown amps) - softer and more 3D than a normal tremolo. Texture = wave shape. Tap sets one cycle per beat.",
                "Pattern tremolo: chops the sound in a rhythm (16th notes over 2 beats). Tap the beat or set Rate = BPM / 60. Texture = smoothness of the edges." };
            const int mode = juce::jlimit (0, 9, (int) processor.apvts.getRawParameterValue (pid (ids::modMode))->load());
            hint = juce::String (selection.module == ModuleId::mod2 ? "A second modulation (e.g. phaser + chorus). " : "") + tips[mode];
            const bool pat = mode == 9, tap = mode == 2 || mode == 8 || mode == 9;
            bool relayout = false;
            if (engineBox != nullptr && engineBox->isVisible() != pat) { engineBox->setVisible (pat); relayout = true; }
            if (modTap != nullptr && modTap->isVisible() != tap) { modTap->setVisible (tap); relayout = true; }
            if (relayout) resized();
            repaint();
        }
        if (selection.kind == Selection::Kind::module && selection.module == ModuleId::od)
        {
            static const char* tips[] = {
                "Mid-hump: the classic green overdrive. Pushes the mids and tightens the lows - put it before a crunchy amp with low Drive and high Level.",
                "Transparent: keeps your guitar's lows and character; Drive blends from clean boost to grit. Tone = treble.",
                "Blues: smooth, open overdrive with a flat response, for playing on the edge of breakup. Tone = treble.",
                "Clean boost: only volume (Drive = up to +20 dB), to push the amp or lift a solo without changing the tone. Tone = brightness.",
                "Treble booster: 60s germanium booster into a dirty amp. Tone = Range: high = only treble gets boosted (the classic), low = full range." };
            const int t = juce::jlimit (0, 4, (int) processor.apvts.getRawParameterValue (ids::odType)->load());
            hint = juce::String (tips[t]) + " Combine with the Distortion block to stack.";
            repaint();
        }
        if (selection.kind == Selection::Kind::module && selection.module == ModuleId::reverb)
        {
            static const char* tips[] = {
                "Room: a small space.", "Hall: a large space.", "Plate: bright and dense.", "Spring: the drippy amp tank.",
                "Shimmer: a large hall whose tail rises an octave each time around - an organ/choir behind the guitar. Shimmer = how much. Long Decay and Mix 30-50% for ambient." };
            const int t = juce::jlimit (0, 4, (int) processor.apvts.getRawParameterValue (ids::revType)->load());
            hint = juce::String (tips[t]) + " Off = the tail keeps ringing.";
            repaint();
        }
        if (selection.kind == Selection::Kind::module && baseModule (selection.module) == ModuleId::delay)
        {
            static const char* tips[] = {
                "Digital: clean, exact repeats.", "Analog: repeats get darker and grittier (bucket brigade).",
                "Ping-Pong: repeats bounce left and right.",
                "Tape: a tape echo - wobbly (Modulation = wow and flutter), narrow and saturating more on every repeat. High Feedback = runaway echoes.",
                "Reverse: every slice of Time plays backwards (the psychedelic backwards solo). Try 400-800 ms, low Feedback, Mix 40-60%." };
            const int t = juce::jlimit (0, 4, (int) processor.apvts.getRawParameterValue (pid (ids::dlyMode))->load());
            hint = juce::String (tips[t]) + (selection.module == ModuleId::delay2 ? " A second delay: e.g. a short slapback together with a long delay." : " Tap = click in time with the music.")
                 + " Ducking = repeats duck while you play and bloom in the gaps.";
            repaint();
        }
        if (selection.kind == Selection::Kind::module && selection.module == ModuleId::special)
        {
            static const char* tips[] = {
                "Slow Gear: every new note starts silent and swells in over Rise - violin-like, no pick attack. Sens = how soft a note still counts as new (raise it for light picking). Keep it before the drives.",
                "Defretter: a fretless guitar. Attack softens the pick, Tone is the vocal \"mwah\" that opens after each note, Glide makes the note arrive from slightly below. Sens = how soft a note still counts as new.",
                "Lo-fi / Tape: a worn tape. Wow = slow pitch wobble, Flutter = fast wobble, Age = narrower and more saturated, Noise = hiss. Mix below 100% blends the clean signal (a chorus-like shimmer).",
                "Acoustic: your electric sounds like an acoustic guitar. Body = the wooden box and low resonance, Tone = piezo sparkle. Use the neck pickup and a clean amp (or turn the Amp off).",
                "Sitar: the buzzing bridge of a sitar follows every note. Buzz = how much, Tone = where it buzzes. Best on single notes with a clean amp.",
                "Freeze: each new note is held forever under what you play (a pad from your guitar). Rise = crossfade to the next frozen note, Mix = pad volume. Turn the block off to stop it.",
                "Ring Mod: bell-like, metallic tones (sums and differences of your note and a carrier). Fixed = the carrier stays at Freq (low Freq = a choppy tremolo, high = robot bells). Follow note = the carrier follows what you play times Ratio, so it stays musical (2.0 = octave, 1.5 = fifth). Tone tames the fizz." };
            const int t = juce::jlimit (0, 6, (int) processor.apvts.getRawParameterValue (ids::spcMode)->load());
            hint = tips[t];
            updateRingKnobs();
            repaint();
        }
        if (selection.kind == Selection::Kind::module && selection.module == ModuleId::drive)
        {
            static const char* tips[] = {
                "Classic: hard-clipping op-amp distortion, from crunch to thick lead. Tone opens the filter.",
                "Metal: two gain stages with strong lows and highs and scooped mids.",
                "Fuzz: two saturated transistors, raw and asymmetric. Roll back the guitar volume and it cleans up.",
                "Big Muff: huge sustain, two clipping stages. Tone in the middle scoops the mids (the classic wall of fuzz).",
                "Swedish chainsaw: the Swedish pedal with every knob maxed - resonant lows and buzzing upper mids. Tone = how much it buzzes. Use a clean-ish amp.",
                "Modern high-gain: tight input (no mud on palm mutes), two stages and a 3-band EQ. Use the noise gate.",
                "Octave fuzz: rectified fuzz with an octave up. Best on the neck pickup, above the 12th fret, single notes.",
                "Gated fuzz: a fuzz with a dying battery - notes sputter and cut off. Starve = how dead the battery is." };
            const int t = juce::jlimit (0, 7, (int) processor.apvts.getRawParameterValue (ids::drvType)->load());
            hint = tips[t];
            repaint();
        }
        if (changed) resized();
    }

    void addModeBox (const juce::String& baseId)
    {
        const auto id = pid (baseId);
        modeBox = std::make_unique<juce::ComboBox>();
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.apvts.getParameter (id)))
            modeBox->addItemList (choice->choices, 1);
        addAndMakeVisible (*modeBox);
        comboAttachment = std::make_unique<APVTS::ComboBoxAttachment> (processor.apvts, id, *modeBox);
        modeBox->onChange = [this] { updateEnablement(); if (onChainNeedsRepaint) onChainNeedsRepaint(); };
    }

    /** Lista de modelos do Amp, agrupada (Clean / Crunch / High gain / Capture). O indice salvo no
        preset nao segue a ordem exibida, entao a ligacao com o parametro e pelo id do item. */
    void addAmpModelBox()
    {
        modeBox = std::make_unique<juce::ComboBox>();
        for (const auto& g : AmpModule::groups())
        {
            modeBox->addSectionHeading (g.name);
            for (const auto m : g.models)
                modeBox->addItem (AmpModule::channelNames()[(int) m], (int) m + 1);
        }
        addAndMakeVisible (*modeBox);
        if (auto* param = processor.apvts.getParameter (ids::ampChannel))
        {
            ampModelAttachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v)
            {
                if (modeBox != nullptr) modeBox->setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification);
            }, nullptr);
            ampModelAttachment->sendInitialUpdate();
        }
        modeBox->onChange = [this]
        {
            if (ampModelAttachment != nullptr && modeBox->getSelectedId() > 0)
                ampModelAttachment->setValueAsCompleteGesture ((float) (modeBox->getSelectedId() - 1));
            updateEnablement();
            if (onChainNeedsRepaint) onChainNeedsRepaint();
        };
    }

    void addPowerToggle (const juce::String& id, const juce::String& text)
    {
        powerToggle = std::make_unique<juce::TextButton> (text);
        powerToggle->setClickingTogglesState (true);
        powerToggle->setColour (juce::TextButton::buttonOnColourId, accent);
        powerToggle->setColour (juce::TextButton::textColourOnId, accent.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff101214) : juce::Colours::white);
        addAndMakeVisible (*powerToggle);
        buttonAttachment = std::make_unique<APVTS::ButtonAttachment> (processor.apvts, id, *powerToggle);
        powerToggle->onStateChange = [this]
        {
            powerToggle->setButtonText (powerToggle->getToggleState() ? "On" : "Off");
            if (onChainNeedsRepaint) onChainNeedsRepaint();
        };
        powerToggle->setButtonText (powerToggle->getToggleState() ? "On" : "Off");
    }

    juce::TextButton* addHeaderButton (const juce::String& text, int width)
    {
        auto* b = new juce::TextButton (text);
        b->getProperties().set ("w", width);
        ownedExtras.add (b);
        headerExtras.add (b);
        addAndMakeVisible (b);
        return b;
    }

    void rebuild()
    {
        clear();
        // o Comparar so vale com o painel do Match aberto: saiu dele, volta para o seu som
        if (processor.isComparing() && ! (selection.kind == Selection::Kind::module && selection.module == ModuleId::match))
            processor.setComparing (false);

        if (selection.kind == Selection::Kind::input)
        {
            title = "Input";
            accent = colours::neutral;
            addModeBox (ids::inChannel);
            powerToggle = std::make_unique<juce::TextButton> ("Noise gate");
            powerToggle->setClickingTogglesState (true);
            powerToggle->setColour (juce::TextButton::buttonOnColourId, colours::good);
            powerToggle->setColour (juce::TextButton::textColourOnId, juce::Colour (0xff08120d));
            addAndMakeVisible (*powerToggle);
            gateAttachment = std::make_unique<APVTS::ButtonAttachment> (processor.apvts, ids::gateOn, *powerToggle);
            addKnob (ids::inGain);
            addKnob (ids::gateThresh);
            addKnob (ids::gateRelease);
            reampButton = addHeaderButton ("Reamp...", 150);
            reampButton->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xfff5a623));
            reampButton->setColour (juce::TextButton::textColourOnId, juce::Colour (0xff1a1206));
            reampButton->setTooltip ("Play a clean guitar recording (DI) in a loop instead of the interface input");
            reampButton->onClick = [this] { showReampMenu(); };
            hint = inputHint();
            updateReampButton();
        }
        else if (selection.kind == Selection::Kind::output)
        {
            title = "Output";
            accent = colours::neutral;
            addKnob (ids::outLevel);
            hint = "Final volume. A red meter means the signal is close to 0 dBFS (clipping).";
        }
        else
        {
            const auto m = selection.module;
            processor.flushSceneSpillover (m);   // mostra os ajustes da cena atual, nao os da cauda
            idModule = m;
            title = moduleName (m);
            accent = colours::forModule (m);
            addPowerToggle (bypassParamId (m), "On");

            switch (baseModule (m))
            {
                case ModuleId::od:
                    addModeBox (ids::odType);
                    addKnob (ids::odDrive); addKnob (ids::odTone); addKnob (ids::odLevel);
                    break;
                case ModuleId::drive:
                    addModeBox (ids::drvType);
                    addKnob (ids::drvGain);
                    // Modern high-gain (5) troca o Tone por um EQ de 3 bandas; Gated fuzz (7) tem o Starve
                    addModeKnob (ids::drvTone, ids::drvType, { 0, 1, 2, 3, 4, 6, 7 });
                    addModeKnob (ids::drvBass, ids::drvType, { 5 });
                    addModeKnob (ids::drvMid, ids::drvType, { 5 });
                    addModeKnob (ids::drvTreble, ids::drvType, { 5 });
                    addModeKnob (ids::drvStarve, ids::drvType, { 7 });
                    addKnob (ids::drvLevel);
                    break;
                case ModuleId::amp:
                    addAmpModelBox();
                    {
                        auto* load = addHeaderButton ("Load capture...", 130);
                        load->onClick = [this, load] { showCaptureMenu (*load); };
                    }
                    addKnob (ids::ampGain); addKnob (ids::ampBass); addKnob (ids::ampMid);
                    addKnob (ids::ampTreble); addKnob (ids::ampPresence); addKnob (ids::ampMaster);
                    hint = ampHint();
                    break;
                case ModuleId::cab:
                {
                    addModeBox (ids::cabModel);
                    auto* load = addHeaderButton ("Load IR...", 110);
                    load->onClick = [this, load] { showIrMenu (*load); };
                    setVisual (new CabRoomView (processor, accent), 10000, 10000, true);
                    addKnob (ids::cabRoom);
                    addModeKnob (ids::cabMic2Level, ids::cabMic2On, { 1 });
                    addKnob (ids::cabLowCut); addKnob (ids::cabHighCut); addKnob (ids::cabMix); addKnob (ids::cabLevel);
                    const juce::File f (processor.getCabUserIrPath());
                    hint = f.existsAsFile() ? "User IR: " + f.getFileName() + ". The mics move over it too (it is already miked: small moves work best)."
                                            : juce::String ("Load a cabinet IR (.wav) for more realistic tones. The 3 built-in models are synthetic.");
                    break;
                }
                case ModuleId::delay:
                {
                    addModeBox (ids::dlyMode);
                    auto* tap = addHeaderButton ("Tap", 80);
                    tap->onClick = [this] { tapTempo(); };
                    addKnob (ids::dlyTime); addKnob (ids::dlyFeedback); addKnob (ids::dlyMix);
                    addKnob (ids::dlyTone); addKnob (ids::dlyMod); addKnob (ids::dlyDuck);
                    break;
                }
                case ModuleId::reverb:
                    addModeBox (ids::revType);
                    addKnob (ids::revDecay); addKnob (ids::revPreDelay); addKnob (ids::revSize);
                    addKnob (ids::revTone); addModeKnob (ids::revShimmer, ids::revType, { 4 }); addKnob (ids::revMix);
                    break;
                case ModuleId::comp:
                    addKnob (ids::cmpSustain); addKnob (ids::cmpAttack); addKnob (ids::cmpBlend); addKnob (ids::cmpLevel);
                    setVisual (new CompMeter (processor, accent), 92, 640);
                    hint = "Sustain sets how hard it squeezes. Slower Attack lets the pick click through. Blend mixes in the uncompressed signal.";
                    break;
                case ModuleId::eq:
                    addKnob (ids::eqLowCut); addKnob (ids::eqLow); addKnob (ids::eqLowMid); addKnob (ids::eqMid);
                    addKnob (ids::eqHighMid); addKnob (ids::eqHigh); addKnob (ids::eqHighCut); addKnob (ids::eqLevel);
                    setVisual (new EqCurve (processor.apvts, accent, m), 190, 900);
                    hint = m == ModuleId::eq2 ? juce::String ("A second EQ, before the Amp by default: cut lows to tighten high gain, push mids for solos. The other EQ shapes the final tone.")
                                              : juce::String ("Bands: 100 Hz, 250 Hz, 800 Hz, 2.2 kHz, 5 kHz. Before the Amp it changes how it distorts; after the Cab it shapes the final tone.");
                    break;
                case ModuleId::mod:
                    addModeBox (ids::modMode);
                    addEngineBox (ids::modPattern);   // so no Pattern tremolo
                    modTap = addHeaderButton ("Tap", 80);
                    modTap->onClick = [this] { tapTempo(); };
                    addKnob (ids::modRate); addKnob (ids::modDepth);
                    addModeKnob (ids::modMix, ids::modMode, { 0, 1, 3, 5, 6, 7 });
                    addKnob (ids::modTexture);
                    break;
                    break;
                case ModuleId::pitch:
                    addModeBox (ids::pitMode);
                    addEngineBox (ids::pitEngine);
                    addModeKnob (ids::pitSub, ids::pitMode, { 0 });
                    addModeKnob (ids::pitUp, ids::pitMode, { 0 });
                    addModeKnob (ids::pitDry, ids::pitMode, { 0 });
                    addModeKnob (ids::pitSemis, ids::pitMode, { 1 });
                    addModeKnob (ids::pitCents, ids::pitMode, { 2 });
                    addModeKnob (ids::pitKey, ids::pitMode, { 3 });
                    addModeKnob (ids::pitScale, ids::pitMode, { 3 });
                    addModeKnob (ids::pitInterval, ids::pitMode, { 3 });
                    addModeKnob (ids::pitBend, ids::pitMode, { 4 });
                    addModeKnob (ids::pitBendTo, ids::pitMode, { 4 });
                    addModeKnob (ids::pitMix, ids::pitMode, { 1, 2, 3, 4 });
                    break;
                case ModuleId::match:
                {
                    auto* go = addHeaderButton ("Match to reference...", 180);
                    go->onClick = [this, go] { showMatchMenu (*go); };
                    compareButton = addHeaderButton ("Hear reference", 150);
                    compareButton->setClickingTogglesState (true);
                    compareButton->setColour (juce::TextButton::buttonOnColourId, accent);
                    compareButton->setToggleState (processor.isComparing(), juce::dontSendNotification);
                    compareButton->setEnabled (matchReferenceFile().existsAsFile());
                    compareButton->setTooltip (compareButton->isEnabled()
                                                   ? "Plays the reference in place of your tone, at the same volume. Click again to go back."
                                                   : "Match to a reference first: this button plays it in place of your tone.");
                    compareButton->onClick = [this] { setCompare (compareButton != nullptr && compareButton->getToggleState()); };
                    if (processor.isComparing()) setCompare (true);   // outro preset: a referencia dele (ou desliga)
                    setVisual (new MatchCurveView (processor, accent), 190, 900);
                    addKnob (ids::matchAmount); addKnob (ids::matchLevel);
                    hint = matchHint();
                    break;
                }
                case ModuleId::special:
                    addModeBox (ids::spcMode);
                    addModeKnob (ids::spcSens, ids::spcMode, { 0, 1, 4, 5 });
                    addModeKnob (ids::spcRise, ids::spcMode, { 0, 5 });
                    addModeKnob (ids::spcAttack, ids::spcMode, { 1 });
                    addModeKnob (ids::spcBody, ids::spcMode, { 3 });
                    addModeKnob (ids::spcBuzz, ids::spcMode, { 4 });
                    addModeKnob (ids::spcCarrier, ids::spcMode, { 6 });
                    addModeKnob (ids::spcFreq, ids::spcMode, { 6 });
                    addModeKnob (ids::spcRatio, ids::spcMode, { 6 });
                    addModeKnob (ids::spcTone, ids::spcMode, { 1, 3, 4, 6 });
                    addModeKnob (ids::spcGlide, ids::spcMode, { 1 });
                    addModeKnob (ids::spcWow, ids::spcMode, { 2 });
                    addModeKnob (ids::spcFlutter, ids::spcMode, { 2 });
                    addModeKnob (ids::spcAge, ids::spcMode, { 2 });
                    addModeKnob (ids::spcNoise, ids::spcMode, { 2 });
                    addModeKnob (ids::spcMix, ids::spcMode, { 2, 3, 4, 5, 6 });
                    addKnob (ids::spcLevel);
                    break;
                case ModuleId::wah:
                    addModeBox (ids::wahMode);
                    addKnob (ids::wahPos);
                    addModeKnob (ids::wahSens, ids::wahMode, { 0, 1 });
                    addModeKnob (ids::wahRate, ids::wahMode, { 1 });
                    addKnob (ids::wahQ); addKnob (ids::wahMix);
                    hint = "Envelope: your picking opens the filter (funk). LFO: sweeps by itself. Fixed: parked wah. Position = pedal start point.";
                    break;
                default: break;
            }
        }

        updateEnablement();
        resized();
        repaint();
    }

    /** Dica do Amp: no canal Capture mostra o estado da captura NAM. */
    juce::String ampHint() const
    {
        if ((int) processor.apvts.getRawParameterValue (ids::ampChannel)->load() != (int) AmpModule::Channel::capture)
            return AmpModule::channelDescription ((int) processor.apvts.getRawParameterValue (ids::ampChannel)->load())
                   + " Master also drives the power amp (with sag).";

        const auto st = processor.getCaptureStatus();
        if (st.loading) return "Loading " + st.file + "...";
        if (st.loaded)
            return "Capture: " + st.file + "  (" + st.description + ", " + juce::String (st.modelRate / 1000.0, 1) + " kHz"
                   + (st.resampling ? ", resampled" : "") + "). Gain = input level, Master = volume. Full-rig captures include the cab: turn Cab off.";
        if (st.error.isNotEmpty()) return "Could not load " + st.file + ": " + st.error + ". Playing the built-in Crunch.";
        return "Load a NAM capture (.nam) of a real amp: thousands are free at tone3000.com. Until then the built-in Crunch plays.";
    }

    juce::String inputHint() const
    {
        const auto st = processor.getReampStatus();
        if (st.loading) return "Reamp: loading the DI...";
        if (st.error.isNotEmpty()) return "Reamp: " + st.error;
        if (st.active)
            return "Reamp: \"" + st.name + "\" plays in a loop (" + juce::String (st.seconds, 1) + " s) instead of the interface input. "
                   "Change knobs, presets, captures and mics and hear it live. Stop it in the Reamp menu.";
        return "Set the input gain so the meter stays in the green/yellow when you play hard. The ME-80 must send the clean (dry) signal over USB. "
               "No guitar at hand? Reamp plays a recorded DI instead.";
    }

    void updateReampButton()
    {
        if (reampButton == nullptr) return;
        const auto st = processor.getReampStatus();
        const bool on = st.active || st.loading;
        reampButton->setToggleState (on, juce::dontSendNotification);
        reampButton->setButtonText (st.loading ? "Loading DI..." : (st.active ? "Reamp: " + st.name : juce::String ("Reamp...")));
    }

    /** Lista os arquivos de uma pasta num menu: subpastas viram submenus. Os ids sao indices em files (+1). */
    static void addFolderItems (juce::PopupMenu& menu, const juce::File& folder, const juce::String& wildcard,
                                std::vector<juce::File>& files, const juce::File& current, int depth = 0)
    {
        if (depth > 4 || ! folder.isDirectory()) return;
        auto dirs = folder.findChildFiles (juce::File::findDirectories, false);
        dirs.sort();
        for (const auto& d : dirs)
        {
            juce::PopupMenu sub;
            addFolderItems (sub, d, wildcard, files, current, depth + 1);
            if (sub.getNumItems() > 0) menu.addSubMenu (d.getFileName(), sub, true, nullptr, current.isAChildOf (d));
        }
        auto list = folder.findChildFiles (juce::File::findFiles, false, wildcard);
        list.sort();
        for (const auto& f : list)
        {
            files.push_back (f);
            menu.addItem ((int) files.size(), f.getFileNameWithoutExtension(), true, f == current);
        }
    }

    static constexpr int kBrowse = 100001, kOpenFolder = 100002, kRemove = 100003;

    void showFolderMenu (juce::Component& target, const juce::String& heading, const juce::File& folder, const juce::String& wildcard,
                         const juce::File& current, const juce::String& emptyText, const juce::String& removeText,
                         std::function<void (const juce::File&)> onPick, std::function<void()> onBrowse, std::function<void()> onRemove)
    {
        GuitarProcessor::ensureUserFolders();
        auto files = std::make_shared<std::vector<juce::File>>();
        juce::PopupMenu menu;
        menu.addSectionHeader (heading);
        addFolderItems (menu, folder, wildcard, *files, current);
        if (files->empty()) menu.addItem (-1, emptyText, false);
        menu.addSeparator();
        menu.addItem (kBrowse, "Browse...");
        menu.addItem (kOpenFolder, "Open folder");
        if (removeText.isNotEmpty()) menu.addItem (kRemove, removeText);
        juce::Component::SafePointer<ParamPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                            [safe, files, folder, onPick, onBrowse, onRemove] (int r)
                            {
                                if (safe == nullptr || r == 0) return;
                                if (r == kBrowse) onBrowse();
                                else if (r == kOpenFolder) folder.startAsProcess();
                                else if (r == kRemove) onRemove();
                                else if (r > 0 && r <= (int) files->size()) onPick ((*files)[(size_t) r - 1]);
                            });
    }

    void afterResourceChange()
    {
        rebuild();
        if (onChainNeedsRepaint) onChainNeedsRepaint();
    }

    void showCaptureMenu (juce::Component& target)
    {
        const juce::File current (processor.getAmpCapturePath());
        showFolderMenu (target, "Documents > BundFx > Captures", GuitarProcessor::getCapturesFolder(), "*.nam", current,
                        "(empty - put .nam files in the Captures folder)", current.getFullPathName().isNotEmpty() ? "Remove capture" : "",
                        [this] (const juce::File& f) { processor.setAmpCapture (f); afterResourceChange(); },
                        [this] { chooseCapture(); },
                        [this] { processor.clearAmpCapture(); afterResourceChange(); });
    }

    void showIrMenu (juce::Component& target)
    {
        const juce::File current (processor.getCabUserIrPath());
        showFolderMenu (target, "Documents > BundFx > IRs", GuitarProcessor::getIrFolder(), "*.wav;*.aif;*.aiff", current,
                        "(empty - put .wav IRs in the IRs folder)", current.getFullPathName().isNotEmpty() ? "Use built-in cabinets" : "",
                        [this] (const juce::File& f) { processor.setCabUserIr (f); afterResourceChange(); },
                        [this] { chooseIr(); },
                        [this] { processor.clearCabUserIr(); afterResourceChange(); });
    }

    void showReampMenu()
    {
        GuitarProcessor::ensureUserFolders();
        const auto st = processor.getReampStatus();
        auto files = std::make_shared<std::vector<juce::File>>();
        juce::PopupMenu menu;
        const juce::File current;
        const auto test = GuitarProcessor::getAppFolder().getChildFile ("DI de teste");
        menu.addSectionHeader ("Documents > BundFx > DI");
        addFolderItems (menu, GuitarProcessor::getDiFolder(), "*.wav;*.aif;*.aiff;*.flac", *files, current);
        const auto mine = files->size();
        if (mine == 0) menu.addItem (-1, "(empty - put clean guitar .wav files here)", false);
        if (test.isDirectory())
        {
            menu.addSectionHeader ("Test DIs");
            addFolderItems (menu, test, "*.wav;*.aif;*.aiff;*.flac", *files, current);
        }
        menu.addSeparator();
        menu.addItem (kBrowse, "Browse...");
        menu.addItem (kOpenFolder, "Open DI folder");
        if (st.active) menu.addItem (kRemove, "Stop reamp (back to the interface input)");
        juce::Component::SafePointer<ParamPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (reampButton),
                            [safe, files] (int r)
                            {
                                if (safe == nullptr || r == 0) return;
                                if (r == kBrowse) safe->chooseDi();
                                else if (r == kOpenFolder) GuitarProcessor::getDiFolder().startAsProcess();
                                else if (r == kRemove) safe->processor.stopReamp();
                                else if (r > 0 && r <= (int) files->size()) safe->processor.startReamp ((*files)[(size_t) r - 1]);
                                safe->updateReampButton();
                            });
    }

    void chooseDi()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a clean guitar recording (DI)", GuitarProcessor::getDiFolder(), "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile()) processor.startReamp (f);
                                  updateReampButton();
                              });
    }

    void timerCallback() override
    {
        if (selection.kind == Selection::Kind::input)
        {
            updateReampButton();
            const auto h = inputHint();
            if (h != hint) { hint = h; repaint(); }
            return;
        }
        if (selection.kind != Selection::Kind::module) return;
        if (selection.module == ModuleId::pitch) { updateHarmonyKeyKnobs(); return; }
        if (selection.module == ModuleId::special) { updateRingKnobs(); return; }
        if (selection.module == ModuleId::match)
        {
            const auto h = matchHint();
            if (h != hint) { hint = h; repaint(); if (onChainNeedsRepaint) onChainNeedsRepaint(); }
            return;
        }
        if (selection.module != ModuleId::amp) return;
        const auto h = ampHint();
        if (h != hint)
        {
            hint = h;
            repaint();
            if (onChainNeedsRepaint) onChainNeedsRepaint();
        }
    }

    //==============================================================================
    // Match (tone match): referencia (guitarra isolada) x este preset tocando um DI seu
    juce::File matchReferenceFile() const
    {
        return juce::File (juce::StringArray::fromTokens (processor.getMatchInfo(), "|", {})[0]);
    }

    /** A/B: a referencia no lugar do seu som (mesmo volume), ou de volta para o seu som. */
    void setCompare (bool on)
    {
        const auto ref = matchReferenceFile();
        if (on && ! ref.existsAsFile()) on = false;
        if (on && processor.getReferenceStatus().file != ref) processor.loadReference (ref);
        processor.setComparing (on);
        if (compareButton != nullptr) compareButton->setToggleState (on, juce::dontSendNotification);
        hint = matchHint();
        repaint();
        if (onChainNeedsRepaint) onChainNeedsRepaint();
    }

    juce::String matchHint() const
    {
        if (processor.isComparing())
        {
            const auto st = processor.getReferenceStatus();
            if (st.loading) return "Loading the reference...";
            if (st.error.isNotEmpty()) return "Could not play the reference: " + st.error;
            return "Hearing the reference at your volume" + juce::String (st.synced ? ", in sync with the Reamp DI" : "")
                   + ". Click \"Hear reference\" again to go back to your tone.";
        }
        if (matchBusy) return "Analysing: playing " + matchDiName + " through this preset and comparing with " + matchRefName + "...";
        if (matchError.isNotEmpty()) return "Could not match: " + matchError;
        tonematch::Curve c;
        if (! processor.getMatchCurve (c))
            return "Load an isolated guitar track (e.g. split with Moises) and a DI of you playing a similar part: the block copies its tone.";
        auto parts = juce::StringArray::fromTokens (processor.getMatchInfo(), "|", {});
        juce::String h = "Matched to " + juce::File (parts[0]).getFileName();
        if (parts.size() >= 4)
            h << " (difference " << juce::String (parts[2].getDoubleValue(), 1) << " dB -> " << juce::String (parts[3].getDoubleValue(), 1) << " dB)";
        return h + ". Changed the amp or cab? Match again.";
    }

    void showMatchMenu (juce::Component& target)
    {
        enum { kChoose = 1, kAgain, kNewDi, kClear, kFolder };
        tonematch::Curve c;
        const bool has = processor.getMatchCurve (c);
        const auto parts = juce::StringArray::fromTokens (processor.getMatchInfo(), "|", {});
        const juce::File lastRef (parts[0]);
        const auto di = matchDi();

        juce::PopupMenu menu;
        menu.addSectionHeader ("Reference: an isolated guitar track (WAV, MP3, FLAC)");
        menu.addItem (kChoose, "Choose a reference and match...", ! matchBusy);
        menu.addItem (kAgain, "Match again with " + (lastRef.getFileName().isNotEmpty() ? lastRef.getFileName() : juce::String ("the same reference")),
                      ! matchBusy && lastRef.existsAsFile());
        menu.addSectionHeader ("Your DI: " + (di.existsAsFile() ? di.getFileName() : juce::String ("not chosen yet")));
        menu.addItem (kNewDi, di.existsAsFile() ? "Choose another DI..." : "Choose a DI...", ! matchBusy);
        menu.addSeparator();
        menu.addItem (kClear, "Clear the match curve", has && ! matchBusy);
        menu.addItem (kFolder, "Open the References folder");
        juce::Component::SafePointer<ParamPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                            [safe, lastRef] (int r)
                            {
                                if (safe == nullptr || r == 0) return;
                                if (r == kChoose) safe->chooseMatchReference();
                                else if (r == kAgain) safe->startMatch (lastRef);
                                else if (r == kNewDi) safe->chooseMatchDi ({});
                                else if (r == kClear) { safe->processor.clearMatchCurve(); safe->matchError = {}; safe->afterResourceChange(); }
                                else if (r == kFolder)
                                {
                                    GuitarProcessor::getReferencesFolder().createDirectory();
                                    GuitarProcessor::getReferencesFolder().startAsProcess();
                                }
                            });
    }

    /** DI do match: o escolhido para isso, senao o que esta no Reamp, senao o da ultima analise. */
    juce::File matchDi() const
    {
        if (matchDiFile.existsAsFile()) return matchDiFile;
        const auto reamp = processor.getReampFile();
        if (reamp.existsAsFile()) return reamp;
        const juce::File last (juce::StringArray::fromTokens (processor.getMatchInfo(), "|", {})[1]);
        return last.existsAsFile() ? last : juce::File();
    }

    void chooseMatchReference()
    {
        const auto folder = GuitarProcessor::getReferencesFolder();
        folder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Choose the reference: an isolated guitar track", folder, "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  if (matchDi().existsAsFile()) startMatch (f);
                                  else chooseMatchDi (f);
                              });
    }

    /** Escolhe o DI; se veio de "Choose a reference", ja comeca a analise. */
    void chooseMatchDi (juce::File thenMatch)
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a DI: you playing clean guitar, a part similar to the reference",
                                                       GuitarProcessor::getDiFolder(), "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, thenMatch] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  matchDiFile = f;
                                  if (thenMatch.existsAsFile()) startMatch (thenMatch);
                                  else
                                  {
                                      const juce::File lastRef (juce::StringArray::fromTokens (processor.getMatchInfo(), "|", {})[0]);
                                      if (lastRef.existsAsFile()) startMatch (lastRef);
                                  }
                              });
    }

    void startMatch (const juce::File& reference)
    {
        const auto di = matchDi();
        if (matchBusy || ! di.existsAsFile()) { if (! di.existsAsFile()) chooseMatchDi (reference); return; }
        matchBusy = true;
        matchError = {};
        matchRefName = reference.getFileName();
        matchDiName = di.getFileName();
        hint = matchHint();
        repaint();

        std::shared_ptr<juce::XmlElement> state (processor.createStateXml().release());
        juce::Component::SafePointer<ParamPanel> safe (this);
        juce::Thread::launch ([safe, state, reference, di]
        {
            GuitarProcessor::ToneMatchResult res;
            juce::AudioBuffer<float> refAudio, diAudio;
            double refRate = 0, diRate = 0;
            juce::String error;
            if (state == nullptr) res.error = "could not read the preset";
            else if (! GuitarProcessor::readAudioFile (reference, refAudio, refRate, error)) res.error = error;
            else if (! GuitarProcessor::readAudioFile (di, diAudio, diRate, error, 120.0)) res.error = error;
            else res = GuitarProcessor::computeToneMatch (*state, diAudio, diRate, refAudio, refRate);
            juce::MessageManager::callAsync ([safe, res, reference, di]
            {
                if (safe != nullptr) safe->matchFinished (res, reference, di);
            });
        });
    }

    void matchFinished (const GuitarProcessor::ToneMatchResult& res, const juce::File& reference, const juce::File& di)
    {
        matchBusy = false;
        if (! res.ok) matchError = res.error;
        else
        {
            processor.setMatchCurve (res.curve, reference.getFullPathName() + "|" + di.getFullPathName() + "|"
                                                    + juce::String (res.before, 2) + "|" + juce::String (res.after, 2));
            if (auto* on = processor.apvts.getParameter (ids::matchOn)) on->setValueNotifyingHost (1.0f);
            if (processor.isComparing() && processor.getReferenceStatus().file != reference) processor.loadReference (reference);
        }
        if (selection.kind == Selection::Kind::module && selection.module == ModuleId::match) rebuild();
        if (onChainNeedsRepaint) onChainNeedsRepaint();
    }

    void chooseCapture()
    {
        const juce::File current (processor.getAmpCapturePath());
        auto start = current.existsAsFile() ? current.getParentDirectory() : GuitarProcessor::getAppFolder().getChildFile ("Captures");
        if (! start.isDirectory()) start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Choose a NAM capture", start, "*.nam");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  processor.setAmpCapture (f);
                                  rebuild();
                                  if (onChainNeedsRepaint) onChainNeedsRepaint();
                              });
    }

    void chooseIr()
    {
        const auto start = juce::File (processor.getCabUserIrPath()).existsAsFile()
                               ? juce::File (processor.getCabUserIrPath()).getParentDirectory()
                               : GuitarProcessor::getIrFolder();
        chooser = std::make_unique<juce::FileChooser> ("Choose a cabinet IR", start, "*.wav;*.aif;*.aiff");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.existsAsFile()) return;
                                  processor.setCabUserIr (f);
                                  rebuild();
                                  if (onChainNeedsRepaint) onChainNeedsRepaint();
                              });
    }

    void tapTempo()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (! taps.isEmpty() && now - taps.getLast() > 2000.0) taps.clear();
        taps.add (now);
        while (taps.size() > 5) taps.remove (0);
        if (taps.size() < 2) return;

        const double avg = (taps.getLast() - taps.getFirst()) / (double) (taps.size() - 1);
        if (baseModule (idModule) == ModuleId::mod)   // tremolos: um ciclo por tempo
        {
            if (auto* param = processor.apvts.getParameter (pid (ids::modRate)))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) (1000.0 / avg)));
                param->endChangeGesture();
            }
            if (onChainNeedsRepaint) onChainNeedsRepaint();
            return;
        }
        if (auto* param = processor.apvts.getParameter (pid (ids::dlyTime)))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) avg));
            param->endChangeGesture();
        }
        if (onChainNeedsRepaint) onChainNeedsRepaint();
    }

    GuitarProcessor& processor;
    Selection selection;
    juce::String title, hint;
    juce::Colour accent = colours::neutral;

    juce::OwnedArray<Knob> knobs;
    Knob* modMixKnob = nullptr;
    juce::TextButton* modTap = nullptr;
    struct ModeKnob { Knob* knob; juce::String modeId; std::vector<int> modes; juce::String id; };
    std::vector<ModeKnob> modeKnobs;
    std::unique_ptr<juce::ComboBox> engineBox;
    std::unique_ptr<APVTS::ComboBoxAttachment> engineAttachment;
    std::unique_ptr<juce::Component> visual;
    int visualMaxHeight = 0, visualMaxWidth = 0;
    bool visualBeside = false;
    juce::OwnedArray<juce::Component> ownedExtras;
    juce::Array<juce::Component*> headerExtras;
    std::unique_ptr<juce::ComboBox> modeBox;
    std::unique_ptr<juce::TextButton> powerToggle;
    std::unique_ptr<APVTS::ComboBoxAttachment> comboAttachment;
    std::unique_ptr<juce::ParameterAttachment> ampModelAttachment;
    std::unique_ptr<APVTS::ButtonAttachment> buttonAttachment, gateAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TextButton* reampButton = nullptr;
    juce::TextButton* compareButton = nullptr;
    juce::Array<double> taps;
    bool matchBusy = false;
    juce::String matchError, matchRefName, matchDiName;
    juce::File matchDiFile;
};

} // namespace timbre
