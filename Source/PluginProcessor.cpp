#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    float splitLogMap (float lo, float mid, float hi, float normalised)
    {
        const float n = juce::jlimit (0.0f, 1.0f, normalised);
        const float safeLo = juce::jmax (0.0001f, lo);
        const float safeMid = juce::jlimit (safeLo + 0.0001f, hi - 0.0001f, mid);
        const float safeHi = juce::jmax (safeMid + 0.0001f, hi);

        if (n <= 0.5f)
            return safeLo * std::pow (safeMid / safeLo, n * 2.0f);

        return safeMid * std::pow (safeHi / safeMid, (n - 0.5f) * 2.0f);
    }

    float splitLogUnmap (float lo, float mid, float hi, float value)
    {
        const float safeLo = juce::jmax (0.0001f, lo);
        const float safeMid = juce::jlimit (safeLo + 0.0001f, hi - 0.0001f, mid);
        const float safeHi = juce::jmax (safeMid + 0.0001f, hi);
        const float v = juce::jlimit (safeLo, safeHi, value);

        if (v <= safeMid)
            return 0.5f * std::log (v / safeLo) / std::log (safeMid / safeLo);

        return 0.5f + 0.5f * std::log (v / safeMid) / std::log (safeHi / safeMid);
    }

    juce::NormalisableRange<float> makeSplitLogFrequencyRange (float lo, float mid, float hi)
    {
        return { lo, hi,
            [mid] (float start, float end, float normalised)
            {
                return splitLogMap (start, mid, end, normalised);
            },
            [mid] (float start, float end, float value)
            {
                return splitLogUnmap (start, mid, end, value);
            },
            [] (float start, float end, float value)
            {
                return juce::jlimit (start, end, value);
            }
        };
    }
}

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

    osc1FreeRunPhaseOffset = rng.nextFloat();
    osc2FreeRunPhaseOffset = rng.nextFloat();
    subFreeRunPhaseOffset = rng.nextFloat();
    osc1FreeRunRateTrim = 1.0f + (rng.nextFloat() * 2.0f - 1.0f) * 0.000035f;
    osc2FreeRunRateTrim = 1.0f + (rng.nextFloat() * 2.0f - 1.0f) * 0.000040f;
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
    filterHPF.setSampleRate (sr * 2.0);
    filterHPF_R.setSampleRate (sr * 2.0);
    filterZDFHPF.setSampleRate (sr);
    filterZDFHPF_R.setSampleRate (sr);
    filterZDF.setSampleRate (sr * 2.0);
    filterZDF_R.setSampleRate (sr * 2.0);
    filterZDF.setFeedbackHpHz (90.0f);
    filterZDF_R.setFeedbackHpHz (90.0f);
    filterP06.setSampleRate (sr * 2.0);
    filterP06_R.setSampleRate (sr * 2.0);
    filterP06.setFeedbackDcHz (14.0f);
    filterP06_R.setFeedbackDcHz (14.0f);

    // SVF filters at 2x sample rate for oversampling
    svf1.setSampleRate (sr * 2.0);
    svf2.setSampleRate (sr * 2.0);
    svf1_R.setSampleRate (sr * 2.0);
    svf2_R.setSampleRate (sr * 2.0);

    filterEnv.setSampleRate (sr);
    ampEnv.setSampleRate (sr);
    modEnv.setSampleRate (sr);

    driftSlew = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.05)); // ~50ms

    cutoffSmoothHz = 1200.0f;
    hpCutoffSmoothHz = 18.0f;
    driveBodyCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 95.0f / (float) sampleRate);
    mixerGlueCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 105.0f / (float) sampleRate);
    noiseFastCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 12000.0f / (float) sampleRate);
    noiseBodyCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 1700.0f / (float) sampleRate);
    noiseDcCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 24.0f / (float) sampleRate);
    noiseGlueCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 180.0f / (float) sampleRate);
    singleSpreadCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 820.0f / (float) sampleRate);
    outputBodyCoeff = 1.0f - std::exp (-2.0f * (float) juce::MathConstants<double>::pi * 170.0f / (float) sampleRate);
    noteOnFadeInc = 1.0f / juce::jmax (1.0f, (float) sampleRate * 0.0022f);
    voiceCarryFadeDec = 1.0f / juce::jmax (1.0f, (float) sampleRate * 0.0035f);

    // Modulation smoothing (~15ms for zipper-free modulation)
    modSmoothCoeff = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.015));
}

