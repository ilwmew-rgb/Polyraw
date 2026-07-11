#include "PluginEditor.h"

static constexpr int PAD = 12;

Prophet06LiteAudioProcessorEditor::Prophet06LiteAudioProcessorEditor (Prophet06LiteAudioProcessor& p)
: AudioProcessorEditor (&p), processor (p), apvts (p.getAPVTS())
{
    setSize (980, 920);

    auto styleKnob = [] (juce::Slider& s)
    {
        s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colours::red);
        s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        s.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff1f2a30));
        s.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff2a2a2a));
    };

    auto styleCombo = [] (juce::ComboBox& box)
    {
        box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff141414));
        box.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff2a2a2a));
        box.setColour (juce::ComboBox::textColourId, juce::Colours::white);
        box.setColour (juce::ComboBox::arrowColourId, juce::Colours::white);
    };

    // Bind OSCs
    bind (osc1Semi,  "osc1Semi",  "OSC1 Freq");
    bind (osc1Fine,  "osc1Fine",  "Fine Tune");
    bind (osc1Wave,  "osc1Wave",  "OSC1 Wave");
    osc1Wave.box.clear();
    osc1Wave.box.addItem ("Sawtooth",  1);
    osc1Wave.box.addItem ("Saw + Tri", 2);
    osc1Wave.box.addItem ("Triangle",  3);
    osc1Wave.box.addItem ("Square",    4);
    bind (osc1Shape, "osc1Shape", "Shape Mod");
    bind (sync,      "sync",      "SYNC");

    bind (osc2Semi,  "osc2Semi",  "OSC2 Freq");
    bind (osc2Fine,  "osc2Fine",  "OSC2 Fine");
    bind (osc2Wave,  "osc2Wave",  "OSC2 Wave");
    osc2Wave.box.clear();
    osc2Wave.box.addItem ("Sawtooth",  1);
    osc2Wave.box.addItem ("Saw + Tri", 2);
    osc2Wave.box.addItem ("Triangle",  3);
    osc2Wave.box.addItem ("Square",    4);
    bind (osc2Shape, "osc2Shape", "Shape Mod");

    // Mixer + globals
    bind (oscMix,    "oscMix",    "OSC Mix");
    bind (mixSub,    "mixSub",    "Sub Oct");
    bind (subShape,  "subShape",  "Sub Shape");
    subShape.box.clear();
    subShape.box.addItem ("Sine",     1);
    subShape.box.addItem ("Triangle", 2);
    subShape.box.addItem ("Square",   3);
    subShape.box.addItem ("Round Sq", 4);

    bind (mixNoise,  "mixNoise",  "NOISE");

    bind (slop,      "slop",      "OSC Slop");
    bind (slopMode,  "slopMode",  "Slop Mode");
    slopMode.box.clear();
    slopMode.box.addItem ("Classic",     1);
    slopMode.box.addItem ("P06 Soft",    2);
    slopMode.box.addItem ("Rev2 DCO",    3);
    slopMode.box.addItem ("Vintage VCO", 4);
    slopMode.box.addItem ("Rev2 Slop",   5);

    bind (panSpread, "panspread", "Pan");
    bind (panWide,   "panWide",   "Wide");
    bind (volume,    "volume",    "Vol");

    // Filter type selector
    bind (filterType, "filterType", "Filter");
    filterType.box.clear();
    filterType.box.addItem ("ZDF", 1);
    filterType.box.addItem ("SVF", 2);
    filterType.box.addItem ("P06", 3);

    bind (sawTone, "sawTone", "Saw Color");
    sawTone.box.clear();
    sawTone.box.addItem ("Classic", 1);
    sawTone.box.addItem ("Creamy",  2);
    sawTone.box.addItem ("Creamy 2", 3);
    sawTone.box.addItem ("Creamy 4", 4);

    // Filter + envs
    bind (hpCutoff,    "hpCutoff",    "HP Cut");
    bind (hpResonance, "hpResonance", "HP Res");
    bind (hpEnvAmt,    "hpEnvAmt",    "HP Env");
    bind (cutoff,    "cutoff",    "LP Cut");
    bind (resonance, "resonance", "LP Res");
    bind (fEnvAmt,   "fenvamt",   "LP Env");
    bind (filterDrive, "filterDrive", "Drive");
    bind (driveMode, "driveMode", "Drive Mode");
    driveMode.box.clear();
    driveMode.box.addItem ("Animated",  1);
    driveMode.box.addItem ("Push",      2);
    driveMode.box.addItem ("Anim Push", 3);

    bind (hpFilterType, "hpFilterType", "HP Type");
    hpFilterType.box.clear();
    hpFilterType.box.addItem ("Sweet SVF", 1);
    hpFilterType.box.addItem ("P06 ZDF",   2);
    hpFilterType.box.addItem ("ZDF Bloom", 3);
    hpFilterType.box.addItem ("ZDF Peak",  4);

    bind (fAtk, "fAtk", "F A");
    bind (fDec, "fDec", "F D");
    bind (fSus, "fSus", "F S");
    bind (fRel, "fRel", "F R");

    bind (aAtk, "aAtk", "A A");
    bind (aDec, "aDec", "A D");
    bind (aSus, "aSus", "A S");
    bind (aRel, "aRel", "A R");
    bind (cardAmt,     "cardAmt",     "Card Amt");
    bind (cardWarmth,  "cardWarmth",  "Warmth");
    bind (cardFiltVar, "cardFiltVar", "Filt Var");
    bind (cardEnvVar,  "cardEnvVar",  "Env Var");
    bind (cardCircuit, "cardCircuit", "Circuit");
    bind (voiceCard, "voiceCard", "Voice Card");
    bind (body,      "body",      "Body");

    bind (envCurve, "envCurve", "Env Curve");
    envCurve.box.clear();
    envCurve.box.addItem ("Default",   1);
    envCurve.box.addItem ("1 Rev2",    2);
    envCurve.box.addItem ("2 P06",     3);
    envCurve.box.addItem ("3 P08 Snap", 4);
    envCurve.box.addItem ("4 P08 Punch", 5);
    envCurve.box.addItem ("5 Old JUCE", 6);

    // Mod Env (Env3)
    bind (modDest, "modDest", "Destination");
    modDest.box.clear();
    modDest.box.addItem ("Osc1 Pitch",    1);
    modDest.box.addItem ("Osc2 Pitch",    2);
    modDest.box.addItem ("Osc1+2 Pitch",  3);
    modDest.box.addItem ("Osc1 Shape",    4);
    modDest.box.addItem ("Osc2 Shape",    5);
    modDest.box.addItem ("Filter Cutoff", 6);
    modDest.box.addItem ("Noise",         7);
    
    bind (modAmt,  "modAmt",  "Amount");
    bind (modVel,  "modVel",  "Velocity");

    bind (mAtk, "mAtk", "Attack");
    bind (mDec, "mDec", "Decay");
    bind (mSus, "mSus", "Sustain");
    bind (mRel, "mRel", "Release");

    // LFO
    bind (lfoRate,   "lfoRate",   "Rate");
    bind (lfoAmount, "lfoAmount", "Amount");

    bind (lfoShape, "lfoShape", "Shape");
    lfoShape.box.clear();
    lfoShape.box.addItem ("Triangle",  1);
    lfoShape.box.addItem ("Saw",       2);
    lfoShape.box.addItem ("Rev Saw",   3);
    lfoShape.box.addItem ("Square",    4);
    lfoShape.box.addItem ("S&H",       5);
    lfoShape.box.addItem ("Random",    6);

    bind (lfoDest, "lfoDest", "Dest");
    lfoDest.box.clear();
    lfoDest.box.addItem ("Off",           1);
    lfoDest.box.addItem ("Osc 1+2 Pitch", 2);
    lfoDest.box.addItem ("Osc 2 Pitch",   3);
    lfoDest.box.addItem ("Filter",        4);
    lfoDest.box.addItem ("Amp",           5);
    lfoDest.box.addItem ("Osc Shape",     6);

    bind (lfoTempoDivision, "lfoTempoDivision", "Tempo Div");
    lfoTempoDivision.box.clear();
    lfoTempoDivision.box.addItem ("4 Bars", 1);
    lfoTempoDivision.box.addItem ("2 Bars", 2);
    lfoTempoDivision.box.addItem ("1 Bar",  3);
    lfoTempoDivision.box.addItem ("1/2",    4);
    lfoTempoDivision.box.addItem ("1/4",    5);
    lfoTempoDivision.box.addItem ("1/8",    6);
    lfoTempoDivision.box.addItem ("1/16",   7);
    lfoTempoDivision.box.addItem ("1/32",   8);
    lfoTempoDivision.box.addItem ("1/64",   9);

    bind (lfoKeySync,   "lfoKeySync",   "Key Sync");
    bind (lfoTempoSync, "lfoTempoSync", "Tempo Sync");

    // Wheels
    bind (pitchWheel, "pitchWheel", "Pitch");
    bind (modWheel,   "modWheel",   "Mod");

    bind (pitchBendRange, "pitchBendRange", "PB Range");
    pitchBendRange.box.clear();
    pitchBendRange.box.addItem ("2 Semi",  1);
    pitchBendRange.box.addItem ("3 Semi",  2);
    pitchBendRange.box.addItem ("5 Semi",  3);
    pitchBendRange.box.addItem ("7 Semi",  4);
    pitchBendRange.box.addItem ("12 Semi", 5);

    bind (modWheelDest, "modWheelDest", "MW Dest");
    modWheelDest.box.clear();
    modWheelDest.box.addItem ("LFO Amount",    1);
    modWheelDest.box.addItem ("Filter Cutoff", 2);
    modWheelDest.box.addItem ("Osc Pitch",     3);
    modWheelDest.box.addItem ("Osc Shape",     4);

    // Style knobs
    for (auto* c : getChildren())
        if (auto* s = dynamic_cast<juce::Slider*> (c))
            styleKnob (*s);

    // Style combo boxes
    styleCombo (filterType.box);
    styleCombo (envCurve.box);
    styleCombo (subShape.box);
    styleCombo (sawTone.box);
    styleCombo (slopMode.box);
    styleCombo (driveMode.box);
    styleCombo (hpFilterType.box);
    styleCombo (modDest.box);
    styleCombo (lfoShape.box);
    styleCombo (lfoDest.box);
    styleCombo (lfoTempoDivision.box);
    styleCombo (pitchBendRange.box);
    styleCombo (modWheelDest.box);
}

