#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class Prophet06LiteAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit Prophet06LiteAudioProcessorEditor (Prophet06LiteAudioProcessor&);
    ~Prophet06LiteAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using APVTS = Prophet06LiteAudioProcessor::APVTS;

    Prophet06LiteAudioProcessor& processor;
    APVTS& apvts;

    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;

        Knob()
        {
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 18);
            label.setJustificationType (juce::Justification::centred);
        }
    };

    struct Toggle
    {
        juce::ToggleButton button;
    };

    struct Choice
    {
        juce::ComboBox box;
        juce::Label label;
    };

    // OSC 1
    Knob osc1Semi, osc1Fine, osc1Shape;
    Choice osc1Wave;
    Toggle sync;

    // OSC 2
    Knob osc2Semi, osc2Fine, osc2Shape;
    Choice osc2Wave;

    // MIXER
    Knob oscMix, mixSub, mixNoise;
    Choice subShape;
    Choice sawTone;

    // FILTER + core
    Choice filterType, driveMode, hpFilterType;
    Knob filterDrive, hpCutoff, hpResonance, hpEnvAmt, cutoff, resonance, fEnvAmt;

    // ENVS
    Knob fAtk, fDec, fSus, fRel;
    Knob aAtk, aDec, aSus, aRel;
    Knob cardAmt, cardWarmth, cardFiltVar, cardEnvVar, cardCircuit;
    Toggle voiceCard, body;
    Choice envCurve;

    // MOD ENV (ENV 3)
    Choice modDest;
    Knob modAmt, modVel;
    Knob mAtk, mDec, mSus, mRel;

    // LFO
    Knob lfoRate, lfoAmount;
    Choice lfoShape, lfoDest, lfoTempoDivision;
    Toggle lfoKeySync, lfoTempoSync;

    // WHEELS
    Knob pitchWheel, modWheel;
    Choice pitchBendRange, modWheelDest;

    // GLOBAL
    Knob slop, panSpread, volume;
    Toggle panWide;
    Choice slopMode;

    // attachments
    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderAtt;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonAtt;
    std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> comboAtt;

    void bind (Knob& k, const juce::String& paramID, const juce::String& text);
    void bind (Toggle& t, const juce::String& paramID, const juce::String& text);
    void bind (Choice& c, const juce::String& paramID, const juce::String& text);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Prophet06LiteAudioProcessorEditor)
};