void Prophet06LiteAudioProcessor::Voice::setParams (
    float o1Semi, float o1Fine, OscWave o1Wave, float o1Shape, bool oSync,
    float o2Semi, float o2Fine, OscWave o2Wave_, float o2Shape_,
    float oscMix_, float mSub, float mNoise,
    float panSpread,
    bool panWideOn,
    float hpCutoffHz, float hpRes01, float hpEnvAmt, HPFType hpfType,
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
    osc1FineCents = o1Fine;
    osc1Wave = o1Wave;
    osc1Shape = o1Shape;
    oscSync = oSync;

    osc2Semi = o2Semi;
    osc2FineCents = o2Fine;
    osc2Wave = o2Wave_;
    osc2Shape = o2Shape_;

    oscMix = clampf (oscMix_, 0.0f, 1.0f);
    mixSub  = mSub;
    mixNoise = mNoise;
    panSpread01 = clampf (panSpread, 0.0f, 1.0f);
    panWideEnabled = panWideOn;
    subShape = subShape_;
    sawTone = sawTone_;

    hpCutoffBaseHz = hpCutoffHz;
    hpResonance01  = hpRes01;
    hpEnvAmt01     = hpEnvAmt;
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
    {
        outputBodyState = 0.0f;
        outputBodyStateR = 0.0f;
    }

    currentHPFType = hpfType;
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
    filterHPF.setResonance01 (hpResonance01);
    filterHPF_R.setResonance01 (hpResonance01);
    filterZDFHPF.setResonance01 (hpResonance01);
    filterZDFHPF_R.setResonance01 (hpResonance01);
    filterZDF.setResonance01 (effectiveResonance);
    filterZDF_R.setResonance01 (effectiveResonance);
    filterP06.setResonance01 (effectiveResonance);
    filterP06_R.setResonance01 (effectiveResonance);

    // Set resonance for SVF filters
    svf1.setResonance01 (effectiveResonance);
    svf2.setResonance01 (effectiveResonance * 0.5f);
    svf1_R.setResonance01 (effectiveResonance);
    svf2_R.setResonance01 (effectiveResonance * 0.5f);

    osc1.setWave (osc1Wave);
    osc1.setShape (osc1Shape);
    osc1.setPulseWidth (0.5f);
    osc1.setSawTone (sawTone);

    osc2.setWave (osc2Wave);
    osc2.setShape (osc2Shape);
    osc2.setPulseWidth (0.5f);
    osc2.setSawTone (sawTone);
}

void Prophet06LiteAudioProcessor::Voice::updateDriftTarget()
{
    driftTargetCents = rng.nextFloat() * 2.0f - 1.0f;
}

void Prophet06LiteAudioProcessor::Voice::updateAnalogDriftTargets()
{
    osc1DriftTargetCents = rng.nextFloat() * 2.0f - 1.0f;
    osc2DriftTargetCents = rng.nextFloat() * 2.0f - 1.0f;
}