void Prophet06LiteAudioProcessorEditor::bind (Knob& k, const juce::String& paramID, const juce::String& text)
{
    addAndMakeVisible (k.slider);
    addAndMakeVisible (k.label);

    k.label.setText (text, juce::dontSendNotification);
    k.label.setColour (juce::Label::textColourId, juce::Colours::white);
    k.label.setJustificationType (juce::Justification::centred);

    sliderAtt.push_back (std::make_unique<APVTS::SliderAttachment> (apvts, paramID, k.slider));
}

void Prophet06LiteAudioProcessorEditor::bind (Toggle& t, const juce::String& paramID, const juce::String& text)
{
    addAndMakeVisible (t.button);
    t.button.setButtonText (text);
    t.button.setColour (juce::ToggleButton::textColourId, juce::Colours::white);

    buttonAtt.push_back (std::make_unique<APVTS::ButtonAttachment> (apvts, paramID, t.button));
}

void Prophet06LiteAudioProcessorEditor::bind (Choice& c, const juce::String& paramID, const juce::String& text)
{
    addAndMakeVisible (c.box);
    addAndMakeVisible (c.label);

    c.label.setText (text, juce::dontSendNotification);
    c.label.setColour (juce::Label::textColourId, juce::Colours::white);
    c.label.setJustificationType (juce::Justification::centredLeft);

    comboAtt.push_back (std::make_unique<APVTS::ComboBoxAttachment> (apvts, paramID, c.box));
}

