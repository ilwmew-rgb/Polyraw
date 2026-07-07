#include "PluginProcessor.h"
#include "PluginEditor.h"

//==================== Voice ====================
Prophet06LiteAudioProcessor::Voice::Voice()
{
    rng.setSeedRandomly();
    ampEnv.setStyle (AnalogEnvelope::Style::Amp);
    filterEnv.setStyle (AnalogEnvelope::Style::Filter);
    modEnv.setStyle (AnalogEnvelope::Style::Mod);

    // Tiny per-voice cutoff calibration (hardware tolerances vibe)
    cutoffCalSemis = (rng.nextFloat() * 2.0f - 1.0f) * 0.08f;
    voiceCardCutoffSemis = (rng.nextFloat() * 2.0f - 1.0f) * 1.35f;
    voiceCardResOffset = (rng.nextFloat() * 2.0f - 1.0f) * 0.060f;
    voiceCardOscTilt = (rng.nextFloat() * 2.0f - 1.0f) * 0.095f;
    voiceCardAmpTrim = 0.910f + rng.nextFloat() * 0.180f;
    voiceCardStereoTilt = (rng.nextFloat() * 2.0f - 1.0f) * 0.075f;
    voiceCardEnvScale = 0.875f + rng.nextFloat() * 0.250f;
    voiceCardCircuitDrive = 0.28f + rng.nextFloat() * 0.54f;
    voiceCardTone = rng.nextFloat() * 2.0f - 1.0f;
    voiceCardAnalogSkew = rng.nextFloat() * 2.0f - 1.0f;
    voiceCardAnalogWarmth = rng.nextFloat() * 2.0f - 1.0f;
}

bool Prophet06LiteAudioProcessor::Voice::canPlaySound (juce::SynthesiserSound* s)
{
    return dynamic_cast<SimpleSound*> (s) != nullptr;
}

void Prophet06LiteAudioProcessor::Voice::setSampleRate (double sr)
{
    sampleRate = sr;

    osc1.setSampleRate (sr);
    osc2.setSampleRate (sr);

    // ZDF filter runs at 2x internally
    filterZDF.setSampleRate (sr * 2.0);
    filterZDF.setFeedbackHpHz (90.0f);
    filterP06.setSampleRate (sr * 2.0);
    filterP06.setFeedbackDcHz (14.0f);

    // SVF filters at 2x sample rate for oversampling
    svf1.setSampleRate (sr * 2.0);
    svf2.setSampleRate (sr * 2.0);

    filterEnv.setSampleRate (sr);
    ampEnv.setSampleRate (sr);
    modEnv.setSampleRate (sr);

    driftSlew = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.05)); // ~50ms

    cutoffSmoothHz = 1200.0f;
    driveBodyCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 95.0f / (float) sampleRate);
    outputBodyCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 170.0f / (float) sampleRate);
    noteOnFadeInc = 1.0f / juce::jmax (1.0f, (float) sampleRate * 0.0022f);
    voiceCarryFadeDec = 1.0f / juce::jmax (1.0f, (float) sampleRate * 0.0035f);

    // Modulation smoothing (~15ms for zipper-free modulation)
    modSmoothCoeff = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.015));
}

void Prophet06LiteAudioProcessor::Voice::setParams (
    float o1Semi, float o1Shape, float o1PW, bool oSync,
    float o2Semi, float o2Fine, float o2Shape_, float o2PW_, bool o2LF, bool o2KB,
    float m1, float m2, float mSub, float mNoise,
    float cutoffHz, float res01, float fEnvAmt01,
    const juce::ADSR::Parameters& fAdsr,
    const juce::ADSR::Parameters& aAdsr,
    ModEnvDest mDest, float mAmt, float mVelAmt,
    const juce::ADSR::Parameters& mAdsr,
    float slop, float mGain01,
    float filterDrive,
    DriveMode driveMode_,
    bool voiceCardOn,
    bool bodyOn,
    float cardAmount,
    float cardWarmth,
    float cardFilterVar,
    float cardEnvVar,
    float cardCircuit,
    FilterType filterType,
    float pitchBend,
    float lfoVal,
    LFODest lfoDst,
    float lfoAmt,
    float modWheelVal,
    ModWheelDest modWheelDst,
    SlopMode slopMode_,
    SubShape subShape_,
    SawTone sawTone_,
    EnvCurve envCurve
)
{
    osc1Semi = o1Semi;
    osc1Shape = o1Shape;
    osc1PW = o1PW;
    oscSync = oSync;

    osc2Semi = o2Semi;
    osc2FineCents = o2Fine;
    osc2Shape = o2Shape_;
    osc2PW = o2PW_;
    osc2LowFreq = o2LF;
    osc2Keyboard = o2KB;

    mixOsc1 = m1;
    mixOsc2 = m2;
    mixSub  = mSub;
    mixNoise = mNoise;
    subShape = subShape_;
    sawTone = sawTone_;

    cutoffBaseHz   = cutoffHz;
    resonance01    = res01;
    filterEnvAmt01 = fEnvAmt01;

    modDest = mDest;
    modAmount = clampf (mAmt, -1.0f, 1.0f);
    modVelAmt = clampf (mVelAmt, -1.0f, 1.0f);
    modEnv.setParameters (mAdsr);

    slop01 = slop;
    masterGain01 = mGain01;
    filterDrive01 = clampf (filterDrive, 0.0f, 1.0f);
    driveMode = driveMode_;
    voiceCardEnabled = voiceCardOn;
    bodyEnabled = bodyOn;
    voiceCardAmount = clampf (cardAmount, 0.0f, 1.0f);
    voiceCardWarmth = clampf (cardWarmth, 0.0f, 1.0f);
    voiceCardFilterVar = clampf (cardFilterVar, 0.0f, 1.0f);
    voiceCardEnvVar = clampf (cardEnvVar, 0.0f, 1.0f);
    voiceCardCircuit = clampf (cardCircuit, 0.0f, 1.0f);
    if (filterDrive01 <= 0.00001f)
    {
        smoothedFilterDrive01 = 0.0f;
        driveBodyState = 0.0f;
    }
    if (! bodyEnabled)
        outputBodyState = 0.0f;

    currentFilterType = filterType;

    // Pitch bend & LFO
    pitchBendSemis = pitchBend;
    lfoValue = lfoVal;
    lfoDest = lfoDst;
    lfoAmount = lfoAmt;

    // Mod wheel
    modWheelValue = modWheelVal;
    modWheelDest = modWheelDst;
    slopMode = slopMode_;

    filterEnv.setParameters (fAdsr);
    ampEnv.setParameters (aAdsr);
    filterEnv.setCurve (envCurve);
    ampEnv.setCurve (envCurve);
    modEnv.setCurve (envCurve);

    // Set resonance for ZDF filter
    const float cardDepth = voiceCardEnabled ? voiceCardAmount : 0.0f;
    const float effectiveResonance = clampf (resonance01 + voiceCardResOffset * cardDepth, 0.0f, 1.0f);
    filterZDF.setResonance01 (effectiveResonance);
    filterP06.setResonance01 (effectiveResonance);

    // Set resonance for SVF filters
    svf1.setResonance01 (effectiveResonance);
    svf2.setResonance01 (effectiveResonance * 0.5f);

    osc1.setShape (osc1Shape);
    osc1.setPulseWidth (osc1PW);
    osc1.setSawTone (sawTone);

    osc2.setShape (osc2Shape);
    osc2.setPulseWidth (osc2PW);
    osc2.setSawTone (sawTone);
}

