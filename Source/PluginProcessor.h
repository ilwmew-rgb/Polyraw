#pragma once
#include <JuceHeader.h>

class Prophet06LiteAudioProcessor final : public juce::AudioProcessor
{
public:
    Prophet06LiteAudioProcessor();
    ~Prophet06LiteAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Prophet06Lite"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    using APVTS = juce::AudioProcessorValueTreeState;
    APVTS& getAPVTS() { return apvts; }
    static APVTS::ParameterLayout createParameterLayout();

    // Filter type enum
    enum class FilterType { ZDF = 0, SVF = 1, Prophet6 = 2 };
    enum class HPFType { SweetSVF = 0, ProphetZDF = 1, ZDFBloom = 2, ZDFPeak = 3 };

    // LFO Shape enum
    enum class LFOShape { Triangle = 0, Saw, ReverseSaw, Square, SampleHold, Random };

    // LFO Destination enum
    enum class LFODest { Off = 0, Osc1And2Pitch, Osc2Pitch, FilterCutoff, Amp, OscShape };

    // Mod Wheel Destination enum
    enum class ModWheelDest { LFOAmount = 0, FilterCutoff, OscPitch, OscShape };

    // Slop behavior enum
    enum class SlopMode { Classic = 0, Prophet, Rev2, Vintage, Rev2Hardware };

    // Sub oscillator shape enum
    enum class SubShape { Sine = 0, Triangle, Square, RoundedSquare };

    // Rev2-style oscillator waveform enum
    enum class OscWave { Saw = 0, SawTriangle, Triangle, Square };

    // Saw oscillator tone enum
    enum class SawTone { Classic = 0, Creamy, Creamy2, Creamy4 };

    // Drive shaper enum
    enum class DriveMode { Animated = 0, Push, AnimatedPush };

    // Envelope curve family enum
    enum class EnvCurve { Default = 0, Rev2, Prophet6, Prophet08Snap, Prophet08Punch, LegacyJuce };

private:
    static inline float clampf (float x, float lo, float hi) { return juce::jlimit (lo, hi, x); }
    static inline float lerpf  (float a, float b, float t)   { return a + (b - a) * t; }

    //==================== Global LFO ====================
    struct GlobalLFO
    {
        void setSampleRate (double sr)
        {
            sampleRate = sr;
            smoothCoeff = 1.0f - std::exp (-1.0f / (float) (sr * 0.015));  // ~15ms smoothing
        }

        void reset()
        {
            phase = 0.0f;
            shValue = 0.0f;
            randomCurrent = 0.0f;
            randomTarget = 0.0f;
            smoothedOutput = 0.0f;
        }

        void setRate (float hz)
        {
            rateHz = clampf (hz, 0.01f, 50.0f);
        }

        void setTempoSyncRate (float bpm, int division)
        {
            // Divisions: 0=4bars, 1=2bars, 2=1bar, 3=1/2, 4=1/4, 5=1/8, 6=1/16, 7=1/32, 8=1/64
            static const float divMultipliers[] = { 0.0625f, 0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f };
            const float beatsPerSec = bpm / 60.0f;
            const float div = divMultipliers[juce::jlimit (0, 8, division)];
            rateHz = beatsPerSec * div * 0.25f;  // Quarter note = 1 beat
            rateHz = clampf (rateHz, 0.01f, 50.0f);
        }

        void keySync()
        {
            phase = 0.0f;
        }

        float process (LFOShape shape)
        {
            float out = 0.0f;

            switch (shape)
            {
                case LFOShape::Triangle:
                    out = 4.0f * std::abs (phase - 0.5f) - 1.0f;
                    break;

                case LFOShape::Saw:
                    out = 2.0f * phase - 1.0f;
                    break;

                case LFOShape::ReverseSaw:
                    out = 1.0f - 2.0f * phase;
                    break;

                case LFOShape::Square:
                    out = phase < 0.5f ? 1.0f : -1.0f;
                    break;

                case LFOShape::SampleHold:
                    out = shValue;
                    break;

                case LFOShape::Random:
                    // Smooth interpolated random
                    out = randomCurrent + (randomTarget - randomCurrent) * phase;
                    break;
            }

            // Advance phase
            const float phaseInc = rateHz / (float) sampleRate;
            phase += phaseInc;

            if (phase >= 1.0f)
            {
                phase -= 1.0f;

                // Update S&H and random on cycle complete
                shValue = rng.nextFloat() * 2.0f - 1.0f;
                randomCurrent = randomTarget;
                randomTarget = rng.nextFloat() * 2.0f - 1.0f;
            }

            // Smooth the output to avoid clicks
            smoothedOutput += (out - smoothedOutput) * smoothCoeff;

            return smoothedOutput;
        }

        double sampleRate = 44100.0;
        float phase = 0.0f;
        float rateHz = 1.0f;

        float shValue = 0.0f;
        float randomCurrent = 0.0f;
        float randomTarget = 0.0f;

        float smoothedOutput = 0.0f;
        float smoothCoeff = 0.1f;

        juce::Random rng;
    };

    //==================== Oscillator (bandlimited Rev2-style waves + shape mod) ====================
    struct MorphOsc
    {
        void setSampleRate (double sr) { sampleRate = sr; }
        void reset (float phase01 = 0.0f)
        {
            phase = phase01 - std::floor (phase01);
            shapeSmoothed = shape01;
            triState = 0.0f;
            triDcBlock = 0.0f;
            sourceToneState = 0.0f;
            sourceBodyState = 0.0f;
            sourceDcState = 0.0f;
            syncFade = 0.0f;
            syncFadeStart = 0.0f;
            lastOut = 0.0f;
        }

        void setFrequency (float hz)
        {
            freq = hz;
            phaseInc = (float) (freq / (float) sampleRate);
            phaseInc = clampf (phaseInc, 0.0f, 0.49f);

            const float freqNorm = smooth01 (clampf ((freq - 120.0f) / 5200.0f, 0.0f, 1.0f));
            const float sourceCutoff = lerpf (15500.0f, 7600.0f, freqNorm);
            sourceToneMix = lerpf (0.22f, 0.58f, freqNorm);
            sourceToneCoeff = 1.0f - std::exp (-2.0f * twoPi * sourceCutoff / (float) sampleRate);
            sourceBodyCoeff = 1.0f - std::exp (-2.0f * twoPi * 310.0f / (float) sampleRate);
            sourceDcCoeff = 1.0f - std::exp (-2.0f * twoPi * 16.0f / (float) sampleRate);
        }

        void setWave (OscWave newWave) { wave = newWave; }
        void setShape (float s01) { shape01 = clampf (s01, 0.0f, 1.0f); }
        void setPulseWidth (float pw01) { pulseWidth01 = clampf (pw01, 0.01f, 0.99f); }
        void setAnalogCharacter (float amount, float skew, float warmth)
        {
            analogAmount = clampf (amount, 0.0f, 1.0f);
            analogSkew = clampf (skew, -1.0f, 1.0f);
            analogWarmth = clampf (warmth, -1.0f, 1.0f);
        }
        void setSawTone (SawTone tone) { sawTone = tone; }

        bool process (float& out)
        {
            const float dt = phaseInc * 0.5f;
            const float shapeCoeff = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.0035));
            shapeSmoothed += (shape01 - shapeSmoothed) * shapeCoeff;

            float sum = 0.0f;
            bool wrapped = false;

            for (int os = 0; os < 2; ++os)
            {
                float y = renderAtPhase (phase, dt, shapeSmoothed);

                if (syncFade > 0.0001f)
                {
                    y = lerpf (y, syncFadeStart, syncFade);
                    syncFade *= 0.22f;
                }

                sum += y;

                phase += dt;
                if (phase >= 1.0f)
                {
                    phase -= 1.0f;
                    wrapped = true;
                }
            }

            float y = sum * 0.5f;
            sourceToneState += (y - sourceToneState) * sourceToneCoeff;
            sourceBodyState += (y - sourceBodyState) * sourceBodyCoeff;
            const float toneMix = wave == OscWave::Square      ? sourceToneMix * 0.66f
                                : wave == OscWave::SawTriangle ? sourceToneMix * 0.74f
                                : wave == OscWave::Triangle    ? 0.0f
                                                               : sourceToneMix;
            y = lerpf (y, sourceToneState, toneMix);
            const float bodyMix = wave == OscWave::Square   ? 0.28f
                                : wave == OscWave::Triangle ? 0.16f
                                                             : 1.0f;
            y += sourceBodyState * (0.018f + 0.032f * (0.5f + 0.5f * analogWarmth)) * bodyMix;
            sourceDcState += (y - sourceDcState) * sourceDcCoeff;
            y -= sourceDcState;