void Prophet06LiteAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff101010));

    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.setFont (18.0f);
    g.drawText ("Prophet 06 / Rev2 | Rev2 OSCs + Mixer + HPF + ZDF/SVF/P06 LPF | LFO + Wheels | Env 3",
                PAD, 6, getWidth() - 2 * PAD, 26, juce::Justification::centredLeft);

    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawLine ((float) PAD, 36.0f, (float) (getWidth() - PAD), 36.0f, 1.0f);

    auto section = [&] (int x, int y, int w, int h, const juce::String& title)
    {
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRoundedRectangle ((float) x, (float) y, (float) w, (float) h, 12.0f);

        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.setFont (14.0f);
        g.drawText (title, x + 12, y + 8, w - 24, 18, juce::Justification::left);
    };

    const int halfW = (getWidth() - 3 * PAD) / 2;

    section (PAD, 44,  getWidth() - 2 * PAD, 205, "Rev2 Oscillators + Mixer");
    section (PAD, 258, getWidth() - 2 * PAD, 108, "Drive + High-Pass + Low-Pass Filter");
    section (PAD, 374, getWidth() - 2 * PAD, 148, "Envelope 3 (Mod Env)");

    section (PAD, 532, halfW, 132, "LFO");
    section (PAD + halfW + PAD, 532, halfW, 132, "Wheels");

    section (PAD, 674, halfW, 226, "Filter Envelope");
    section (PAD + halfW + PAD, 674, halfW, 226, "Amp Envelope");
}