void Prophet06LiteAudioProcessor::Voice::updateDriftTarget()
{
    const float maxDrift = 7.0f * slop01;
    driftTargetCents = (rng.nextFloat() * 2.0f - 1.0f) * maxDrift;
}

void Prophet06LiteAudioProcessor::Voice::updateAnalogDriftTargets()
{
    const float depth = slop01;
    const float modeScale = [&]()
    {
        switch (slopMode)
        {
            case SlopMode::Classic: return 1.0f;
            case SlopMode::Prophet: return 2.4f;
            case SlopMode::Rev2:    return 1.35f;
            case SlopMode::Vintage: return 1.84f;
        }

        return 1.0f;
    }();

    const float maxDrift = 10.0f * depth * modeScale;
    osc1DriftTargetCents = (rng.nextFloat() * 2.0f - 1.0f) * maxDrift;
    osc2DriftTargetCents = (rng.nextFloat() * 2.0f - 1.0f) * maxDrift;
}

void Prophet06LiteAudioProcessor::Voice::startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int)
{
    if (isVoiceActive() && voiceCarryFade <= 0.0001f)
    {
        voiceCarryL = lastVoiceOutL;
        voiceCarryR = lastVoiceOutR;
        voiceCarryFade = 1.0f;
    }

    midiNote = midiNoteNumber;
    noteHz = midiNoteToHz (midiNoteNumber);
    velocity01 = clampf (velocity, 0.0f, 1.0f);

    pan = getNextPan ? getNextPan() : 0.0f;

    baseDetuneCents = (rng.nextFloat() * 2.0f - 1.0f) * (10.0f * slop01);
    osc1VoiceCents = (rng.nextFloat() * 2.0f - 1.0f) * (5.0f + 9.0f * slop01);
    osc2VoiceCents = (rng.nextFloat() * 2.0f - 1.0f) * (6.0f + 12.0f * slop01);

    osc1.reset (rng.nextFloat());
    osc2.reset (rng.nextFloat());
    subPhase = osc1.phase * 0.5f;

    const float cardOscAmount = (voiceCardEnabled ? voiceCardAmount : 0.0f) * 0.28f;
    osc1.setAnalogCharacter (0.32f + 0.20f * slop01 + cardOscAmount,
                             clampf (rng.nextFloat() * 2.0f - 1.0f + voiceCardAnalogSkew * cardOscAmount, -1.0f, 1.0f),
                             clampf (rng.nextFloat() * 2.0f - 1.0f + voiceCardAnalogWarmth * cardOscAmount, -1.0f, 1.0f));
    osc2.setAnalogCharacter (0.34f + 0.22f * slop01 + cardOscAmount,
                             clampf (rng.nextFloat() * 2.0f - 1.0f - voiceCardAnalogSkew * cardOscAmount, -1.0f, 1.0f),
                             clampf (rng.nextFloat() * 2.0f - 1.0f + voiceCardAnalogWarmth * cardOscAmount, -1.0f, 1.0f));

    driftCents = 0.0f;
    osc1DriftCents = 0.0f;
    osc2DriftCents = 0.0f;
    driftSampleCounter = 0;

    slopPhaseA = rng.nextFloat();
    slopPhaseB = rng.nextFloat();
    slopPhaseC = rng.nextFloat();
    slopRateA = 0.025f + rng.nextFloat() * 0.095f;
    slopRateB = 0.055f + rng.nextFloat() * 0.180f;
    slopRateC = 0.010f + rng.nextFloat() * 0.045f;

    updateDriftTarget();
    updateAnalogDriftTargets();

    // Reset both filters
    filterZDF.reset();
    filterP06.reset();
    svf1.reset();
    svf2.reset();
    driveBodyState = 0.0f;
    outputBodyState = 0.0f;
    noteOnFade = 0.0f;

    filterEnv.reset();
    ampEnv.reset();
    modEnv.reset();

    filterEnv.noteOn();
    ampEnv.noteOn();
    modEnv.noteOn();
}

void Prophet06LiteAudioProcessor::Voice::stopNote (float, bool allowTailOff)
{
    filterEnv.noteOff();
    ampEnv.noteOff();
    modEnv.noteOff();

    if (! allowTailOff)
    {
        voiceCarryL = lastVoiceOutL;
        voiceCarryR = lastVoiceOutR;
        voiceCarryFade = 1.0f;
        clearCurrentNote();
    }
}