float Prophet06LiteAudioProcessor::Voice::processAnalogNoise (float rawNoise, float oscBus, float noiseLevel)
{
    noiseFastState += (rawNoise - noiseFastState) * noiseFastCoeff;
    noiseBodyState += (rawNoise - noiseBodyState) * noiseBodyCoeff;

    float colored = noiseFastState * 0.72f + noiseBodyState * 0.38f;
    noiseDcState += (colored - noiseDcState) * noiseDcCoeff;
    colored -= noiseDcState;

    noiseGlueState += (oscBus - noiseGlueState) * noiseGlueCoeff;
    const float busEnergy = clampf (std::abs (noiseGlueState) * 1.8f, 0.0f, 1.0f);
    colored = colored * (0.86f + 0.12f * busEnergy)
            + noiseGlueState * (0.010f + 0.008f * busEnergy);

    const float drive = 1.08f + 0.22f * clampf (noiseLevel, 0.0f, 1.0f);
    return std::tanh (colored * drive) / std::tanh (drive);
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
    smoothedPanSpread = panSpread01;

    baseDetuneCents = rng.nextFloat() * 2.0f - 1.0f;
    osc1VoiceCents = rng.nextFloat() * 2.0f - 1.0f;
    osc2VoiceCents = rng.nextFloat() * 2.0f - 1.0f;

    const float osc1StartHz = noteHz
        * std::pow (2.0f, osc1Semi / 12.0f)
        * centsToRatio (osc1FineCents);
    const float osc2StartHz = noteHz
        * std::pow (2.0f, osc2Semi / 12.0f)
        * centsToRatio (osc2FineCents);

    osc1.reset (getFreeRunPhase (osc1StartHz, osc1FreeRunPhaseOffset, osc1FreeRunRateTrim));
    osc2.reset (getFreeRunPhase (osc2StartHz, osc2FreeRunPhaseOffset, osc2FreeRunRateTrim));
    subPhase = getFreeRunPhase (osc1StartHz * 0.5f, subFreeRunPhaseOffset, osc1FreeRunRateTrim);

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

    // Reset filters
    filterHPF.reset();
    filterHPF_R.reset();
    filterZDFHPF.reset();
    filterZDFHPF_R.reset();
    filterZDF.reset();
    filterZDF_R.reset();
    filterP06.reset();
    filterP06_R.reset();
    svf1.reset();
    svf2.reset();
    svf1_R.reset();
    svf2_R.reset();
    driveBodyState = 0.0f;
    mixerGlueState = 0.0f;
    mixerGlueStateR = 0.0f;
    singleSpreadState = 0.0f;
    noiseFastState = 0.0f;
    noiseBodyState = 0.0f;
    noiseDcState = 0.0f;
    noiseGlueState = 0.0f;
    outputBodyState = 0.0f;
    outputBodyStateR = 0.0f;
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

        const float slopLive = clampf (slop01, 0.0f, 1.0f);
        const float slopStatic = std::pow (slopLive, 0.62f);
        const float slopDrift = std::pow (slopLive, 0.82f);
        const float commonWander = (baseDetuneCents * 0.80f + driftCents * 0.65f) * slopDrift;

        float osc1SlopCents = commonWander;
        float osc2SlopCents = commonWander;
        float slopShapeMod = 0.0f;
        float slopPW1Mod = 0.0f;
        float slopPW2Mod = 0.0f;
        float slopCutoffSemi = 0.0f;
        float slopNoiseExtra = 0.0f;
        float slopDrive = lerpf (1.10f, 2.60f, slop01 * 0.7f);
        float slopDriveTrim = 1.0f;

        switch (slopMode)
        {
            case SlopMode::Classic:
                osc1SlopCents += osc1VoiceCents * (4.5f * slopStatic)
                                + osc1DriftCents * (2.3f * slopDrift)
                                + wobbleA * (1.1f * slopDrift);
                osc2SlopCents += osc2VoiceCents * (5.5f * slopStatic)
                                + osc2DriftCents * (2.7f * slopDrift)
                                - wobbleB * (1.3f * slopDrift);
                slopDrive = lerpf (1.00f, 1.10f, slopLive);
                slopDriveTrim = lerpf (1.0f, 0.985f, slopLive);
                break;

            case SlopMode::Prophet:
                osc1SlopCents += osc1VoiceCents * (14.0f * slopStatic)
                                + osc1DriftCents * (6.5f * slopDrift)
                                + wobbleA * (3.0f * slopDrift);
                osc2SlopCents += osc2VoiceCents * (18.0f * slopStatic)
                                + osc2DriftCents * (7.5f * slopDrift)
                                - wobbleB * (3.8f * slopDrift);
                slopShapeMod = (wobbleC * 0.010f + wobbleA * 0.004f) * slopLive;
                slopPW1Mod = wobbleB * 0.010f * slopLive;
                slopPW2Mod = -wobbleA * 0.012f * slopLive;
                slopCutoffSemi = wobbleC * 1.2f * slopDrift;
                slopDrive = lerpf (1.02f, 1.24f, slopLive);
                slopDriveTrim = lerpf (1.0f, 0.965f, slopLive);
                break;

            case SlopMode::Rev2:
                osc1SlopCents += osc1VoiceCents * (26.0f * slopStatic)
                                + osc1DriftCents * (9.5f * slopDrift)
                                + wobbleA * (4.5f * slopDrift);
                osc2SlopCents += osc2VoiceCents * (34.0f * slopStatic)
                                + osc2DriftCents * (12.0f * slopDrift)
                                + wobbleB * (5.8f * slopDrift);
                slopShapeMod = wobbleA * 0.0025f * slopLive;
                slopPW2Mod = wobbleC * 0.004f * slopLive;
                slopCutoffSemi = (osc1VoiceCents - osc2VoiceCents) * 0.40f * slopStatic + wobbleC * 0.38f * slopDrift;
                slopDrive = lerpf (1.00f, 1.12f, slopLive);
                slopDriveTrim = lerpf (1.0f, 0.985f, slopLive);
                break;

            case SlopMode::Vintage:
                osc1SlopCents += osc1VoiceCents * (38.0f * slopStatic)
                                + osc1DriftCents * (15.0f * slopDrift)
                                + wobbleC * (7.0f * slopDrift);
                osc2SlopCents += osc2VoiceCents * (46.0f * slopStatic)
                                + osc2DriftCents * (18.0f * slopDrift)
                                - wobbleA * (8.0f * slopDrift);
                slopShapeMod = (wobbleA * 0.012f + wobbleB * 0.008f) * slopLive;
                slopPW1Mod = wobbleB * 0.014f * slopLive;
                slopPW2Mod = -wobbleC * 0.016f * slopLive;
                slopCutoffSemi = (wobbleA + wobbleC * 0.5f) * 1.4f * slopDrift;
                slopNoiseExtra = 0.010f * slopLive;
                slopDrive = lerpf (1.02f, 1.30f, slopLive);
                slopDriveTrim = lerpf (1.0f, 0.955f, slopLive);
                break;

            case SlopMode::Rev2Hardware:
            {
                const float early = std::pow (slopLive, 0.46f);
                const float wild = std::pow (slopLive, 2.10f);
                const float cardRange = 38.0f * early + 46.0f * wild;
                const float oscRange = 26.0f * early + 78.0f * wild;
                const float slowRange = 6.5f * early + 15.0f * wild;
                const float wobbleRange = 3.0f * early + 7.5f * wild;
                const float cardOffset = (baseDetuneCents * 0.72f + driftCents * 0.28f) * cardRange;

                osc1SlopCents += cardOffset
                                + osc1VoiceCents * oscRange
                                + osc1DriftCents * slowRange
                                + wobbleA * wobbleRange;
                osc2SlopCents += cardOffset
                                + osc2VoiceCents * (oscRange * 1.12f)
                                + osc2DriftCents * (slowRange * 1.18f)
                                - wobbleB * (wobbleRange * 1.12f);

                slopDrive = 1.0f;
                slopDriveTrim = 1.0f;
                break;
            }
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

        const float osc1ShapeNow = clampf (osc1Shape + osc1ShapeMod + slopShapeMod + slopPW1Mod, 0.0f, 1.0f);
        const float osc2ShapeNow = clampf (osc2Shape + osc2ShapeMod - slopShapeMod + slopPW2Mod, 0.0f, 1.0f);
        osc1.setShape (osc1ShapeNow);
        osc2.setShape (osc2ShapeNow);
        osc1.setPulseWidth (0.5f);
        osc2.setPulseWidth (0.5f);

        const float o1Hz = noteHz
            * std::pow (2.0f, osc1PitchSemi / 12.0f)
            * centsToRatio (osc1FineCents)
            * centsToRatio (osc1SlopCents);

        const float o2Hz = noteHz
            * std::pow (2.0f, osc2PitchSemi / 12.0f)
            * centsToRatio (osc2FineCents)
            * centsToRatio (osc2SlopCents);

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
        const float panSpreadSlew = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.006));
        smoothedPanSpread += (panSpread01 - smoothedPanSpread) * panSpreadSlew;
        const float panPlacementSpread = clampf (smoothedPanSpread, 0.0f, 1.0f);
        const float liveSpread = std::sqrt (panPlacementSpread);

        const float oscMixSmooth = oscMix * oscMix * (3.0f - 2.0f * oscMix);
        const float mixAngle = oscMixSmooth * (float) juce::MathConstants<double>::halfPi;
        const float oscCenterLift = 1.0f + 0.17f * std::sin ((float) juce::MathConstants<double>::pi * oscMixSmooth);
        const float osc1Level = std::cos (mixAngle) * oscCenterLift * (1.0f + oscTilt);
        const float osc2Level = std::sin (mixAngle) * oscCenterLift * (1.0f - oscTilt * 0.85f);

        const float oscBus = o1 * osc1Level + o2 * osc2Level;
        const float subBus = sub * (mixSub * 0.82f);
        const float analogNoise = processAnalogNoise (noise, oscBus + subBus, noiseLevel);
        const float noiseGain = noiseLevel * (0.22f + 0.035f * clampf (std::abs (oscBus + subBus), 0.0f, 1.0f));

        const float centerBus = subBus + analogNoise * noiseGain;
        const float monoPre = oscBus + centerBus;
        const float spreadSource = oscBus;
        singleSpreadState += (spreadSource - singleSpreadState) * singleSpreadCoeff;
        const float singleSpreadSignal = (spreadSource - singleSpreadState) * 0.78f
                                       + spreadSource * 0.18f;
        const float singlePolarity = pan >= 0.0f ? 1.0f : -1.0f;
        const float singleOscSide = panWideEnabled ? singleSpreadSignal * (0.58f * liveSpread) * singlePolarity
                                                   : 0.0f;

        float xL = monoPre * 0.7071f - singleOscSide;
        float xR = monoPre * 0.7071f + singleOscSide;

        xL = sequentialMixerStage (xL, mixerGlueState, mixerGlueCoeff);
        xR = sequentialMixerStage (xR, mixerGlueStateR, mixerGlueCoeff);

        if (cardDepth > 0.0001f && voiceCardCircuit > 0.0001f)
        {
            xL = voiceCardCircuitStage (xL, voiceCardCircuitDrive * cardDepth * voiceCardCircuit, voiceCardTone);
            xR = voiceCardCircuitStage (xR, voiceCardCircuitDrive * cardDepth * voiceCardCircuit, voiceCardTone);
        }

        // Pre-filter drive
        xL = softSat (xL * slopDrive) * slopDriveTrim;
        xR = softSat (xR * slopDrive) * slopDriveTrim;
        smoothedFilterDrive01 += (filterDrive01 - smoothedFilterDrive01) * modSmoothCoeff;

        if (smoothedFilterDrive01 > 0.00001f)
        {
            const float driveMid = (xL + xR) * 0.5f;
            driveBodyState += (driveMid - driveBodyState) * driveBodyCoeff;
            const float driveMotion = wobbleA * 0.55f + wobbleB * 0.30f + wobbleC * 0.15f;
            if (driveMode == DriveMode::Push)
            {
                xL = voiceCardDrivePush (xL, smoothedFilterDrive01, driveBodyState);
                xR = voiceCardDrivePush (xR, smoothedFilterDrive01, driveBodyState);
            }
            else if (driveMode == DriveMode::AnimatedPush)
            {
                xL = voiceCardDriveAnimatedPush (xL, smoothedFilterDrive01, driveBodyState, driveMotion);
                xR = voiceCardDriveAnimatedPush (xR, smoothedFilterDrive01, driveBodyState, driveMotion);
            }
            else
            {
                xL = voiceCardDriveAnimated (xL, smoothedFilterDrive01, driveBodyState, driveMotion);
                xR = voiceCardDriveAnimated (xR, smoothedFilterDrive01, driveBodyState, driveMotion);
            }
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
        const float hpEnvSemis = hpEnvAmt01 * envModSemitonesMax * fEnv;
        const float targetHpCutoffHz =
            clampf (hpCutoffBaseHz * std::pow (2.0f, hpEnvSemis / 12.0f), 18.0f, 20000.0f);

        hpCutoffSmoothHz += (targetHpCutoffHz - hpCutoffSmoothHz) * cutoffSlew;

        const float envSemis = (filterEnvAmt01 * envModSemitonesMax * cardEnvScale) * fEnv;
        const float totalCutSemis = envSemis + cutoffSemiMod + cutoffCalSemis + cardCutoff + slopCutoffSemi;

        const float targetCutoffHz =
            clampf (cutoffBaseHz * std::pow (2.0f, totalCutSemis / 12.0f), 20.0f, 20000.0f);

        cutoffSmoothHz += (targetCutoffHz - cutoffSmoothHz) * cutoffSlew;

        float yL = xL;
        float yR = xR;

        if (currentHPFType == HPFType::ZDFPeak)
        {
            filterZDFHPF.setCutoff (hpCutoffSmoothHz);
            filterZDFHPF_R.setCutoff (hpCutoffSmoothHz);
            yL = filterZDFHPF.processPeakOnly (yL);
            yR = filterZDFHPF_R.processPeakOnly (yR);
        }
        else if (currentHPFType == HPFType::ZDFBloom)
        {
            filterZDFHPF.setCutoff (hpCutoffSmoothHz);
            filterZDFHPF_R.setCutoff (hpCutoffSmoothHz);
            yL = filterZDFHPF.processBloom (yL);
            yR = filterZDFHPF_R.processBloom (yR);
        }
        else if (currentHPFType == HPFType::ProphetZDF)
        {
            filterZDFHPF.setCutoff (hpCutoffSmoothHz);
            filterZDFHPF_R.setCutoff (hpCutoffSmoothHz);
            yL = filterZDFHPF.process (yL);
            yR = filterZDFHPF_R.process (yR);
        }
        else
        {
            filterHPF.setCutoff (hpCutoffSmoothHz);
            filterHPF_R.setCutoff (hpCutoffSmoothHz);
            yL = filterHPF.process (yL);
            yL = filterHPF.process (yL);
            yR = filterHPF_R.process (yR);
            yR = filterHPF_R.process (yR);
        }

        // Process through selected filter
        if (currentFilterType == FilterType::ZDF)
        {
            filterZDF.setCutoff (cutoffSmoothHz);
            filterZDF_R.setCutoff (cutoffSmoothHz);

            yL = filterZDF.process (yL);
            yL = filterZDF.process (yL);
            yR = filterZDF_R.process (yR);
            yR = filterZDF_R.process (yR);

            const float chew = 1.0f + 0.15f * resonance01;
            yL = std::tanh (yL * chew) / chew;
            yR = std::tanh (yR * chew) / chew;
        }
        else if (currentFilterType == FilterType::Prophet6)
        {
            filterP06.setCutoff (cutoffSmoothHz);
            filterP06_R.setCutoff (cutoffSmoothHz);

            yL = filterP06.process (yL);
            yL = filterP06.process (yL);
            yR = filterP06_R.process (yR);
            yR = filterP06_R.process (yR);
        }
        else // SVF
        {
            for (int os = 0; os < 2; ++os)
            {
                svf1.setCutoff (cutoffSmoothHz);
                svf2.setCutoff (cutoffSmoothHz);
                svf1_R.setCutoff (cutoffSmoothHz);
                svf2_R.setCutoff (cutoffSmoothHz);

                float zL = svf1.processLP (yL);
                zL = svf2.processLP (zL);
                float zR = svf1_R.processLP (yR);
                zR = svf2_R.processLP (zR);

                zL *= svf2.getResComp();
                zR *= svf2_R.getResComp();

                yL = zL;
                yR = zR;
            }
        }

        const float voiceAmp = aEnv * velocity01 * ampMod;
        yL *= voiceAmp;
        yR *= voiceAmp;
        if (cardDepth > 0.0001f)
        {
            const float trim = lerpf (1.0f, voiceCardAmpTrim, cardDepth);
            yL *= trim;
            yR *= trim;
        }

        if (bodyEnabled)
        {
            yL = prophetBodyStage (yL, outputBodyState, outputBodyCoeff);
            yR = prophetBodyStage (yR, outputBodyStateR, outputBodyCoeff);
        }
        else
        {
            outputBodyState = 0.0f;
            outputBodyStateR = 0.0f;
        }

        const float master = lerpf (0.0f, 0.9f, masterGain01);
        yL *= master;
        yR *= master;

        if (noteOnFade < 1.0f)
        {
            yL *= noteOnFade;
            yR *= noteOnFade;
            noteOnFade = juce::jmin (1.0f, noteOnFade + noteOnFadeInc);
        }

        const float finalPan = clampf (pan * panPlacementSpread, -0.995f, 0.995f);
        float panL = 1.0f;
        float panR = 1.0f;
        panGains (finalPan, panL, panR);

        const float voiceMono = (yL + yR) * 0.7071f;
        const float postWideSide = panWideEnabled ? (yR - yL) * 0.5f * (1.0f - std::abs (finalPan))
                                                  : 0.0f;

        const float stereoTilt = voiceCardStereoTilt * cardDepth;
        float voiceOutL = (voiceMono * panL - postWideSide) * (1.0f + stereoTilt);
        float voiceOutR = (voiceMono * panR + postWideSide) * (1.0f - stereoTilt);

        if (voiceCarryFade > 0.0001f)
        {
            voiceOutL += voiceCarryL * voiceCarryFade;
            voiceOutR += voiceCarryR * voiceCarryFade;
            voiceCarryFade = juce::jmax (0.0f, voiceCarryFade - voiceCarryFadeDec);
        }

        lastVoiceOutL = voiceOutL;
        lastVoiceOutR = voiceOutR;

        if (outR != nullptr)
        {
            outL[i] += voiceOutL;
            outR[i] += voiceOutR;
        }
        else
        {
            outL[i] += (voiceOutL + voiceOutR) * 0.5f;
        }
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
            return getBalancedPan (1.0f);
        });
        v->setSamplePositionProvider ([this]()
        {
            return globalSampleCounter;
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

    params.push_back (std::make_unique<P> ("osc1Fine",  "Osc1 Fine",
        juce::NormalisableRange<float> (-100.0f, 100.0f, 0.01f, 1.0f), 0.0f));

    params.push_back (std::make_unique<C> ("osc1Wave", "Osc1 Wave",
        juce::StringArray { "Saw", "Saw + Tri", "Triangle", "Square" }, 0));

    params.push_back (std::make_unique<P> ("osc1Shape", "Osc1 Shape Mod",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<B> ("sync", "Sync", false));

    //================ OSC 2 =================
    params.push_back (std::make_unique<P> ("osc2Semi",  "Osc2 Freq",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.01f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("osc2Fine",  "Osc2 Fine",
        juce::NormalisableRange<float> (-100.0f, 100.0f, 0.01f, 1.0f), 0.0f));

    params.push_back (std::make_unique<C> ("osc2Wave", "Osc2 Wave",
        juce::StringArray { "Saw", "Saw + Tri", "Triangle", "Square" }, 0));

    params.push_back (std::make_unique<P> ("osc2Shape", "Osc2 Shape Mod",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    //================ MIXER =================
    params.push_back (std::make_unique<P> ("oscMix", "Osc Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.50f));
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

    params.push_back (std::make_unique<C> ("hpFilterType", "HP Filter Type",
        juce::StringArray { "Sweet SVF", "P06 ZDF", "ZDF Bloom", "ZDF Peak" }, 0));

    params.push_back (std::make_unique<P> ("hpCutoff", "HP Cutoff",
        makeSplitLogFrequencyRange (18.0f, 1000.0f, 20000.0f), 18.0f));

    params.push_back (std::make_unique<P> ("hpResonance", "HP Resonance",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("hpEnvAmt", "HP Env Amount",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.0f));

    params.push_back (std::make_unique<P> ("cutoff", "Cutoff",
        makeSplitLogFrequencyRange (20.0f, 2000.0f, 20000.0f), 1200.0f));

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
        juce::StringArray { "Classic", "P06 Soft", "Rev2 DCO", "Vintage VCO", "Rev2 Slop" }, 0));

    params.push_back (std::make_unique<P> ("panspread", "Pan Spread",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.0001f, 1.0f), 0.25f));

    params.push_back (std::make_unique<B> ("panWide", "Pan Wide", true));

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

    static constexpr float lanes[] = { 0.95f, 0.88f, 0.98f, 0.91f, 0.86f, 0.94f };
    const float width = std::pow (spread, 0.85f);
    const float lane = lanes[flip % (int) (sizeof (lanes) / sizeof (lanes[0]))];
    const float jitter = (panRng.nextFloat() * 2.0f - 1.0f) * 0.025f;
    const float mag = clampf ((lane + jitter) * width, 0.82f * width, 0.995f);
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
    globalSampleCounter = 0;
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
    const float osc1Fine  = apvts.getRawParameterValue ("osc1Fine")->load();
    const int osc1WaveIndex = (int) apvts.getRawParameterValue ("osc1Wave")->load();
    const auto osc1Wave = (OscWave) juce::jlimit (0, 3, osc1WaveIndex);
    const float osc1Shape = apvts.getRawParameterValue ("osc1Shape")->load();
    const bool  sync      = apvts.getRawParameterValue ("sync")->load() > 0.5f;

    // OSC 2
    const float osc2Semi  = apvts.getRawParameterValue ("osc2Semi")->load();
    const float osc2Fine  = apvts.getRawParameterValue ("osc2Fine")->load();
    const int osc2WaveIndex = (int) apvts.getRawParameterValue ("osc2Wave")->load();
    const auto osc2Wave = (OscWave) juce::jlimit (0, 3, osc2WaveIndex);
    const float osc2Shape = apvts.getRawParameterValue ("osc2Shape")->load();

    // MIXER
    const float oscMix = apvts.getRawParameterValue ("oscMix")->load();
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

    const int hpFilterTypeIndex = (int) apvts.getRawParameterValue ("hpFilterType")->load();
    const auto hpFilterType = (HPFType) juce::jlimit (0, 3, hpFilterTypeIndex);
    const float hpCutoffHz = apvts.getRawParameterValue ("hpCutoff")->load();
    const float hpRes01    = apvts.getRawParameterValue ("hpResonance")->load();
    const float hpEnvAmt01 = apvts.getRawParameterValue ("hpEnvAmt")->load();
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
    const auto slopMode = (SlopMode) juce::jlimit (0, 4, slopModeIndex);
    const float panSpread = apvts.getRawParameterValue ("panspread")->load();
    const bool panWide = apvts.getRawParameterValue ("panWide")->load() > 0.5f;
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
            v->setParams (osc1Semi, osc1Fine, osc1Wave, osc1Shape, sync,
                         osc2Semi, osc2Fine, osc2Wave, osc2Shape,
                         oscMix, mixSub, mixN,
                         panSpread, panWide,
                         hpCutoffHz, hpRes01, hpEnvAmt01, hpFilterType,
                         cutoffHz, res01, fEnvAmt01, fADSR, aADSR,
                         modDest, modAmt, modVel, mADSR,
                         slop01, volume01, filterDrive, driveMode, voiceCardOn, bodyOn,
                         cardAmt, cardWarmth, cardFiltVar, cardEnvVar, cardCircuit, filterType,
                         pitchBendSemis, currentLFOValue, lfoDest, lfoAmount,
                         finalModWheel, modWheelDest, slopMode, subShape, sawTone, envCurve);

    synth.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());
    globalSampleCounter += (uint64_t) buffer.getNumSamples();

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