            out = y * 0.965f;
            lastOut = out;
            return wrapped;
        }

        void hardSyncReset()
        {
            syncFadeStart = lastOut;
            syncFade = 0.65f;
            phase = 0.0f;
            triState = 0.0f;
        }

        double sampleRate = 44100.0;
        float freq = 100.0f;
        float phase = 0.0f;
        float phaseInc = 0.0f;

        float shape01 = 0.0f;
        float shapeSmoothed = 0.0f;
        float pulseWidth01 = 0.5f;

        float triState = 0.0f;
        float triDcBlock = 0.0f;
        float sourceToneState = 0.0f;
        float sourceBodyState = 0.0f;
        float sourceDcState = 0.0f;
        float sourceToneCoeff = 0.8f;
        float sourceBodyCoeff = 0.05f;
        float sourceDcCoeff = 0.001f;
        float sourceToneMix = 0.25f;
        float lastOut = 0.0f;
        float syncFade = 0.0f;
        float syncFadeStart = 0.0f;

        float analogAmount = 0.25f;
        float analogSkew = 0.0f;
        float analogWarmth = 0.0f;
        OscWave wave = OscWave::Saw;
        SawTone sawTone = SawTone::Classic;

        static constexpr float twoPi = (float) (juce::MathConstants<double>::twoPi);

        static inline float polyBlep (float t, float dt)
        {
            if (t < dt)
            {
                t /= dt;
                return t + t - t * t - 1.0f;
            }
            if (t > 1.0f - dt)
            {
                t = (t - 1.0f) / dt;
                return t * t + t + t + 1.0f;
            }
            return 0.0f;
        }

        static inline float bandlimitedSaw (float t, float dt)
        {
            float y = 2.0f * t - 1.0f;
            y -= polyBlep (t, dt);
            return y;
        }

        static inline float bandlimitedPulse (float t, float dt, float pw01)
        {
            float y = (t < pw01) ? 1.0f : -1.0f;
            y += polyBlep (t, dt);

            float tf = t - pw01;
            if (tf < 0.0f) tf += 1.0f;
            y -= polyBlep (tf, dt);
            return y;
        }

        static inline float bandlimitedSquare (float t, float dt)
        {
            return bandlimitedPulse (t, dt, 0.5f);
        }

        static inline float polyBlepAt (float t, float dt, float edge)
        {
            float local = t - edge;
            if (local < 0.0f)
                local += 1.0f;

            return polyBlep (local, dt);
        }

        static inline float smoothRange (float x, float lo, float hi)
        {
            if (hi <= lo)
                return x >= hi ? 1.0f : 0.0f;

            return smooth01 ((x - lo) / (hi - lo));
        }

        static inline float smooth01 (float x)
        {
            x = clampf (x, 0.0f, 1.0f);
            return x * x * (3.0f - 2.0f * x);
        }

        static inline float softLimit (float x, float drive)
        {
            return std::tanh (x * drive) / std::tanh (drive);
        }

        static inline float variableTriangle (float t, float peak)
        {
            peak = clampf (peak, 0.08f, 0.92f);

            if (t < peak)
                return -1.0f + 2.0f * (t / peak);

            return 1.0f - 2.0f * ((t - peak) / (1.0f - peak));
        }

        float movingStep (float t, float dt, float edge, float delta) const
        {
            const float safe = juce::jlimit (dt * 2.0f, 1.0f - dt * 2.0f, edge);
            const float gate = t >= safe ? 1.0f : 0.0f;

            float y = delta * (gate - (1.0f - safe));
            y += 0.5f * delta * polyBlepAt (t, dt, safe);
            y -= 0.5f * delta * polyBlep (t, dt);
            return y;
        }

        float analogFinish (float y, float t, float shapeDepth, float trim, float toneScale) const
        {
            const float warm = 0.5f + 0.5f * analogWarmth;
            const float toneRaw = sawTone == SawTone::Classic ? 0.0f
                                : sawTone == SawTone::Creamy  ? 0.35f
                                : sawTone == SawTone::Creamy2 ? 0.55f
                                                              : 0.72f;
            const float tone = toneRaw * clampf (toneScale, 0.0f, 1.0f);

            const float fundamental = std::sin (twoPi * (t + 0.0025f * analogSkew));
            const float second = std::sin (twoPi * (2.0f * t + 0.065f + 0.010f * analogSkew));

            y += fundamental * (0.016f + 0.020f * warm + 0.014f * tone);
            y -= second * (0.006f + 0.010f * warm * tone);
            y += y * (1.0f - std::abs (y)) * (0.026f * analogAmount * (analogWarmth + 0.35f * tone));

            const float drive = 1.025f + 0.13f * analogAmount + 0.055f * shapeDepth + 0.030f * tone;
            return softLimit (y, drive) * trim;
        }

        float rev2SawShape (float t, float dt, float mod) const
        {
            const float depth = clampf (mod, 0.0f, 1.0f);
            const float curved = smooth01 (depth);

            const float edge = lerpf (0.30f, 0.76f, curved);
            const float drop = (1.70f * curved) * (0.92f + 0.08f * depth);

            float y = bandlimitedSaw (t, dt);
            y += movingStep (t, dt, edge, -drop);

            const float bend = std::sin (twoPi * (t - edge)) * (0.035f * curved);
            y += bend + bandlimitedSaw (t + 0.5f - std::floor (t + 0.5f), dt) * (0.035f * curved);

            return analogFinish (y, t, curved, lerpf (0.965f, 0.760f, curved), 1.0f);
        }

        float rev2TriangleShape (float t, float dt, float mod) const
        {
            const float depth = clampf (mod, 0.0f, 1.0f);
            const float curved = smooth01 (depth);

            const float peak = 0.5f - curved * 0.145f;
            float y = variableTriangle (t, peak);

            const float edgeLift = y - std::sin (twoPi * (t - 0.25f));
            y += edgeLift * lerpf (0.055f, 0.020f, curved);

            const float fold = smoothRange (depth, 0.035f, 1.0f);
            const float mainEdge = lerpf (0.965f, 0.585f, fold);
            const float returnEdge = lerpf (0.985f, 0.825f, fold);
            const float finalEdge = lerpf (0.995f, 0.915f, fold);

            y += movingStep (t, dt, mainEdge, -1.24f * fold);
            y += movingStep (t, dt, returnEdge, 0.58f * fold);
            y += movingStep (t, dt, finalEdge, 0.26f * fold);

            const float softCorner = y * (1.0f - std::abs (y));
            y += softCorner * (0.004f * analogWarmth + 0.004f * curved);

            const float driven = softLimit (y, 1.015f + 0.075f * curved);
            y = lerpf (y, driven, 0.16f * curved);

            return y * lerpf (0.905f, 0.770f, curved);
        }

        float rev2SawTriangleShape (float t, float dt, float mod) const
        {
            const float depth = clampf (mod, 0.0f, 1.0f);
            const float curved = smooth01 (depth);

            const float sawEdge = lerpf (0.32f, 0.78f, curved);
            const float triPeak = 0.5f - curved * 0.22f;

            float saw = bandlimitedSaw (t, dt);
            saw += movingStep (t, dt, sawEdge, -1.22f * curved);

            float tri = variableTriangle (t, triPeak);
            const float triKink = smoothRange (depth, 0.20f, 1.0f);
            const float kinkEdge = lerpf (0.42f, 0.16f, triKink);
            tri += movingStep (t, dt, kinkEdge, 0.52f * triKink);
            tri = lerpf (tri, std::sin (twoPi * (t - 0.25f)), 0.08f * (1.0f - curved));

            float y = saw * (0.56f + 0.12f * curved)
                    + tri * (0.46f - 0.06f * curved);

            const float localCurve = std::sin (twoPi * (t - sawEdge)) * (0.020f + 0.035f * curved);
            y += localCurve;

            return analogFinish (y, t, curved, lerpf (0.835f, 0.710f, curved), 0.70f);
        }

        float rev2PulseShape (float t, float dt, float mod) const
        {
            const float curved = smooth01 (mod);
            const float pw = lerpf (0.095f, 0.905f, curved);
            const float widthDepth = std::abs (pw - 0.5f) * 2.0f;

            float y = bandlimitedPulse (t, dt, pw);
            y -= (2.0f * pw - 1.0f) * 0.55f;

            const float topLean = bandlimitedSaw (t, dt) * (0.004f + 0.003f * analogAmount);
            y += topLean * (1.0f - 0.35f * widthDepth);
            y += y * (1.0f - std::abs (y)) * (0.010f * analogWarmth + 0.005f * analogSkew);

            const float energy = std::sqrt (clampf (pw * (1.0f - pw) * 4.0f, 0.0f, 1.0f));
            return analogFinish (y, t, widthDepth, lerpf (0.340f, 0.440f, energy), 0.02f);
        }

        float analogSine (float t) const
        {
            const float s1 = std::sin (twoPi * t);
            const float s2 = std::sin (twoPi * (2.0f * t + 0.07f));
            const float y = s1 + s2 * (0.035f * analogAmount * analogSkew);
            const float drive = 1.0f + 0.12f * analogAmount * (0.5f + 0.5f * analogWarmth);
            return std::tanh (y * drive) / std::tanh (drive);
        }

        float analogTriangle (float t) const
        {
            const float tri = 1.0f - 4.0f * std::abs (t - 0.5f);
            const float rounded = std::sin (twoPi * (t - 0.25f));
            float y = lerpf (tri, rounded, 0.18f + 0.08f * analogAmount);
            y += y * (1.0f - std::abs (y)) * (0.12f * analogAmount * analogWarmth);
            return std::tanh (y * (1.03f + 0.10f * analogAmount)) / std::tanh (1.03f + 0.10f * analogAmount);
        }

        float shapeSaw (float saw, float t) const
        {
            const float warm = 0.5f + 0.5f * analogWarmth;
            const float skew = analogSkew;
            const float fundamental = std::sin (twoPi * (t + 0.0035f * skew));
            const float second = std::sin (twoPi * (2.0f * t + 0.075f + 0.010f * skew));
            const float third = std::sin (twoPi * (3.0f * t + 0.19f));

            if (sawTone == SawTone::Classic)
            {
                float y = saw;
                y += fundamental * (0.070f + 0.050f * analogAmount + 0.026f * warm);
                y -= second * (0.016f + 0.026f * analogAmount * warm);
                y += third * (0.010f * analogAmount * skew);
                y += y * (1.0f - std::abs (y)) * (0.060f * analogAmount * skew);

                const float rounded = std::tanh ((y + fundamental * (0.050f + 0.035f * warm)) * 1.11f) / std::tanh (1.11f);
                y = lerpf (y, rounded, 0.18f + 0.10f * analogAmount + 0.035f * warm);

                const float highTame = (0.042f + 0.070f * warm) * clampf (phaseInc * 70.0f, 0.0f, 1.0f);
                y = lerpf (y, fundamental, highTame);

                const float drive = 1.06f + 0.17f * analogAmount + 0.04f * warm;
                return (std::tanh (y * drive) / std::tanh (drive)) * 0.965f;
            }

            if (sawTone == SawTone::Creamy)
            {
                const float roundedRamp = std::tanh ((saw + 0.18f * fundamental) * 1.12f) / std::tanh (1.12f);
                float y = lerpf (saw, roundedRamp, 0.16f + 0.07f * analogAmount);

                y += fundamental * (0.045f + 0.030f * analogAmount);
                y += second * (0.018f * analogWarmth);
                y += y * (1.0f - std::abs (y)) * (0.095f * analogAmount * (0.35f + 0.65f * analogWarmth));

                const float highTame = 0.020f + 0.035f * clampf (phaseInc * 70.0f, 0.0f, 1.0f);
                y = lerpf (y, fundamental, highTame);

                const float drive = 1.10f + 0.18f * analogAmount;
                return (std::tanh (y * drive) / std::tanh (drive)) * 0.96f;
            }

            if (sawTone == SawTone::Creamy2)
            {
                const float second = std::sin (twoPi * (2.0f * t + 0.06f));
                const float softRamp = std::tanh ((saw + 0.12f * fundamental - 0.035f * second) * 1.08f) / std::tanh (1.08f);
                float y = lerpf (saw, softRamp, 0.20f + 0.04f * analogAmount);

                y += fundamental * (0.060f + 0.018f * analogAmount);
                y -= second * (0.014f + 0.008f * analogWarmth);
                y += y * (1.0f - std::abs (y)) * (0.070f + 0.035f * analogAmount);

                const float highTame = 0.015f + 0.030f * clampf (phaseInc * 65.0f, 0.0f, 1.0f);
                y = lerpf (y, fundamental, highTame);

                const float drive = 1.06f + 0.16f * analogAmount;
                return (std::tanh (y * drive) / std::tanh (drive)) * 0.965f;
            }

            const float secondAlt = std::sin (twoPi * (2.0f * t + 0.10f));
            const float thirdAlt = std::sin (twoPi * (3.0f * t + 0.21f));
            float y = saw + fundamental * 0.050f - secondAlt * 0.030f + thirdAlt * 0.018f;
            y += y * (1.0f - std::abs (y)) * (0.105f + 0.030f * analogAmount);
            y = lerpf (y, std::tanh (y * 1.22f) / std::tanh (1.22f), 0.34f);

            const float highTame = 0.012f + 0.026f * clampf (phaseInc * 60.0f, 0.0f, 1.0f);
            y = lerpf (y, fundamental, highTame);
            return y * 0.945f;
        }

        float shapePulse (float pulse, float t) const
        {
            const float round = std::sin (twoPi * t);
            pulse = lerpf (pulse, round, 0.045f * analogAmount);
            pulse += pulse * (1.0f - std::abs (pulse)) * (0.06f * analogAmount * analogWarmth);
            return std::tanh (pulse * (1.0f + 0.12f * analogAmount)) / std::tanh (1.0f + 0.12f * analogAmount);
        }

        float musicalMorph (float a, float b, float u) const
        {
            u = smooth01 (u);
            const float y = lerpf (a, b, u);
            const float trim = 1.0f - 0.08f * std::sin ((float) juce::MathConstants<double>::pi * u);
            return y * trim;
        }

        float renderAtPhase (float t, float dt, float shape)
        {
            const float mod = clampf (shape, 0.0f, 1.0f);

            switch (wave)
            {
                case OscWave::Saw:
                    return rev2SawShape (t, dt, mod);

                case OscWave::SawTriangle:
                    return rev2SawTriangleShape (t, dt, mod);

                case OscWave::Triangle:
                    return rev2TriangleShape (t, dt, mod);

                case OscWave::Square:
                    return rev2PulseShape (t, dt, mod);
            }

            return rev2SawShape (t, dt, mod);
        }

        // Improved band-limited triangle via leaky integrator with frequency scaling
        float bandlimitedTriangle (float square, float dt)
        {
            // Scale integration coefficient with frequency for consistent amplitude
            const float integCoeff = dt * 4.0f;  // Scale with phase increment
            triState = triState * (1.0f - integCoeff * 0.5f) + square * integCoeff;

            // DC blocking filter
            const float dcAlpha = 0.995f;
            const float dcOut = triState - triDcBlock;
            triDcBlock = triState - dcOut * dcAlpha;

            return clampf (dcOut * 2.5f, -1.0f, 1.0f);
        }
    };

    //==================== Filter 1: ZDF/TPT 4-pole LPF ====================
    struct ProphetZDF4P
    {
        void setSampleRate (double sr)
        {
            sampleRate = sr;
            setFeedbackHpHz (feedbackHpHz);
            setCutoff (cutoffHz);
        }

        void reset()
        {
            z1 = z2 = z3 = z4 = 0.0f;
            y4 = 0.0f;
            fbHp_z = 0.0f;
        }

        void setCutoff (float hz)
        {
            const float nyq = 0.5f * (float) sampleRate;
            cutoffHz = clampf (hz, 20.0f, nyq * 0.48f);

            const float g = std::tan ((float) juce::MathConstants<double>::pi * cutoffHz / (float) sampleRate);
            a = g / (1.0f + g);
        }

        void setResonance01 (float r01)
        {
            res01 = clampf (r01, 0.0f, 0.999f);
            resCurved = std::pow (res01, 1.7f);
            K = 0.12f + 3.2f * resCurved;
        }

        void setFeedbackHpHz (float hz)
        {
            feedbackHpHz = clampf (hz, 10.0f, 600.0f);
            const float x = -2.0f * (float) juce::MathConstants<double>::pi * feedbackHpHz / (float) sampleRate;
            fbHp_a = std::exp (x);
        }

        float process (float x)
        {
            float fb = y4;

            fbHp_z = fbHp_a * fbHp_z + (1.0f - fbHp_a) * fb;
            fb = fb - fbHp_z;

            const float fbDrive = 1.0f + 1.10f * resCurved;
            fb = std::tanh (fb * fbDrive) / fbDrive;

            float u = x - K * fb;

            const float y1 = onePole (u,  z1);
            const float y2 = onePole (y1, z2);
            const float y3 = onePole (y2, z3);
            y4 = onePole (y3, z4);

            const float comp = 1.0f / (1.0f + 0.45f * res01);
            return y4 * comp;
        }

        double sampleRate = 44100.0;
        float cutoffHz = 1200.0f;

        float res01 = 0.0f;
        float resCurved = 0.0f;
        float K = 0.2f;

        float a = 0.0f;

        float z1 = 0.0f, z2 = 0.0f, z3 = 0.0f, z4 = 0.0f;
        float y4 = 0.0f;

        float feedbackHpHz = 90.0f;
        float fbHp_a = 0.0f;
        float fbHp_z = 0.0f;

        static inline float onePole (float x, float& z, float a)
        {
            const float v = a * (x - z);
            const float y = v + z;
            z = y + v;
            return y;
        }

        float onePole (float x, float& z) const
        {
            return onePole (x, z, a);
        }
    };

    //==================== Filter 2: SVF (Prophet-ish TPT SVF + subtle nonlinearity) ====================
    struct ProphetSVF
    {
        void setSampleRate (double sr)
        {
            sampleRate = sr;
            // Smoothing coefficient - about 5ms
            smoothCoeff = 1.0f - std::exp (-1.0f / (float) (sampleRate * 0.005));
        }
        
        void reset()
        {
            ic1 = ic2 = 0.0f;
            cutoffHz = 1200.0f;
            Q = 0.707f;
            G = 0.0f;
            Gtarget = 0.0f;
            K = 1.414f;
            Ktarget = 1.414f;
        }

        void setCutoff (float hz)
        {
            const float nyq = 0.5f * (float) sampleRate;
            cutoffHz = clampf (hz, 20.0f, nyq * 0.48f);

            Gtarget = std::tan ((float) juce::MathConstants<double>::pi * cutoffHz / (float) sampleRate);
        }

        void setResonance01 (float r01)
        {
            res01 = clampf (r01, 0.0f, 0.999f);

            // Tamer resonance - musical not spiky
            const float r = std::pow (res01, 1.7f);
            Q = 0.65f + r * 6.0f;

            Ktarget = 1.0f / Q;
        }

        // Two-pole lowpass
        float processLP (float x)
        {
            // Smooth both G and K to prevent any clicks
            G += (Gtarget - G) * smoothCoeff;
            K += (Ktarget - K) * smoothCoeff;
            
            // Update coefficients with smoothed values
            const float denom = 1.0f + G * (G + K);
            const float ca1 = 1.0f / denom;
            const float ca2 = G * ca1;
            const float ca3 = G * ca2;

            // Very gentle input conditioning
            const float nl = 1.0f + 0.05f * res01;
            x = std::tanh (x * nl);

            // Clean feedback
            const float v3 = x - ic2;
            const float v1 = ca1 * ic1 + ca2 * v3;
            const float v2 = ic2 + ca2 * ic1 + ca3 * v3;

            // Very soft limiting - more headroom, gentler knee
            const float newIc1 = 2.0f * v1 - ic1;
            const float newIc2 = 2.0f * v2 - ic2;
            ic1 = softLimit (newIc1);
            ic2 = softLimit (newIc2);

            return v2;
        }

        // resonance loudness compensation helper
        float getResComp() const
        {
            return 1.0f / (1.0f + 0.3f * res01);
        }

        double sampleRate = 44100.0;
        float cutoffHz = 1200.0f;
        float res01 = 0.0f;

        float Q = 0.707f;
        float K = 1.414f;
        float Ktarget = 1.414f;

        float G = 0.0f;
        float Gtarget = 0.0f;
        float smoothCoeff = 0.1f;

        float ic1 = 0.0f, ic2 = 0.0f;

        // Very gentle soft limiter with wide linear range
        static inline float softLimit (float x)
        {
            // Linear up to ±2, then gentle curve
            if (x > 2.0f)
                return 2.0f + std::tanh ((x - 2.0f) * 0.5f) * 2.0f;
            if (x < -2.0f)
                return -2.0f + std::tanh ((x + 2.0f) * 0.5f) * 2.0f;
            return x;
        }
    };

    //==================== Filter 3: sweet Prophet-style 4-pole LPF ====================
    struct ProphetSweetLPF
    {
        void setSampleRate (double sr)
        {
            sampleRate = sr;
            setFeedbackDcHz (feedbackDcHz);
            setCutoff (cutoffHz);
        }

        void reset()
        {
            z1 = z2 = z3 = z4 = 0.0f;
            y4 = 0.0f;
            fbDc = 0.0f;
        }

        void setCutoff (float hz)
        {
            const float nyq = 0.5f * (float) sampleRate;
            cutoffHz = clampf (hz, 18.0f, nyq * 0.46f);

            const float g = std::tan ((float) juce::MathConstants<double>::pi * cutoffHz / (float) sampleRate);
            a = g / (1.0f + g);

            const float logLo = std::log2 (18.0f);
            const float logHi = std::log2 (nyq * 0.46f);
            cutoffNorm = clampf ((std::log2 (cutoffHz) - logLo) / (logHi - logLo), 0.0f, 1.0f);
        }

        void setResonance01 (float r01)
        {
            res01 = clampf (r01, 0.0f, 0.999f);
            const float s = res01 * res01 * (3.0f - 2.0f * res01);
            resCurved = std::pow (s, 1.18f);
            K = 0.04f + 3.72f * resCurved;
        }

        void setFeedbackDcHz (float hz)
        {
            feedbackDcHz = clampf (hz, 4.0f, 80.0f);
            const float x = -2.0f * (float) juce::MathConstants<double>::pi * feedbackDcHz / (float) sampleRate;
            fbDcA = std::exp (x);
        }

        float process (float x)
        {
            const float lowRegion = 1.0f - cutoffNorm;
            const float highRegion = cutoffNorm;
            const float r = resCurved;

            const float inputDrive = 1.02f + 0.10f * r + 0.05f * lowRegion;
            const float input = softNorm (x, inputDrive);

            float fb = y4;
            fbDc = fbDcA * fbDc + (1.0f - fbDcA) * fb;
            fb -= fbDc * (0.18f + 0.20f * r);

            const float fbDrive = 1.04f + 0.42f * r + 0.10f * highRegion * r;
            fb = softNorm (fb, fbDrive);

            const float lowResHold = 1.0f + 0.30f * r * lowRegion;
            const float u = input - K * lowResHold * fb;

            const float stageDriveA = 1.02f + 0.10f * r;
            const float stageDriveB = 1.01f + 0.07f * r + 0.04f * lowRegion;

            const float y1 = stage (u,  z1, stageDriveA);
            const float y2 = stage (y1, z2, stageDriveB);
            const float y3 = stage (y2, z3, stageDriveB);
            y4 = stage (y3, z4, 1.01f + 0.05f * r);

            const float body = 1.0f + 0.18f * r + 0.24f * r * lowRegion;
            const float peakTrim = 1.0f / (1.0f + 0.08f * r * highRegion);
            return softNorm (y4 * body * peakTrim, 1.01f + 0.06f * r);
        }

        double sampleRate = 44100.0;
        float cutoffHz = 1200.0f;
        float cutoffNorm = 0.5f;

        float res01 = 0.0f;
        float resCurved = 0.0f;
        float K = 0.04f;

        float a = 0.0f;
        float z1 = 0.0f, z2 = 0.0f, z3 = 0.0f, z4 = 0.0f;
        float y4 = 0.0f;

        float feedbackDcHz = 14.0f;
        float fbDcA = 0.0f;
        float fbDc = 0.0f;

        static inline float softNorm (float x, float drive)
        {
            return std::tanh (x * drive) / drive;
        }

        float stage (float x, float& z, float drive) const
        {
            const float conditioned = softNorm (x, drive);
            const float v = a * (conditioned - z);
            const float y = v + z;
            z = y + v;
            return y;
        }
    };

    //==================== Separate Prophet-style resonant HPF ====================
    struct ProphetSweetHPF
    {
        void setSampleRate (double sr)
        {
            sampleRate = sr;
            setCutoff (cutoffHz);
            setResonance01 (res01);
        }

        void reset()
        {
            ic1 = ic2 = 0.0f;
        }

        void setCutoff (float hz)
        {
            const float nyq = 0.5f * (float) sampleRate;
            cutoffHz = clampf (hz, 18.0f, nyq * 0.46f);

            G = std::tan ((float) juce::MathConstants<double>::pi * cutoffHz / (float) sampleRate);

            const float logLo = std::log2 (18.0f);
            const float logHi = std::log2 (nyq * 0.46f);
            cutoffNorm = clampf ((std::log2 (cutoffHz) - logLo) / (logHi - logLo), 0.0f, 1.0f);
        }

        void setResonance01 (float r01)
        {
            res01 = clampf (r01, 0.0f, 0.999f);
            const float s = res01 * res01 * (3.0f - 2.0f * res01);
            resCurved = std::pow (s, 1.10f);

            const float q = 0.66f + 5.4f * resCurved;
            K = 1.0f / q;
        }

        float process (float x)
        {
            const float lowRegion = 1.0f - cutoffNorm;
            const float r = resCurved;

            const float input = softNorm (x, 1.01f + 0.035f * lowRegion + 0.05f * r);

            const float denom = 1.0f + G * (G + K);
            const float a1 = 1.0f / denom;
            const float a2 = G * a1;
            const float a3 = G * a2;

            const float v3 = input - ic2;
            const float band = a1 * ic1 + a2 * v3;
            const float low = ic2 + a2 * ic1 + a3 * v3;
            const float high = input - K * band - low;

            ic1 = softLimit (2.0f * band - ic1);
            ic2 = softLimit (2.0f * low - ic2);

            const float peakBloom = band * r * (0.18f + 0.42f * lowRegion);
            const float body = 1.0f + 0.10f * r + 0.20f * r * lowRegion;
            const float trim = 1.0f / (1.0f + 0.08f * r * cutoffNorm);

            return softNorm ((high + peakBloom) * body * trim, 1.01f + 0.06f * r);
        }

        double sampleRate = 44100.0;
        float cutoffHz = 18.0f;
        float cutoffNorm = 0.0f;

        float res01 = 0.0f;
        float resCurved = 0.0f;
        float K = 1.5f;
        float G = 0.0f;

        float ic1 = 0.0f, ic2 = 0.0f;

        static inline float softNorm (float x, float drive)
        {
            return std::tanh (x * drive) / drive;
        }

        static inline float softLimit (float x)
        {
            if (x > 2.6f)
                return 2.6f + std::tanh ((x - 2.6f) * 0.45f) * 2.0f;
            if (x < -2.6f)
                return -2.6f + std::tanh ((x + 2.6f) * 0.45f) * 2.0f;
            return x;
        }
    };

    //==================== P06-style ZDF high-pass ====================
    struct ProphetZDFHPF
    {
        void setSampleRate (double sr)
        {
            sampleRate = juce::jmax (1.0, sr);
            setCutoff (cutoffHz);
            setResonance01 (res01);
        }

        void reset()
        {
            z1 = z2 = z3 = z4 = 0.0f;
            y4 = 0.0f;
            peakMemory = 0.0f;
            peakIc1 = peakIc2 = 0.0f;
        }

        void setCutoff (float hz)
        {
            const float nyq = 0.5f * (float) sampleRate;
            cutoffHz = clampf (hz, 18.0f, nyq * 0.46f);

            const float g = std::tan ((float) juce::MathConstants<double>::pi * cutoffHz / (float) sampleRate);
            a = g / (1.0f + g);

            const float logLo = std::log2 (18.0f);
            const float logHi = std::log2 (nyq * 0.46f);
            cutoffNorm = clampf ((std::log2 (cutoffHz) - logLo) / (logHi - logLo), 0.0f, 1.0f);
        }

        void setResonance01 (float r01)
        {
            res01 = clampf (r01, 0.0f, 0.999f);
            const float s = res01 * res01 * (3.0f - 2.0f * res01);
            resCurved = std::pow (s, 1.08f);
            K = 0.035f + 1.72f * resCurved;
        }

        float process (float x)
        {
            const float lowRegion = 1.0f - cutoffNorm;
            const float highRegion = cutoffNorm;
            const float r = resCurved;

            const float input = softNorm (x, 1.01f + 0.10f * r + 0.045f * lowRegion);

            float fb = softNorm (y4, 1.02f + 0.52f * r + 0.10f * highRegion * r);
            const float resHold = 1.0f + 0.26f * r * lowRegion;
            const float u = input - K * resHold * fb;

            const float h1 = stageHP (u,  z1, 1.015f + 0.12f * r);
            const float h2 = stageHP (h1, z2, 1.010f + 0.09f * r + 0.04f * lowRegion);
            const float h3 = stageHP (h2, z3, 1.008f + 0.07f * r);
            y4 = stageHP (h3, z4, 1.006f + 0.055f * r);

            const float resonantBand = (h1 - y4) * r * (0.20f + 0.40f * lowRegion);
            const float body = 1.0f + 0.10f * r + 0.18f * r * lowRegion;
            const float trim = 1.0f / (1.0f + 0.07f * r * highRegion);

            return softNorm ((y4 + resonantBand) * body * trim, 1.01f + 0.07f * r);
        }

        float processBloom (float x)
        {
            const float lowRegion = 1.0f - cutoffNorm;
            const float highRegion = cutoffNorm;
            const float r = std::pow (res01, 2.20f);
            const float sing = std::pow (r, 0.82f);
            const float overRes = clampf ((res01 - 0.68f) / 0.32f, 0.0f, 1.0f);
            const float topTame = overRes * overRes * (3.0f - 2.0f * overRes);

            const float input = softNorm (x, 1.014f + 0.075f * r + 0.045f * lowRegion);

            const float g = a / juce::jmax (0.0001f, 1.0f - a);
            const float q = 0.78f + 6.20f * sing * (1.0f - 0.18f * topTame);
            const float k = 1.0f / q;
            const float denom = 1.0f + g * (g + k);
            const float bpA1 = 1.0f / denom;
            const float bpA2 = g * bpA1;
            const float bpA3 = g * bpA2;

            const float memoryTame = 1.0f - 0.42f * topTame;
            const float peakInput = softNorm (input + peakMemory * (0.04f + 0.12f * r) * memoryTame,
                                              1.01f + 0.11f * r);
            const float bpV3 = peakInput - peakIc2;
            const float peakBand = bpA1 * peakIc1 + bpA2 * bpV3;
            const float peakLow = peakIc2 + bpA2 * peakIc1 + bpA3 * bpV3;

            peakIc1 = softLimit (2.0f * peakBand - peakIc1);
            peakIc2 = softLimit (2.0f * peakLow - peakIc2);

            const float peakRing = clampf (0.72f + 0.20f * sing - 0.24f * cutoffNorm - 0.055f * topTame,
                                           0.46f, 0.920f);
            peakMemory = softLimit (peakMemory * peakRing
                                    + peakBand * (1.0f - peakRing) * (1.0f + 1.70f * sing) * memoryTame);

            const float peakTame = 1.0f - 0.48f * topTame;
            const float resonanceDrive = r * (0.72f + 3.75f * sing) * (0.72f + 0.55f * lowRegion) * peakTame;
            const float resonantPeak = softNorm ((peakBand + peakMemory * (0.45f + 0.60f * lowRegion))
                                                     * resonanceDrive,
                                                 1.01f + 0.16f * r);

            const float u = input - resonantPeak * (0.035f + 0.075f * r);

            const float h1 = stageHP (u,  z1, 1.018f + 0.10f * r);
            const float h2 = stageHP (h1, z2, 1.012f + 0.075f * r + 0.04f * lowRegion);
            const float h3 = stageHP (h2, z3, 1.009f + 0.055f * r);
            y4 = stageHP (h3, z4, 1.007f + 0.042f * r);

            const float body = 1.0f + 0.055f * r + 0.105f * r * lowRegion;
            const float trim = 1.0f / (1.0f + 0.13f * r * highRegion + 0.08f * sing + 0.10f * topTame);

            return softNorm ((y4 + resonantPeak * (1.0f - 0.18f * topTame)) * body * trim,
                             1.01f + 0.065f * r);
        }

        float processPeakOnly (float x)
        {
            if (res01 <= 0.0001f)
            {
                peakMemory *= 0.25f;
                peakIc1 *= 0.25f;
                peakIc2 *= 0.25f;
                return x;
            }

            const float lowRegion = 1.0f - cutoffNorm;
            const float highRegion = cutoffNorm;
            const float r = std::pow (res01, 2.10f);
            const float sing = std::pow (r, 0.78f);
            const float overRes = clampf ((res01 - 0.70f) / 0.30f, 0.0f, 1.0f);
            const float topTame = overRes * overRes * (3.0f - 2.0f * overRes);

            const float input = softNorm (x + peakMemory * (0.018f + 0.050f * r),
                                          1.006f + 0.050f * r);

            const float g = a / juce::jmax (0.0001f, 1.0f - a);
            const float q = 0.70f + 5.90f * sing * (1.0f - 0.16f * topTame);
            const float k = 1.0f / q;
            const float denom = 1.0f + g * (g + k);
            const float bpA1 = 1.0f / denom;
            const float bpA2 = g * bpA1;
            const float bpA3 = g * bpA2;

            const float bpV3 = input - peakIc2;
            const float peakBand = bpA1 * peakIc1 + bpA2 * bpV3;
            const float peakLow = peakIc2 + bpA2 * peakIc1 + bpA3 * bpV3;

            peakIc1 = softLimit (2.0f * peakBand - peakIc1);
            peakIc2 = softLimit (2.0f * peakLow - peakIc2);

            const float memoryTame = 1.0f - 0.36f * topTame;
            const float peakRing = clampf (0.70f + 0.19f * sing - 0.20f * cutoffNorm - 0.040f * topTame,
                                           0.46f, 0.905f);
            peakMemory = softLimit (peakMemory * peakRing
                                    + peakBand * (1.0f - peakRing) * (1.0f + 1.35f * sing) * memoryTame);

            const float peakTame = 1.0f - 0.42f * topTame;
            const float peakDrive = r * (0.45f + 3.10f * sing) * (0.58f + 0.62f * lowRegion) * peakTame;
            const float resonantPeak = softNorm ((peakBand + peakMemory * (0.34f + 0.50f * lowRegion))
                                                     * peakDrive,
                                                 1.005f + 0.11f * r);

            const float dryTrim = 1.0f / (1.0f + 0.035f * sing + 0.035f * highRegion * r);
            const float peakMix = 0.85f - 0.12f * topTame;
            return softNorm (x * dryTrim + resonantPeak * peakMix, 1.006f + 0.030f * r);
        }

        double sampleRate = 44100.0;
        float cutoffHz = 18.0f;
        float cutoffNorm = 0.0f;

        float res01 = 0.0f;
        float resCurved = 0.0f;
        float K = 0.035f;
        float a = 0.0f;

        float z1 = 0.0f, z2 = 0.0f, z3 = 0.0f, z4 = 0.0f;
        float y4 = 0.0f;
        float peakMemory = 0.0f;
        float peakIc1 = 0.0f, peakIc2 = 0.0f;

        static inline float softNorm (float x, float drive)
        {
            return std::tanh (x * drive) / drive;
        }

        static inline float softLimit (float x)
        {
            if (x > 2.8f)
                return 2.8f + std::tanh ((x - 2.8f) * 0.45f) * 2.0f;
            if (x < -2.8f)
                return -2.8f + std::tanh ((x + 2.8f) * 0.45f) * 2.0f;
            return x;
        }

        float stageHP (float x, float& z, float drive) const
        {
            const float conditioned = softNorm (x, drive);
            const float v = a * (conditioned - z);
            const float low = v + z;
            z = softLimit (low + v);
            return conditioned - low;
        }
    };

    //==================== JUCE Synth Sound ====================
    struct SimpleSound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    //==================== Analog-style envelope ====================
    struct AnalogEnvelope
    {
        enum class Style { Amp, Filter, Mod };
        enum class Stage { Idle, Attack, Decay, Sustain, Release };

        void setSampleRate (double sr)
        {
            sampleRate = juce::jmax (1.0, sr);
            legacyAdsr.setSampleRate (sampleRate);
            updateCoefficients();
        }

        void setStyle (Style newStyle)
        {
            style = newStyle;
            updateCoefficients();
        }

        void setCurve (EnvCurve newCurve)
        {
            curve = newCurve;
            updateCoefficients();
        }

        void setParameters (const juce::ADSR::Parameters& newParams)
        {
            params.attack  = juce::jmax (0.0001f, newParams.attack);
            params.decay   = juce::jmax (0.0001f, newParams.decay);
            params.sustain = clampf (newParams.sustain, 0.0f, 1.0f);
            params.release = juce::jmax (0.0001f, newParams.release);

            legacyAdsr.setParameters (params);
            updateCoefficients();
        }

        void reset()
        {
            stage = Stage::Idle;
            value = 0.0f;
            legacyAdsr.reset();
        }

        void noteOn()
        {
            legacyAdsr.noteOn();
            stage = Stage::Attack;
            updateAttackCoefficient();
        }

        void noteOff()
        {
            legacyAdsr.noteOff();

            if (stage != Stage::Idle)
            {
                stage = Stage::Release;
                updateReleaseCoefficient();
            }
        }

        float getNextSample()
        {
            if (curve == EnvCurve::LegacyJuce)
                return legacyAdsr.getNextSample();

            switch (stage)
            {
                case Stage::Idle:
                    value = 0.0f;
                    break;

                case Stage::Attack:
                    value = attackBase + value * attackCoef;
                    if (value >= 1.0f)
                    {
                        value = 1.0f;
                        stage = Stage::Decay;
                    }
                    break;

                case Stage::Decay:
                    value = decayBase + value * decayCoef;
                    if (value <= sustainTarget)
                    {
                        value = sustainTarget;
                        stage = Stage::Sustain;
                    }
                    break;

                case Stage::Sustain:
                    value += (sustainTarget - value) * sustainSlew;
                    break;

                case Stage::Release:
                    value = releaseBase + value * releaseCoef;
                    if (value <= 0.00003f)
                    {
                        value = 0.0f;
                        stage = Stage::Idle;
                    }
                    break;
            }

            return clampf (value, 0.0f, 1.0f);
        }

        bool isActive() const
        {
            if (curve == EnvCurve::LegacyJuce)
                return legacyAdsr.isActive();

            return stage != Stage::Idle;
        }

    private:
        struct Tuning
        {
            float minAttack = 0.0015f;
            float minDecay = 0.0020f;
            float minRelease = 0.0060f;
            float attackScale = 0.65f;
            float decayScale = 0.80f;
            float releaseScale = 1.05f;
            float attackRatio = 0.010f;
            float decayRatio = 0.0008f;
            float releaseRatio = 0.0005f;
            float sustainPower = 1.0f;
            float sustainSlewMs = 12.0f;
        };

        Tuning getTuning() const
        {
            if (curve == EnvCurve::Rev2)
            {
                switch (style)
                {
                    case Style::Amp:
                        return { 0.0018f, 0.0024f, 0.0080f,
                                 0.60f, 0.76f, 0.96f,
                                 0.008f, 0.00055f, 0.00045f,
                                 0.82f, 10.0f };

                    case Style::Filter:
                        return { 0.0008f, 0.0012f, 0.0035f,
                                 0.40f, 0.58f, 0.78f,
                                 0.0035f, 0.00028f, 0.00075f,
                                 1.0f, 5.0f };

                    case Style::Mod:
                        return { 0.0012f, 0.0018f, 0.0055f,
                                 0.50f, 0.68f, 0.86f,
                                 0.006f, 0.00055f, 0.0007f,
                                 1.0f, 8.0f };
                }
            }

            if (curve == EnvCurve::Prophet6)
            {
                switch (style)
                {
                    case Style::Amp:
                        return { 0.0028f, 0.0032f, 0.0120f,
                                 0.70f, 0.88f, 1.12f,
                                 0.010f, 0.00032f, 0.00025f,
                                 0.74f, 18.0f };

                    case Style::Filter:
                        return { 0.0010f, 0.0016f, 0.0045f,
                                 0.48f, 0.66f, 0.86f,
                                 0.005f, 0.00022f, 0.00065f,
                                 1.02f, 6.0f };

                    case Style::Mod:
                        return { 0.0018f, 0.0022f, 0.0075f,
                                 0.58f, 0.78f, 0.94f,
                                 0.008f, 0.00055f, 0.00065f,
                                 1.0f, 10.0f };
                }
            }

            if (curve == EnvCurve::Prophet08Snap)
            {
                switch (style)
                {
                    case Style::Amp:
                        return { 0.0012f, 0.0018f, 0.0065f,
                                 0.52f, 0.70f, 0.86f,
                                 0.0055f, 0.00042f, 0.00045f,
                                 0.78f, 8.0f };

                    case Style::Filter:
                        return { 0.0007f, 0.0010f, 0.0032f,
                                 0.34f, 0.50f, 0.68f,
                                 0.0024f, 0.00022f, 0.00070f,
                                 0.98f, 4.0f };

                    case Style::Mod:
                        return { 0.0009f, 0.0014f, 0.0048f,
                                 0.42f, 0.58f, 0.76f,
                                 0.0040f, 0.00042f, 0.00070f,
                                 1.0f, 6.0f };
                }
            }

            if (curve == EnvCurve::Prophet08Punch)
            {
                switch (style)
                {
                    case Style::Amp:
                        return { 0.0015f, 0.0020f, 0.0070f,
                                 0.46f, 0.64f, 0.82f,
                                 0.0038f, 0.00028f, 0.00038f,
                                 0.68f, 7.0f };

                    case Style::Filter:
                        return { 0.0006f, 0.0009f, 0.0028f,
                                 0.30f, 0.44f, 0.64f,
                                 0.0018f, 0.00018f, 0.00060f,
                                 0.94f, 3.5f };

                    case Style::Mod:
                        return { 0.0008f, 0.0012f, 0.0042f,
                                 0.36f, 0.52f, 0.72f,
                                 0.0030f, 0.00035f, 0.00062f,
                                 0.98f, 5.0f };
                }
            }

            switch (style)
            {
                case Style::Amp:
                    return { 0.0025f, 0.0030f, 0.0100f,
                             0.72f, 0.92f, 1.18f,
                             0.012f, 0.0007f, 0.00035f,
                             0.72f, 16.0f };

                case Style::Filter:
                    return { 0.0012f, 0.0018f, 0.0040f,
                             0.52f, 0.70f, 0.82f,
                             0.006f, 0.00045f, 0.0008f,
                             1.0f, 6.0f };

                case Style::Mod:
                    return { 0.0020f, 0.0025f, 0.0070f,
                             0.64f, 0.82f, 0.95f,
                             0.010f, 0.0008f, 0.0008f,
                             1.0f, 10.0f };
            }

            return {};
        }

        float secondsToSamples (float seconds) const
        {
            return juce::jmax (1.0f, seconds * (float) sampleRate);
        }

        static float coefForSamples (float samples, float distance, float targetRatio)
        {
            distance = juce::jmax (0.0001f, distance);
            targetRatio = juce::jmax (0.00001f, targetRatio);
            return std::exp (-std::log ((distance + targetRatio) / targetRatio) / juce::jmax (1.0f, samples));
        }

        void updateAttackCoefficient()
        {
            const auto t = getTuning();
            const float samples = secondsToSamples (juce::jmax (t.minAttack, params.attack * t.attackScale));
            attackCoef = coefForSamples (samples, 1.0f - value, t.attackRatio);
            attackBase = (1.0f + t.attackRatio) * (1.0f - attackCoef);
        }

        void updateReleaseCoefficient()
        {
            const auto t = getTuning();
            const float samples = secondsToSamples (juce::jmax (t.minRelease, params.release * t.releaseScale));
            releaseCoef = coefForSamples (samples, value, t.releaseRatio);
            releaseBase = -t.releaseRatio * (1.0f - releaseCoef);
        }

        void updateCoefficients()
        {
            const auto t = getTuning();

            sustainTarget = std::pow (params.sustain, t.sustainPower);
            sustainSlew = 1.0f - std::exp (-1.0f / secondsToSamples (t.sustainSlewMs * 0.001f));

            updateAttackCoefficient();

            const float decaySamples = secondsToSamples (juce::jmax (t.minDecay, params.decay * t.decayScale));
            decayCoef = coefForSamples (decaySamples, 1.0f - sustainTarget, t.decayRatio);
            decayBase = (sustainTarget - t.decayRatio) * (1.0f - decayCoef);

            if (stage == Stage::Release)
                updateReleaseCoefficient();
        }

        double sampleRate = 44100.0;
        Style style = Style::Amp;
        EnvCurve curve = EnvCurve::Default;
        Stage stage = Stage::Idle;
        juce::ADSR::Parameters params { 0.005f, 0.2f, 0.8f, 0.25f };
        juce::ADSR legacyAdsr;

        float value = 0.0f;
        float sustainTarget = 0.8f;
        float sustainSlew = 0.001f;
        float attackCoef = 0.0f, attackBase = 1.0f;
        float decayCoef = 0.0f, decayBase = 0.0f;
        float releaseCoef = 0.0f, releaseBase = 0.0f;
    };

    enum class ModEnvDest
    {
        Osc1Pitch = 0,
        Osc2Pitch,
        Osc1And2Pitch,
        Osc1Shape,
        Osc2Shape,
        FilterCutoff,
        Noise
    };

    //==================== Voice ====================
    class Voice final : public juce::SynthesiserVoice
    {
    public:
        Voice();

        bool canPlaySound (juce::SynthesiserSound* s) override;
        void startNote (int midiNoteNumber, float velocity, juce::SynthesiserSound*, int) override;
        void stopNote (float velocity, bool allowTailOff) override;

        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples) override;
        void setSampleRate (double sr);

        void setParams (
            float osc1Semi, float osc1FineCents, OscWave osc1Wave, float osc1ShapeMod, bool oscSync,
            float osc2Semi, float osc2FineCents, OscWave osc2Wave, float osc2ShapeMod,
            float oscMix, float mixSub, float mixNoise,
            float panSpread,
            bool panWideEnabled,
            float hpCutoffHz, float hpResonance01, float hpEnvAmt01, HPFType hpfType,
            float cutoffHz, float resonance01, float filterEnvAmt01,
            const juce::ADSR::Parameters& filterAdsr,
            const juce::ADSR::Parameters& ampAdsr,
            ModEnvDest modDest,
            float modAmountBipolar,
            float modVelAmountBipolar,
            const juce::ADSR::Parameters& modAdsr,
            float slop01,
            float masterGain01,
            float filterDrive01,
            DriveMode driveMode,
            bool voiceCardEnabled,
            bool bodyEnabled,
            float voiceCardAmount,
            float voiceCardWarmth,
            float voiceCardFilterVar,
            float voiceCardEnvVar,
            float voiceCardCircuit,
            FilterType filterType,
            float pitchBendSemis,
            float lfoValue,
            LFODest lfoDest,
            float lfoAmount,
            float modWheelValue,
            ModWheelDest modWheelDest,
            SlopMode slopMode,
            SubShape subShape,
            SawTone sawTone,
            EnvCurve envCurve
        );

        void setPanProvider (std::function<float()> provider) { getNextPan = std::move (provider); }
        void setSamplePositionProvider (std::function<uint64_t()> provider) { getSamplePosition = std::move (provider); }

    private:
        static inline float midiNoteToHz (int midiNote)
        {
            return 440.0f * std::pow (2.0f, (midiNote - 69) / 12.0f);
        }
        static inline float centsToRatio (float cents) { return std::pow (2.0f, cents / 1200.0f); }
        static inline float softSat (float x) { return std::tanh (x); }

        float getFreeRunPhase (float hz, float phaseOffset, float rateTrim) const
        {
            const auto samplePosition = getSamplePosition ? getSamplePosition() : 0;
            const double seconds = sampleRate > 0.0 ? (double) samplePosition / sampleRate : 0.0;
            const double cycles = (double) phaseOffset + seconds * (double) hz * (double) rateTrim;
            return (float) (cycles - std::floor (cycles));
        }

        static inline float voiceCardDrivePush (float x, float drive01, float body)
        {
            const float d = clampf (drive01, 0.0f, 1.0f);
            if (d <= 0.0f)
                return x;

            const float tone = std::pow (d, 1.05f);
            const float inputGain = lerpf (1.0f, 8.5f, tone);
            const float bias = 0.030f * tone;
            const float shapeDrive = 1.0f + 0.95f * tone;

            const float pushed = x * inputGain;
            const float shaped = (std::tanh ((pushed + bias) * shapeDrive)
                               - std::tanh (bias * shapeDrive)) / std::tanh (shapeDrive);

            const float even = shaped * std::abs (shaped) * (0.075f * tone);
            const float lowPush = body * (0.25f + 1.75f * tone);
            const float thick = shaped * lerpf (1.0f, 1.75f, tone) + even + lowPush * tone;

            return lerpf (x, thick, d);
        }

        static inline float voiceCardDriveAnimated (float x, float drive01, float body, float motion)
        {
            const float d = clampf (drive01, 0.0f, 1.0f);
            if (d <= 0.0f)
                return x;

            const float tone = std::pow (d, 1.02f);
            const float driveGain = lerpf (1.0f, 8.9f, tone);
            const float curveMotion = 1.0f + motion * (0.055f * tone) + body * (0.035f * tone);
            const float bias = 0.026f * tone + motion * (0.018f * tone);

            const float lowPush = body * (0.18f + 1.60f * tone) * tone;
            const float pushed = x * driveGain * curveMotion + lowPush;

            const float bend = 0.30f + 0.18f * tone;
            const float rounded = pushed / (1.0f + bend * std::abs (pushed));

            const float triodeDrive = 0.86f + 0.50f * tone;
            const float triode = (std::tanh ((pushed + bias) * triodeDrive)
                               - std::tanh (bias * triodeDrive)) / triodeDrive;

            const float even = rounded * std::abs (rounded) * (0.060f + 0.035f * tone);
            const float preservedShape = pushed * (0.16f - 0.045f * tone);
            const float animated = (rounded * lerpf (0.82f, 1.24f, tone))
                                 + (triode * (0.18f + 0.22f * tone))
                                 + preservedShape
                                 + even
                                 + lowPush * 0.42f;

            return lerpf (x, animated, d);
        }

        static inline float voiceCardDriveAnimatedPush (float x, float drive01, float body, float motion)
        {
            const float d = clampf (drive01, 0.0f, 1.0f);
            if (d <= 0.0f)
                return x;

            const float tone = std::pow (d, 1.0f);
            const float driveGain = lerpf (1.0f, 10.4f, tone);
            const float curveMotion = 1.0f + motion * (0.070f * tone) + body * (0.050f * tone);
            const float bias = 0.030f * tone + motion * (0.022f * tone);

            const float lowPush = body * (0.26f + 2.05f * tone) * tone;
            const float pushed = x * driveGain * curveMotion + lowPush;

            const float bend = 0.27f + 0.16f * tone;
            const float rounded = pushed / (1.0f + bend * std::abs (pushed));

            const float triodeDrive = 0.92f + 0.62f * tone;
            const float triode = (std::tanh ((pushed + bias) * triodeDrive)
                               - std::tanh (bias * triodeDrive)) / triodeDrive;

            const float even = rounded * std::abs (rounded) * (0.070f + 0.045f * tone);
            const float preservedShape = pushed * (0.18f - 0.040f * tone);
            const float animated = (rounded * lerpf (0.92f, 1.42f, tone))
                                 + (triode * (0.22f + 0.26f * tone))
                                 + preservedShape
                                 + even
                                 + lowPush * 0.50f;

            return lerpf (x, animated, d);
        }

        static inline void panGains (float pan, float& gL, float& gR)
        {
            pan = clampf (pan, -1.0f, 1.0f);
            const float angle = (pan + 1.0f) * 0.25f * (float) juce::MathConstants<double>::pi;
            gL = std::cos (angle);
            gR = std::sin (angle);
        }

        static inline float prophetBodyStage (float x, float& lowState, float lowCoeff)
        {
            lowState += (x - lowState) * lowCoeff;

            const float lowBloom = lowState * 0.105f;
            const float pushed = x * 1.08f + lowBloom;
            const float rounded = std::tanh (pushed * 0.86f) / std::tanh (0.86f);
            const float even = rounded * std::abs (rounded) * 0.014f;
            const float compressed = rounded / (1.0f + 0.105f * std::abs (rounded));

            return compressed * 0.895f + even + lowBloom * 0.045f;
        }

        static inline float voiceCardCircuitStage (float x, float drive, float tone)
        {
            const float d = clampf (drive, 0.0f, 1.0f);
            const float gain = 1.0f + 0.48f * d;
            const float bias = tone * 0.018f * d;
            const float shaped = (std::tanh ((x + bias) * gain) - std::tanh (bias * gain)) / std::tanh (gain);
            const float even = shaped * std::abs (shaped) * (tone * 0.040f * d);
            const float trim = 1.0f - 0.075f * d;

            return (lerpf (x, shaped + even, 0.62f) * trim);
        }

        static inline float sequentialMixerStage (float x, float& lowState, float lowCoeff)
        {
            lowState += (x - lowState) * lowCoeff;

            const float body = lowState * 0.070f;
            const float pushed = x * 1.045f + body;
            const float rounded = std::tanh (pushed * 0.92f) / std::tanh (0.92f);
            const float even = rounded * std::abs (rounded) * 0.010f;

            return rounded * 0.985f + even + body * 0.040f;
        }

        void updateDriftTarget();
        void updateAnalogDriftTargets();
        float processAnalogNoise (float rawNoise, float oscBus, float noiseLevel);

        double sampleRate = 44100.0;

        MorphOsc osc1, osc2;

        // Both filter types available
        ProphetSweetHPF filterHPF, filterHPF_R;
        ProphetZDFHPF filterZDFHPF, filterZDFHPF_R;
        ProphetZDF4P filterZDF, filterZDF_R;
        ProphetSweetLPF filterP06, filterP06_R;
        ProphetSVF svf1, svf2, svf1_R, svf2_R;

        FilterType currentFilterType = FilterType::ZDF;
        HPFType currentHPFType = HPFType::SweetSVF;

        AnalogEnvelope filterEnv, ampEnv, modEnv;

        juce::Random rng;

        int midiNote = 60;
        float noteHz = 261.626f;
        float velocity01 = 0.8f;

        float pan = 0.0f;
        float panSpread01 = 0.0f;
        float smoothedPanSpread = 0.0f;
        bool panWideEnabled = true;
        float subPhase = 0.0f;

        // osc params
        float osc1Semi = 0.0f;
        float osc1FineCents = 0.0f;
        OscWave osc1Wave = OscWave::Saw;
        float osc1Shape = 0.0f;
        bool  oscSync = false;

        float osc2Semi = 0.0f;
        float osc2FineCents = 0.0f;
        OscWave osc2Wave = OscWave::Saw;
        float osc2Shape = 0.0f;

        // mixer
        float oscMix = 0.5f, mixSub = 0.0f, mixNoise = 0.0f;
        SubShape subShape = SubShape::Sine;
        SawTone sawTone = SawTone::Classic;

        // filter control
        float hpCutoffBaseHz = 18.0f;
        float hpResonance01 = 0.0f;
        float hpEnvAmt01 = 0.0f;
        float cutoffBaseHz = 1200.0f;
        float resonance01 = 0.15f;
        float filterEnvAmt01 = 0.35f;

        float cutoffCalSemis = 0.0f;
        float voiceCardCutoffSemis = 0.0f;
        float voiceCardResOffset = 0.0f;
        float voiceCardOscTilt = 0.0f;
        float voiceCardAmpTrim = 1.0f;
        float voiceCardStereoTilt = 0.0f;
        float voiceCardEnvScale = 1.0f;
        float voiceCardCircuitDrive = 0.0f;
        float voiceCardTone = 0.0f;
        float voiceCardAnalogSkew = 0.0f;
        float voiceCardAnalogWarmth = 0.0f;
        float hpCutoffSmoothHz = 18.0f;
        float cutoffSmoothHz = 1200.0f;
        float filterDrive01 = 0.0f;
        DriveMode driveMode = DriveMode::Animated;
        bool voiceCardEnabled = false;
        bool bodyEnabled = false;
        float voiceCardAmount = 0.55f;
        float voiceCardWarmth = 0.65f;
        float voiceCardFilterVar = 0.35f;
        float voiceCardEnvVar = 0.40f;
        float voiceCardCircuit = 0.35f;
        float smoothedFilterDrive01 = 0.0f;
        float driveBodyState = 0.0f;
        float driveBodyCoeff = 0.01f;
        float mixerGlueState = 0.0f;
        float mixerGlueStateR = 0.0f;
        float mixerGlueCoeff = 0.01f;
        float singleSpreadState = 0.0f;
        float singleSpreadCoeff = 0.01f;
        float noiseFastState = 0.0f;
        float noiseBodyState = 0.0f;
        float noiseDcState = 0.0f;
        float noiseGlueState = 0.0f;
        float noiseFastCoeff = 0.5f;
        float noiseBodyCoeff = 0.1f;
        float noiseDcCoeff = 0.001f;
        float noiseGlueCoeff = 0.01f;
        float outputBodyState = 0.0f;
        float outputBodyStateR = 0.0f;
        float outputBodyCoeff = 0.01f;
        float noteOnFade = 1.0f;
        float noteOnFadeInc = 1.0f;
        float voiceCarryFade = 0.0f;
        float voiceCarryFadeDec = 1.0f;
        float voiceCarryL = 0.0f;
        float voiceCarryR = 0.0f;
        float lastVoiceOutL = 0.0f;
        float lastVoiceOutR = 0.0f;

        // Env3 modulation
        ModEnvDest modDest = ModEnvDest::Osc1Pitch;
        float modAmount = 0.0f;
        float modVelAmt = 0.0f;

        // Pitch bend & LFO
        float pitchBendSemis = 0.0f;
        float lfoValue = 0.0f;
        LFODest lfoDest = LFODest::Off;
        float lfoAmount = 0.0f;

        // Mod wheel
        float modWheelValue = 0.0f;
        ModWheelDest modWheelDest = ModWheelDest::LFOAmount;

        // Smoothed modulation values (prevent zipper noise)
        float smoothedPitchBend = 0.0f;
        float smoothedLfoAmount = 0.0f;
        float smoothedModWheel = 0.0f;
        float modSmoothCoeff = 0.001f;

        // "magic"
        float slop01 = 0.15f;
        SlopMode slopMode = SlopMode::Classic;
        float baseDetuneCents = 0.0f;
        float driftCents = 0.0f;
        float driftTargetCents = 0.0f;
        float driftSlew = 0.0f;
        int driftSampleCounter = 0;

        float osc1VoiceCents = 0.0f;
        float osc2VoiceCents = 0.0f;
        float osc1DriftCents = 0.0f;
        float osc2DriftCents = 0.0f;
        float osc1DriftTargetCents = 0.0f;
        float osc2DriftTargetCents = 0.0f;

        float slopPhaseA = 0.0f;
        float slopPhaseB = 0.0f;
        float slopPhaseC = 0.0f;
        float slopRateA = 0.08f;
        float slopRateB = 0.13f;
        float slopRateC = 0.05f;

        float osc1FreeRunPhaseOffset = 0.0f;
        float osc2FreeRunPhaseOffset = 0.0f;
        float subFreeRunPhaseOffset = 0.0f;
        float osc1FreeRunRateTrim = 1.0f;
        float osc2FreeRunRateTrim = 1.0f;

        float masterGain01 = 0.8f;
        float envModSemitonesMax = 60.0f;

        std::function<float()> getNextPan;
        std::function<uint64_t()> getSamplePosition;
    };

    //==================== Pan spread helper ====================
    float getBalancedPan (float panSpread01);

    juce::Synthesiser synth;
    APVTS apvts;

    // Global LFO
    GlobalLFO globalLFO;
    float currentLFOValue = 0.0f;

    // Pitch bend and mod wheel (MIDI or UI)
    float pitchBendValue = 0.0f;   // -1 to 1
    float modWheelValue = 0.0f;    // 0 to 1

    // Host tempo
    double hostBPM = 120.0;

    std::atomic<int> panFlip { 0 };
    juce::Random panRng;
    uint64_t globalSampleCounter = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Prophet06LiteAudioProcessor)
};