void Prophet06LiteAudioProcessor::Voice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    if (! isVoiceActive())
        return;

    auto* outL = outputBuffer.getWritePointer (0, startSample);
    auto* outR = outputBuffer.getNumChannels() > 1 ? outputBuffer.getWritePointer (1, startSample) : nullptr;

    float gL = 1.0f, gR = 1.0f;
    panGains (pan, gL, gR);

    const int driftUpdateIntervalSamples = (int) juce::jlimit (1200.0, 12000.0,
        (double) (sampleRate * lerpf (0.25f, 0.08f, slop01)));

    // Env3 scaling (safe, musical)
    constexpr float modPitchMaxSemis   = 24.0f;
    constexpr float modCutoffMaxSemis  = 48.0f;
    constexpr float modShapeMax        = 0.35f;
    constexpr float modNoiseMax        = 1.0f;

    // LFO scaling
    constexpr float lfoPitchMaxSemis   = 12.0f;  // ±1 octave max for vibrato
    constexpr float lfoCutoffMaxSemis  = 36.0f;  // ±3 octaves for filter wobble
    constexpr float lfoAmpMax          = 1.0f;   // Tremolo depth
    constexpr float lfoShapeMax        = 0.5f;   // Shape modulation

    // Fast enough for snappy filter envelopes, still smooth for knob moves.
    const float cutoffSlew = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.004));
    const float twoPi = (float) juce::MathConstants<double>::twoPi;

    for (int i = 0; i < numSamples; ++i)
    {
        if (driftSampleCounter++ >= driftUpdateIntervalSamples)
        {
            driftSampleCounter = 0;
            updateDriftTarget();
            updateAnalogDriftTargets();
        }

        driftCents += (driftTargetCents - driftCents) * driftSlew;
        osc1DriftCents += (osc1DriftTargetCents - osc1DriftCents) * driftSlew;
        osc2DriftCents += (osc2DriftTargetCents - osc2DriftCents) * driftSlew;

        slopPhaseA += slopRateA / (float) sampleRate;
        slopPhaseB += slopRateB / (float) sampleRate;
        slopPhaseC += slopRateC / (float) sampleRate;

        if (slopPhaseA >= 1.0f) slopPhaseA -= 1.0f;
        if (slopPhaseB >= 1.0f) slopPhaseB -= 1.0f;
        if (slopPhaseC >= 1.0f) slopPhaseC -= 1.0f;

        const float wobbleA = std::sin (twoPi * slopPhaseA);
        const float wobbleB = std::sin (twoPi * slopPhaseB);
        const float wobbleC = std::sin (twoPi * slopPhaseC);

        float osc1SlopCents = baseDetuneCents + driftCents;
        float osc2SlopCents = baseDetuneCents + driftCents;
        float slopShapeMod = 0.0f;
        float slopPW1Mod = 0.0f;
        float slopPW2Mod = 0.0f;
        float slopCutoffSemi = 0.0f;
        float slopNoiseExtra = 0.0f;
        float slopDrive = lerpf (1.10f, 2.60f, slop01 * 0.7f);
        float slopDriveTrim = 1.0f;
        float stereoWobble = 0.0f;

        switch (slopMode)
        {
            case SlopMode::Classic:
                break;

            case SlopMode::Prophet:
                osc1SlopCents = osc1VoiceCents * 0.65f + osc1DriftCents * 1.25f + wobbleA * (3.5f * slop01);
                osc2SlopCents = osc2VoiceCents * 0.90f + osc2DriftCents * 1.35f - wobbleB * (4.0f * slop01);
                slopShapeMod = (wobbleC * 0.035f + wobbleA * 0.014f) * slop01;
                slopPW1Mod = wobbleB * 0.035f * slop01;
                slopPW2Mod = -wobbleA * 0.045f * slop01;
                slopCutoffSemi = wobbleC * 2.6f * slop01;
                slopDrive = lerpf (1.08f, 1.95f, slop01);
                slopDriveTrim = lerpf (1.0f, 0.84f, slop01);
                break;

            case SlopMode::Rev2:
                osc1SlopCents = osc1VoiceCents * 0.45f + osc1DriftCents * 0.90f + wobbleA * (0.9f * slop01);
                osc2SlopCents = osc2VoiceCents * 0.70f + osc2DriftCents * 1.10f + wobbleB * (1.6f * slop01);
                slopShapeMod = wobbleA * 0.020f * slop01;
                slopPW2Mod = wobbleC * 0.032f * slop01;
                slopCutoffSemi = (osc1VoiceCents - osc2VoiceCents) * 0.055f * slop01 + wobbleC * 1.0f * slop01;
                slopDrive = lerpf (1.04f, 1.62f, slop01);
                slopDriveTrim = lerpf (1.0f, 0.90f, slop01);
                break;

            case SlopMode::Vintage:
                osc1SlopCents = osc1VoiceCents * 0.70f + osc1DriftCents * 1.15f + wobbleC * (2.8f * slop01);
                osc2SlopCents = osc2VoiceCents * 0.90f + osc2DriftCents * 1.35f - wobbleA * (3.2f * slop01);
                slopShapeMod = (wobbleA * 0.035f + wobbleB * 0.020f) * slop01;
                slopPW1Mod = wobbleB * 0.045f * slop01;
                slopPW2Mod = -wobbleC * 0.052f * slop01;
                slopCutoffSemi = (wobbleA + wobbleC * 0.5f) * 2.8f * slop01;
                slopNoiseExtra = 0.018f * slop01;
                slopDrive = lerpf (1.12f, 2.05f, slop01);
                slopDriveTrim = lerpf (1.0f, 0.84f, slop01);
                break;
        }

        const float fEnv = filterEnv.getNextSample();
        const float aEnv = ampEnv.getNextSample();
        const float mEnv = modEnv.getNextSample();

        // Smooth modulation values to prevent zipper noise
        smoothedPitchBend += (pitchBendSemis - smoothedPitchBend) * modSmoothCoeff;
        smoothedModWheel += (modWheelValue - smoothedModWheel) * modSmoothCoeff;

        // Calculate effective LFO amount (mod wheel can control this)
        float effectiveLfoAmount = lfoAmount;
        if (modWheelDest == ModWheelDest::LFOAmount)
            effectiveLfoAmount *= smoothedModWheel;

        smoothedLfoAmount += (effectiveLfoAmount - smoothedLfoAmount) * modSmoothCoeff;

        const float modDepth = clampf (modAmount + (modVelAmt * (velocity01 - 0.5f) * 2.0f), -1.0f, 1.0f);
        const float m = modDepth * mEnv;

        // LFO modulation value (already smoothed in the LFO itself)
        const float lfo = lfoValue * smoothedLfoAmount;

        float osc1PitchSemi = osc1Semi;
        float osc2PitchSemi = osc2Semi;
        float osc1ShapeMod  = 0.0f;
        float osc2ShapeMod  = 0.0f;
        float cutoffSemiMod = 0.0f;
        float noiseMod      = 0.0f;
        float ampMod        = 1.0f;

        // Apply Env3 modulation
        switch (modDest)
        {
            case ModEnvDest::Osc1Pitch:
                osc1PitchSemi += m * modPitchMaxSemis;
                break;

            case ModEnvDest::Osc2Pitch:
                osc2PitchSemi += m * modPitchMaxSemis;
                break;

            case ModEnvDest::Osc1And2Pitch:
                osc1PitchSemi += m * modPitchMaxSemis;
                osc2PitchSemi += m * modPitchMaxSemis;
                break;

            case ModEnvDest::Osc1Shape:
                osc1ShapeMod = m * modShapeMax;
                break;

            case ModEnvDest::Osc2Shape:
                osc2ShapeMod = m * modShapeMax;
                break;

            case ModEnvDest::FilterCutoff:
                cutoffSemiMod = m * modCutoffMaxSemis;
                break;

            case ModEnvDest::Noise:
                noiseMod = m * modNoiseMax;
                break;
        }

        // Apply LFO modulation
        switch (lfoDest)
        {
            case LFODest::Off:
                break;
            case LFODest::Osc1And2Pitch:
                osc1PitchSemi += lfo * lfoPitchMaxSemis;
                osc2PitchSemi += lfo * lfoPitchMaxSemis;
                break;
            case LFODest::Osc2Pitch:
                osc2PitchSemi += lfo * lfoPitchMaxSemis;
                break;
            case LFODest::FilterCutoff:
                cutoffSemiMod += lfo * lfoCutoffMaxSemis;
                break;
            case LFODest::Amp:
                ampMod = 1.0f - (lfo * 0.5f + 0.5f) * lfoAmpMax * smoothedLfoAmount;
                ampMod = clampf (ampMod, 0.0f, 1.0f);
                break;
            case LFODest::OscShape:
                osc1ShapeMod += lfo * lfoShapeMax;
                osc2ShapeMod += lfo * lfoShapeMax;
                break;
        }

        // Apply mod wheel direct destinations (if not LFO amount)
        if (modWheelDest == ModWheelDest::FilterCutoff)
            cutoffSemiMod += smoothedModWheel * 24.0f;  // +2 octaves at max
        else if (modWheelDest == ModWheelDest::OscPitch)
        {
            osc1PitchSemi += smoothedModWheel * 2.0f;
            osc2PitchSemi += smoothedModWheel * 2.0f;
        }
        else if (modWheelDest == ModWheelDest::OscShape)
        {
            osc1ShapeMod += smoothedModWheel * 0.3f;
            osc2ShapeMod += smoothedModWheel * 0.3f;
        }

        // Apply pitch bend
        osc1PitchSemi += smoothedPitchBend;
        osc2PitchSemi += smoothedPitchBend;

        osc1.setShape (clampf (osc1Shape + osc1ShapeMod + slopShapeMod, 0.0f, 1.0f));
        osc2.setShape (clampf (osc2Shape + osc2ShapeMod - slopShapeMod, 0.0f, 1.0f));
        osc1.setPulseWidth (clampf (osc1PW + slopPW1Mod, 0.01f, 0.99f));
        osc2.setPulseWidth (clampf (osc2PW + slopPW2Mod, 0.01f, 0.99f));

        const float o1Hz = noteHz
            * std::pow (2.0f, osc1PitchSemi / 12.0f)
            * centsToRatio (osc1SlopCents);

        float o2Hz = 0.0f;
        if (osc2Keyboard)
        {
            o2Hz = noteHz
                * std::pow (2.0f, osc2PitchSemi / 12.0f)
                * centsToRatio (osc2FineCents)
                * centsToRatio (osc2SlopCents);
        }
        else
        {
            float base = std::pow (2.0f, osc2PitchSemi / 12.0f);
            o2Hz = 110.0f * base * centsToRatio (osc2FineCents);
        }

        if (osc2LowFreq)
        {
            float t = (osc2Semi + 24.0f) / 48.0f;
            o2Hz = lerpf (0.05f, 30.0f, clampf (t, 0.0f, 1.0f));
        }

        osc1.setFrequency (o1Hz);
        osc2.setFrequency (o2Hz);

        float o1 = 0.0f;
        const bool o1Wrapped = osc1.process (o1);

        if (oscSync && o1Wrapped)
            osc2.hardSyncReset();

        float o2 = 0.0f;
        osc2.process (o2);

        const float subSine = std::sin (twoPi * subPhase);
        const float subTri = 1.0f - 4.0f * std::abs (subPhase - 0.5f);
        const float subSquare = subPhase < 0.5f ? 1.0f : -1.0f;
        float sub = subSine;

        switch (subShape)
        {
            case SubShape::Sine:
                sub = subSine;
                break;

            case SubShape::Triangle:
                sub = std::tanh (subTri * 1.08f) / std::tanh (1.08f);
                break;

            case SubShape::Square:
                sub = subSquare * 0.85f;
                break;

            case SubShape::RoundedSquare:
                sub = std::tanh ((subSquare * 0.78f + subSine * 0.42f) * 1.35f) / std::tanh (1.35f);
                break;
        }

        subPhase += (o1Hz * 0.5f) / (float) sampleRate;
        if (subPhase >= 1.0f)
            subPhase -= std::floor (subPhase);

        const float noise = (rng.nextFloat() * 2.0f - 1.0f);

        const float noiseLevel = clampf (mixNoise + noiseMod + slopNoiseExtra, 0.0f, 1.0f);

        const float cardDepth = voiceCardEnabled ? voiceCardAmount : 0.0f;
        const float oscTilt = voiceCardOscTilt * cardDepth;
        const float osc1Level = mixOsc1 * (1.0f + oscTilt);
        const float osc2Level = mixOsc2 * (1.0f - oscTilt * 0.85f);

        float x = 0.0f;
        x += o1 * osc1Level;
        x += o2 * osc2Level;
        x += sub * (mixSub * 0.8f);
        x += noise * (noiseLevel * 0.25f);

        if (cardDepth > 0.0001f && voiceCardCircuit > 0.0001f)
            x = voiceCardCircuitStage (x, voiceCardCircuitDrive * cardDepth * voiceCardCircuit, voiceCardTone);

        // Pre-filter drive
        x = softSat (x * slopDrive) * slopDriveTrim;
        smoothedFilterDrive01 += (filterDrive01 - smoothedFilterDrive01) * modSmoothCoeff;

        if (smoothedFilterDrive01 > 0.00001f)
        {
            driveBodyState += (x - driveBodyState) * driveBodyCoeff;
            const float driveMotion = wobbleA * 0.55f + wobbleB * 0.30f + wobbleC * 0.15f;
            if (driveMode == DriveMode::Push)
                x = voiceCardDrivePush (x, smoothedFilterDrive01, driveBodyState);
            else if (driveMode == DriveMode::AnimatedPush)
                x = voiceCardDriveAnimatedPush (x, smoothedFilterDrive01, driveBodyState, driveMotion);
            else
                x = voiceCardDriveAnimated (x, smoothedFilterDrive01, driveBodyState, driveMotion);
        }
        else
        {
            driveBodyState = 0.0f;
        }

        // Cutoff with env + env3 + LFO + per-voice calibration
        const float cutoffSpread = cardDepth * voiceCardFilterVar;
        const float warmBiasSemi = -1.20f * cardDepth * voiceCardFilterVar * voiceCardWarmth;
        const float cardCutoff = voiceCardCutoffSemis * cutoffSpread + warmBiasSemi;
        const float cardEnvScale = lerpf (1.0f, voiceCardEnvScale, cardDepth * voiceCardEnvVar);
        const float envSemis = (filterEnvAmt01 * envModSemitonesMax * cardEnvScale) * fEnv;
        const float totalCutSemis = envSemis + cutoffSemiMod + cutoffCalSemis + cardCutoff + slopCutoffSemi;

        const float targetCutoffHz =
            clampf (cutoffBaseHz * std::pow (2.0f, totalCutSemis / 12.0f), 20.0f, 20000.0f);

        cutoffSmoothHz += (targetCutoffHz - cutoffSmoothHz) * cutoffSlew;

        float y = x;

        // Process through selected filter
        if (currentFilterType == FilterType::ZDF)
        {
            filterZDF.setCutoff (cutoffSmoothHz);

            y = filterZDF.process (y);
            y = filterZDF.process (y);

            const float chew = 1.0f + 0.15f * resonance01;
            y = std::tanh (y * chew) / chew;
        }
        else if (currentFilterType == FilterType::Prophet6)
        {
            filterP06.setCutoff (cutoffSmoothHz);

            y = filterP06.process (y);
            y = filterP06.process (y);
        }
        else // SVF
        {
            for (int os = 0; os < 2; ++os)
            {
                svf1.setCutoff (cutoffSmoothHz);
                svf2.setCutoff (cutoffSmoothHz);

                float z = svf1.processLP (y);
                z = svf2.processLP (z);

                z *= svf2.getResComp();

                y = z;
            }
        }

        y *= aEnv * velocity01 * ampMod;
        if (cardDepth > 0.0001f)
            y *= lerpf (1.0f, voiceCardAmpTrim, cardDepth);

        if (bodyEnabled)
            y = prophetBodyStage (y, outputBodyState, outputBodyCoeff);
        else
            outputBodyState = 0.0f;

        y *= lerpf (0.0f, 0.9f, masterGain01);

        const float outLGain = clampf (gL + stereoWobble, 0.0f, 1.2f);
        const float outRGain = clampf (gR - stereoWobble, 0.0f, 1.2f);
        if (noteOnFade < 1.0f)
        {
            y *= noteOnFade;
            noteOnFade = juce::jmin (1.0f, noteOnFade + noteOnFadeInc);
        }

        const float stereoTilt = voiceCardStereoTilt * cardDepth;
        float voiceOutL = y * (1.0f + stereoTilt) * outLGain;
        float voiceOutR = y * (1.0f - stereoTilt) * outRGain;

        if (voiceCarryFade > 0.0001f)
        {
            voiceOutL += voiceCarryL * voiceCarryFade;
            voiceOutR += voiceCarryR * voiceCarryFade;
            voiceCarryFade = juce::jmax (0.0f, voiceCarryFade - voiceCarryFadeDec);
        }

        lastVoiceOutL = voiceOutL;
        lastVoiceOutR = voiceOutR;

        outL[i] += voiceOutL;
        if (outR != nullptr)
            outR[i] += voiceOutR;
    }

    if (! ampEnv.isActive())
        clearCurrentNote();
}