void Prophet06LiteAudioProcessorEditor::resized()
{
    auto placeKnob = [] (Knob& k, int x, int y, int size)
    {
        k.label.setBounds  (x, y - 18, size, 18);
        k.slider.setBounds (x, y, size, size);
    };

    auto placeChoice = [] (Choice& c, int x, int y, int w)
    {
        c.label.setBounds (x, y - 16, w, 18);
        c.box.setBounds   (x, y + 8, w, 26);
    };

    const int knob = 66;
    const int gap  = 10;

    //==================== OSC SECTION =====================
    int x = PAD + 16;
    int y = 78;

    placeKnob (osc1Semi,  x, y, knob); x += knob + gap;
    placeKnob (osc1Fine,  x, y, knob); x += knob + gap;
    placeChoice (osc1Wave, x, y + 4, 108); x += 120;
    placeKnob (osc1Shape, x, y, knob); x += knob + gap;

    sync.button.setBounds (x, y + 24, 72, 24);
    x += 82;

    placeKnob (mixSub,    x, y, knob); x += knob + gap;
    placeChoice (subShape, x, y + 4, 96); x += 106;
    placeKnob (mixNoise,  x, y, knob); x += knob + gap;
    placeKnob (panSpread, x, y, knob); x += knob + gap;
    panWide.button.setBounds (x, y + 22, 68, 24);
    x += 76;
    placeKnob (volume,    x, y, knob);

    // Row 2: OSC 2 + oscillator mix and tone
    x = PAD + 16;
    y = 78 + knob + 28;

    placeKnob (osc2Semi,  x, y, knob); x += knob + gap;
    placeKnob (osc2Fine,  x, y, knob); x += knob + gap;
    placeChoice (osc2Wave, x, y + 4, 108); x += 120;
    placeKnob (osc2Shape, x, y, knob); x += knob + gap;
    placeKnob (oscMix,    x, y, knob); x += knob + gap;

    placeKnob (slop,      x, y, knob); x += knob + gap;
    slopMode.label.setBounds (x, y - 16, 104, 18);
    slopMode.box.setBounds   (x, y + 8, 112, 26);
    x += 122;

    sawTone.label.setBounds (x, y - 16, 104, 18);
    sawTone.box.setBounds   (x, y + 8, 112, 26);

    //==================== FILTER SECTION =====================
    x = PAD + 16;
    y = 286;
    const int filterKnob = 56;
    const int filterGap = 3;

    filterType.label.setBounds (x, y - 2, 40, 26);
    filterType.box.setBounds   (x + 44, y - 2, 76, 28);

    x += 126;
    sawTone.label.setBounds (x, y - 2, 62, 26);
    sawTone.box.setBounds   (x + 66, y - 2, 88, 28);

    x += 164;
    placeKnob (filterDrive, x, y, 58); x += 64;
    driveMode.label.setBounds (x, y - 16, 82, 18);
    driveMode.box.setBounds   (x, y + 5, 88, 26);
    x += 94;
    hpFilterType.label.setBounds (x, y - 16, 68, 18);
    hpFilterType.box.setBounds   (x, y + 5, 88, 26);
    x += 94;
    placeKnob (hpCutoff,    x, y, filterKnob); x += filterKnob + filterGap;
    placeKnob (hpResonance, x, y, filterKnob); x += filterKnob + filterGap;
    placeKnob (hpEnvAmt,    x, y, filterKnob); x += filterKnob + filterGap + 8;
    placeKnob (cutoff,      x, y, filterKnob); x += filterKnob + filterGap;
    placeKnob (resonance,   x, y, filterKnob); x += filterKnob + filterGap;
    placeKnob (fEnvAmt,     x, y, filterKnob);

    //==================== MOD ENV SECTION =====================
    const int rowH = 26;

    modDest.label.setBounds (PAD + 20, 396, 120, rowH);
    modDest.box.setBounds   (PAD + 140, 394, 260, 30);

    x = PAD + 420;
    y = 405;
    placeKnob (modAmt, x, y, 72); x += 72 + gap;
    placeKnob (modVel, x, y, 72);

    x = PAD + 16;
    y = 448;
    placeKnob (mAtk, x + 0*(knob+gap), y, knob);
    placeKnob (mDec, x + 1*(knob+gap), y, knob);
    placeKnob (mSus, x + 2*(knob+gap), y, knob);
    placeKnob (mRel, x + 3*(knob+gap), y, knob);

    //==================== LFO SECTION =====================
    const int halfW = (getWidth() - 3 * PAD) / 2;

    x = PAD + 16;
    y = 558;

    placeKnob (lfoRate,   x, y, 72); x += 72 + gap;
    placeKnob (lfoAmount, x, y, 72); x += 72 + gap + 8;

    lfoShape.label.setBounds (x, y - 5, 50, 22);
    lfoShape.box.setBounds   (x, y + 15, 100, 26);

    lfoDest.label.setBounds (x, y + 46, 50, 22);
    lfoDest.box.setBounds   (x, y + 66, 100, 26);

    x += 110;
    lfoTempoDivision.label.setBounds (x, y - 5, 80, 22);
    lfoTempoDivision.box.setBounds   (x, y + 15, 100, 26);

    lfoKeySync.button.setBounds   (x, y + 50, 100, 22);
    lfoTempoSync.button.setBounds (x, y + 72, 100, 22);

    //==================== WHEELS SECTION =====================
    x = PAD + halfW + PAD + 16;
    y = 558;

    placeKnob (pitchWheel, x, y, 72); x += 72 + gap;
    placeKnob (modWheel,   x, y, 72); x += 72 + gap + 8;

    pitchBendRange.label.setBounds (x, y - 5, 80, 22);
    pitchBendRange.box.setBounds   (x, y + 15, 100, 26);

    modWheelDest.label.setBounds (x, y + 46, 80, 22);
    modWheelDest.box.setBounds   (x, y + 66, 100, 26);

    //==================== FILTER + AMP ENVELOPES =====================
    envCurve.label.setBounds (getWidth() / 2 - 58, 650, 116, 20);
    envCurve.box.setBounds   (getWidth() / 2 - 58, 672, 116, 28);

    x = PAD + 16;
    y = 710;
    placeKnob (fAtk, x + 0*(knob+gap), y, knob);
    placeKnob (fDec, x + 1*(knob+gap), y, knob);
    placeKnob (fSus, x + 2*(knob+gap), y, knob);
    placeKnob (fRel, x + 3*(knob+gap), y, knob);

    x = PAD + halfW + PAD + 16;
    placeKnob (aAtk, x + 0*(knob+gap), y, knob);
    placeKnob (aDec, x + 1*(knob+gap), y, knob);
    placeKnob (aSus, x + 2*(knob+gap), y, knob);
    placeKnob (aRel, x + 3*(knob+gap), y, knob);

    x = PAD + 16;
    y = 824;
    const int smallKnob = 62;
    const int smallGap = 12;
    placeKnob (cardAmt,     x, y, smallKnob); x += smallKnob + smallGap;
    placeKnob (cardWarmth,  x, y, smallKnob); x += smallKnob + smallGap;
    placeKnob (cardFiltVar, x, y, smallKnob); x += smallKnob + smallGap;
    placeKnob (cardEnvVar,  x, y, smallKnob); x += smallKnob + smallGap;
    placeKnob (cardCircuit, x, y, smallKnob);

    voiceCard.button.setBounds (PAD + halfW + PAD + 22, 822, 116, 22);
    body.button.setBounds      (PAD + halfW + PAD + 22, 846, 116, 22);
}