//==================== Processor ====================
Prophet06LiteAudioProcessor::Prophet06LiteAudioProcessor()
    : AudioProcessor (BusesProperties()
#if ! JucePlugin_IsMidiEffect
#if ! JucePlugin_IsSynth
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
#endif
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
#endif
                      ),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    panRng.setSeedRandomly();

    synth.clearSounds();
    synth.addSound (new SimpleSound());

    synth.clearVoices();
    for (int i = 0; i < 6; ++i)
    {
        auto* v = new Voice();
        v->setPanProvider ([this]()
        {
            const float spread = apvts.getRawParameterValue ("panspread")->load();
            return getBalancedPan (spread);
        });
        synth.addVoice (v);
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout Prophet06LiteAudioProcessor::createParameterLayout()
{
    using P = juce::AudioParameterFloat;
    using B = juce::AudioParameterBool;
    using C = juce::AudioParameterChoice;

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    //================ OSC 1 =================
    params.push_back (std::make_unique<P> ("osc1Semi",  "Osc1 Freq",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.01f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("osc1Shape", "Osc1 Shape",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.66f));

    params.push_back (std::make_unique<P> ("osc1PW",    "Osc1 PulseWidth",
        juce::NormalisableRange<float> (0.01f, 0.99f, 0.0001f, 1.0f), 0.50f));

    params.push_back (std::make_unique<B> ("sync", "Sync", false));

    //================ OSC 2 =================
    params.push_back (std::make_unique<P> ("osc2Semi",  "Osc2 Freq",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.01f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("osc2Fine",  "Osc2 Fine",
        juce::NormalisableRange<float> (-100.0f, 100.0f, 0.01f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("osc2Shape", "Osc2 Shape",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.66f));

    params.push_back (std::make_unique<P> ("osc2PW",    "Osc2 PulseWidth",
        juce::NormalisableRange<float> (0.01f, 0.99f, 0.0001f, 1.0f), 0.50f));

    params.push_back (std::make_unique<B> ("osc2LF",    "Osc2 LowFreq", false));
    params.push_back (std::make_unique<B> ("osc2KB",    "Osc2 Keyboard", true));

    //================ MIXER =================
    params.push_back (std::make_unique<P> ("mix1", "Mixer Osc1",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.85f));
    params.push_back (std::make_unique<P> ("mix2", "Mixer Osc2",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.75f));
    params.push_back (std::make_unique<P> ("mixSub", "Mixer Sub",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.05f));

    params.push_back (std::make_unique<C> ("subShape", "Sub Shape",
        juce::StringArray { "Sine", "Triangle", "Square", "Round Sq" }, 0));

    params.push_back (std::make_unique<P> ("mixNoise", "Mixer Noise",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.00f));

    params.push_back (std::make_unique<C> ("sawTone", "Saw Tone",
        juce::StringArray { "Classic", "Creamy", "Creamy 2", "Creamy 4" }, 0));

    //================ FILTER =================
    params.push_back (std::make_unique<C> ("filterType", "Filter Type",
        juce::StringArray { "ZDF", "SVF", "P06" }, 0));

    params.push_back (std::make_unique<P> ("filterDrive", "Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<C> ("driveMode", "Drive Mode",
        juce::StringArray { "Animated", "Push", "Anim Push" }, 0));

    params.push_back (std::make_unique<P> ("cutoff", "Cutoff",
        juce::NormalisableRange<float> (20.0f, 20000.0f, 0.001f, 0.5f), 1200.0f));

    params.push_back (std::make_unique<P> ("resonance", "Resonance",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.15f));

    params.push_back (std::make_unique<P> ("fenvamt", "Filter Env Amount",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.35f));

    // Filter ADSR
    params.push_back (std::make_unique<P> ("fAtk", "Filter Attack",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.01f));
    params.push_back (std::make_unique<P> ("fDec", "Filter Decay",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.25f));
    params.push_back (std::make_unique<P> ("fSus", "Filter Sustain",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.00f));
    params.push_back (std::make_unique<P> ("fRel", "Filter Release",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.25f));

    // Amp ADSR
    params.push_back (std::make_unique<P> ("aAtk", "Amp Attack",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.005f));
    params.push_back (std::make_unique<P> ("aDec", "Amp Decay",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.20f));
    params.push_back (std::make_unique<P> ("aSus", "Amp Sustain",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.90f));
    params.push_back (std::make_unique<P> ("aRel", "Amp Release",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.25f));

    params.push_back (std::make_unique<C> ("envCurve", "Env Curve",
        juce::StringArray { "Default", "1 Rev2", "2 P06", "3 P08 Snap", "4 P08 Punch", "5 Old JUCE" }, 0));

    //================ MOD ENV (ENV 3) =================
    params.push_back (std::make_unique<C> ("modDest", "Mod Env Destination",
        juce::StringArray { "Osc1 Pitch", "Osc2 Pitch", "Osc1+2 Pitch", "Osc1 Shape", "Osc2 Shape", "Filter Cutoff", "Noise" }, 0));

    params.push_back (std::make_unique<P> ("modAmt", "Mod Env Amount",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("modVel", "Mod Env Velocity",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("mAtk", "Mod Attack",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.005f));
    params.push_back (std::make_unique<P> ("mDec", "Mod Decay",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.20f));
    params.push_back (std::make_unique<P> ("mSus", "Mod Sustain",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.00f));
    params.push_back (std::make_unique<P> ("mRel", "Mod Release",
        juce::NormalisableRange<float> (0.001f, 10.0f, 0.0001f, 0.4f), 0.20f));

    //================ LFO =================
    params.push_back (std::make_unique<P> ("lfoRate", "LFO Rate",
        juce::NormalisableRange<float> (0.05f, 30.0f, 0.001f, 0.4f), 5.0f));

    params.push_back (std::make_unique<C> ("lfoShape", "LFO Shape",
        juce::StringArray { "Triangle", "Saw", "Rev Saw", "Square", "S&H", "Random" }, 0));

    params.push_back (std::make_unique<C> ("lfoDest", "LFO Destination",
        juce::StringArray { "Off", "Osc 1+2 Pitch", "Osc 2 Pitch", "Filter", "Amp", "Osc Shape" }, 1));

    params.push_back (std::make_unique<P> ("lfoAmount", "LFO Amount",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<B> ("lfoKeySync", "LFO Key Sync", false));

    params.push_back (std::make_unique<B> ("lfoTempoSync", "LFO Tempo Sync", false));

    params.push_back (std::make_unique<C> ("lfoTempoDivision", "LFO Tempo Division",
        juce::StringArray { "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" }, 4));

    //================ PITCH WHEEL =================
    params.push_back (std::make_unique<P> ("pitchWheel", "Pitch Wheel",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<C> ("pitchBendRange", "Pitch Bend Range",
        juce::StringArray { "2 Semi", "3 Semi", "5 Semi", "7 Semi", "12 Semi" }, 0));

    //================ MOD WHEEL =================
    params.push_back (std::make_unique<P> ("modWheel", "Mod Wheel",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<C> ("modWheelDest", "Mod Wheel Destination",
        juce::StringArray { "LFO Amount", "Filter Cutoff", "Osc Pitch", "Osc Shape" }, 0));

    //================ GLOBAL =================
    params.push_back (std::make_unique<P> ("slop", "Slop",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.15f));

    params.push_back (std::make_unique<C> ("slopMode", "Slop Mode",
        juce::StringArray { "Classic", "P06 Soft", "Rev2 DCO", "Vintage VCO" }, 0));

    params.push_back (std::make_unique<P> ("panspread", "Pan Spread",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.25f));

    params.push_back (std::make_unique<B> ("voiceCard", "Voice Card", false));

    params.push_back (std::make_unique<B> ("body", "Body", false));

    params.push_back (std::make_unique<P> ("cardAmt", "Card Amt",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.55f));

    params.push_back (std::make_unique<P> ("cardWarmth", "Card Warmth",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.65f));

    params.push_back (std::make_unique<P> ("cardFiltVar", "Card Filter Var",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.35f));

    params.push_back (std::make_unique<P> ("cardEnvVar", "Card Env Var",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.40f));

    params.push_back (std::make_unique<P> ("cardCircuit", "Card Circuit",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.35f));

    params.push_back (std::make_unique<P> ("volume", "Volume",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.80f));

    return { params.begin(), params.end() };
}

float Prophet06LiteAudioProcessor::getBalancedPan (float panSpread01)
{
    const float spread = clampf (panSpread01, 0.0f, 1.0f);
    if (spread <= 0.0001f)
        return 0.0f;

    const int flip = panFlip.fetch_add (1);
    const float sign = (flip % 2 == 0) ? -1.0f : 1.0f;

    static constexpr float lanes[] = { 0.92f, 0.74f, 0.98f, 0.84f, 0.66f, 0.94f };
    const float width = std::pow (spread, 0.85f);
    const float lane = lanes[flip % (int) (sizeof (lanes) / sizeof (lanes[0]))];
    const float jitter = (panRng.nextFloat() * 2.0f - 1.0f) * 0.055f;
    const float mag = clampf ((lane + jitter) * width, 0.0f, 1.0f);
    return sign * mag;
}

bool Prophet06LiteAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

#if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
#endif
    return true;
}

void Prophet06LiteAudioProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    globalLFO.setSampleRate (sampleRate);

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<Voice*> (synth.getVoice (i)))
            v->setSampleRate (sampleRate);
}

void Prophet06LiteAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    // Get host tempo
    if (auto* playHead = getPlayHead())
    {
        if (auto position = playHead->getPosition())
        {
            if (auto bpm = position->getBpm())
                hostBPM = *bpm;
        }
    }

    // Process MIDI for pitch bend and mod wheel
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();

        if (msg.isPitchWheel())
        {
            // Convert 14-bit pitch bend to -1..1
            const int pbValue = msg.getPitchWheelValue();  // 0..16383, center at 8192
            pitchBendValue = (float) (pbValue - 8192) / 8192.0f;
        }
        else if (msg.isController() && msg.getControllerNumber() == 1)  // Mod wheel
        {
            modWheelValue = (float) msg.getControllerValue() / 127.0f;
        }
    }

    // Also read UI wheel values (so you can control with mouse)
    const float uiPitchWheel = apvts.getRawParameterValue ("pitchWheel")->load();
    const float uiModWheel = apvts.getRawParameterValue ("modWheel")->load();

    // Combine MIDI and UI (UI overrides if not at center/zero)
    const float finalPitchBend = (std::abs (uiPitchWheel) > 0.01f) ? uiPitchWheel : pitchBendValue;
    const float finalModWheel = (uiModWheel > 0.01f) ? uiModWheel : modWheelValue;

    // Pitch bend range: 0=2, 1=3, 2=5, 3=7, 4=12 semitones
    static const float pbRanges[] = { 2.0f, 3.0f, 5.0f, 7.0f, 12.0f };
    const int pbRangeIdx = (int) apvts.getRawParameterValue ("pitchBendRange")->load();
    const float pitchBendSemis = finalPitchBend * pbRanges[juce::jlimit (0, 4, pbRangeIdx)];

    // LFO parameters
    const float lfoRate = apvts.getRawParameterValue ("lfoRate")->load();
    const int lfoShapeIdx = (int) apvts.getRawParameterValue ("lfoShape")->load();
    const auto lfoShape = (LFOShape) juce::jlimit (0, 5, lfoShapeIdx);

    const int lfoDestIdx = (int) apvts.getRawParameterValue ("lfoDest")->load();
    const auto lfoDest = (LFODest) juce::jlimit (0, 5, lfoDestIdx);

    const float lfoAmount = apvts.getRawParameterValue ("lfoAmount")->load();
    const bool lfoKeySync = apvts.getRawParameterValue ("lfoKeySync")->load() > 0.5f;
    const bool lfoTempoSync = apvts.getRawParameterValue ("lfoTempoSync")->load() > 0.5f;
    const int lfoTempoDivision = (int) apvts.getRawParameterValue ("lfoTempoDivision")->load();

    // Mod wheel destination
    const int modWheelDestIdx = (int) apvts.getRawParameterValue ("modWheelDest")->load();
    const auto modWheelDest = (ModWheelDest) juce::jlimit (0, 3, modWheelDestIdx);

    // Set LFO rate
    if (lfoTempoSync)
        globalLFO.setTempoSyncRate ((float) hostBPM, lfoTempoDivision);
    else
        globalLFO.setRate (lfoRate);

    // Key sync LFO on note-on
    if (lfoKeySync)
    {
        for (const auto metadata : midiMessages)
        {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOn())
            {
                globalLFO.keySync();
                break;
            }
        }
    }

    // Process LFO for this block (once per sample for smoothness)
    const int numSamples = buffer.getNumSamples();
    for (int i = 0; i < numSamples; ++i)
        currentLFOValue = globalLFO.process (lfoShape);

    // OSC 1
    const float osc1Semi  = apvts.getRawParameterValue ("osc1Semi")->load();
    const float osc1Shape = apvts.getRawParameterValue ("osc1Shape")->load();
    const float osc1PW    = apvts.getRawParameterValue ("osc1PW")->load();
    const bool  sync      = apvts.getRawParameterValue ("sync")->load() > 0.5f;

    // OSC 2
    const float osc2Semi  = apvts.getRawParameterValue ("osc2Semi")->load();
    const float osc2Fine  = apvts.getRawParameterValue ("osc2Fine")->load();
    const float osc2Shape = apvts.getRawParameterValue ("osc2Shape")->load();
    const float osc2PW    = apvts.getRawParameterValue ("osc2PW")->load();
    const bool  osc2LF    = apvts.getRawParameterValue ("osc2LF")->load() > 0.5f;
    const bool  osc2KB    = apvts.getRawParameterValue ("osc2KB")->load() > 0.5f;

    // MIXER
    const float mix1   = apvts.getRawParameterValue ("mix1")->load();
    const float mix2   = apvts.getRawParameterValue ("mix2")->load();
    const float mixSub = apvts.getRawParameterValue ("mixSub")->load();
    const int subShapeIndex = (int) apvts.getRawParameterValue ("subShape")->load();
    const auto subShape = (SubShape) juce::jlimit (0, 3, subShapeIndex);
    const float mixN   = apvts.getRawParameterValue ("mixNoise")->load();
    const int sawToneIndex = (int) apvts.getRawParameterValue ("sawTone")->load();
    const auto sawTone = (SawTone) juce::jlimit (0, 3, sawToneIndex);

    // FILTER
    const int filterTypeIndex = (int) apvts.getRawParameterValue ("filterType")->load();
    const auto filterType = (FilterType) juce::jlimit (0, 2, filterTypeIndex);
    const float filterDrive = apvts.getRawParameterValue ("filterDrive")->load();
    const int driveModeIndex = (int) apvts.getRawParameterValue ("driveMode")->load();
    const auto driveMode = (DriveMode) juce::jlimit (0, 2, driveModeIndex);

    const float cutoffHz   = apvts.getRawParameterValue ("cutoff")->load();
    const float res01      = apvts.getRawParameterValue ("resonance")->load();
    const float fEnvAmt01  = apvts.getRawParameterValue ("fenvamt")->load();

    juce::ADSR::Parameters fADSR;
    fADSR.attack  = apvts.getRawParameterValue ("fAtk")->load();
    fADSR.decay   = apvts.getRawParameterValue ("fDec")->load();
    fADSR.sustain = apvts.getRawParameterValue ("fSus")->load();
    fADSR.release = apvts.getRawParameterValue ("fRel")->load();

    juce::ADSR::Parameters aADSR;
    aADSR.attack  = apvts.getRawParameterValue ("aAtk")->load();
    aADSR.decay   = apvts.getRawParameterValue ("aDec")->load();
    aADSR.sustain = apvts.getRawParameterValue ("aSus")->load();
    aADSR.release = apvts.getRawParameterValue ("aRel")->load();

    const int envCurveIndex = (int) apvts.getRawParameterValue ("envCurve")->load();
    const auto envCurve = (EnvCurve) juce::jlimit (0, 5, envCurveIndex);

    // MOD ENV (Env 3)
    const int modDestIndex = (int) apvts.getRawParameterValue ("modDest")->load();
    const auto modDest = (ModEnvDest) juce::jlimit (0, 6, modDestIndex);

    const float modAmt = apvts.getRawParameterValue ("modAmt")->load();
    const float modVel = apvts.getRawParameterValue ("modVel")->load();

    juce::ADSR::Parameters mADSR;
    mADSR.attack  = apvts.getRawParameterValue ("mAtk")->load();
    mADSR.decay   = apvts.getRawParameterValue ("mDec")->load();
    mADSR.sustain = apvts.getRawParameterValue ("mSus")->load();
    mADSR.release = apvts.getRawParameterValue ("mRel")->load();

    // GLOBAL
    const float slop01   = apvts.getRawParameterValue ("slop")->load();
    const int slopModeIndex = (int) apvts.getRawParameterValue ("slopMode")->load();
    const auto slopMode = (SlopMode) juce::jlimit (0, 3, slopModeIndex);
    const float volume01 = apvts.getRawParameterValue ("volume")->load();
    const bool voiceCardOn = apvts.getRawParameterValue ("voiceCard")->load() > 0.5f;
    const bool bodyOn = apvts.getRawParameterValue ("body")->load() > 0.5f;
    const float cardAmt = apvts.getRawParameterValue ("cardAmt")->load();
    const float cardWarmth = apvts.getRawParameterValue ("cardWarmth")->load();
    const float cardFiltVar = apvts.getRawParameterValue ("cardFiltVar")->load();
    const float cardEnvVar = apvts.getRawParameterValue ("cardEnvVar")->load();
    const float cardCircuit = apvts.getRawParameterValue ("cardCircuit")->load();

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<Voice*> (synth.getVoice (i)))
            v->setParams (osc1Semi, osc1Shape, osc1PW, sync,
                         osc2Semi, osc2Fine, osc2Shape, osc2PW, osc2LF, osc2KB,
                         mix1, mix2, mixSub, mixN,
                         cutoffHz, res01, fEnvAmt01, fADSR, aADSR,
                         modDest, modAmt, modVel, mADSR,
                         slop01, volume01, filterDrive, driveMode, voiceCardOn, bodyOn,
                         cardAmt, cardWarmth, cardFiltVar, cardEnvVar, cardCircuit, filterType,
                         pitchBendSemis, currentLFOValue, lfoDest, lfoAmount,
                         finalModWheel, modWheelDest, slopMode, subShape, sawTone, envCurve);

    synth.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());

    // Safety clip
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            d[i] = juce::jlimit (-0.98f, 0.98f, d[i]);
    }
}

void Prophet06LiteAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void Prophet06LiteAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* Prophet06LiteAudioProcessor::createEditor()
{
    return new Prophet06LiteAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Prophet06LiteAudioProcessor();
}
