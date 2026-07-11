# Polyraw Synth Structure

This document is the working reference for Polyraw's identity, feature set, and front-panel direction.

Polyraw is not a Prophet-5 clone and should not chase an old, unstable, purely vintage sound. The goal is a modern Sequential-inspired analog polysynth with Prophet-08 / Rev2 architecture, modulation depth, and playability, shaped by Polyraw's own creamy, sweet, musical analog character.

## Core Identity

Polyraw should feel like a hardware instrument, not a modern software synth with hidden pages.

The north star:

- Modern Sequential-inspired analog tone.
- Prophet-08 / Rev2 inspired oscillator layout, modulation, performance control, and workflow.
- A sweet, creamy, expressive low-pass filter character that remains one of Polyraw's strongest sound pillars.
- Immediate front-panel control.
- Deep enough to be expressive, but never bloated.
- No giant hidden menus or software workstation behavior.

Polyraw should grow through musical, understandable controls. If a feature is confusing, hard to verify, or mostly creates harsh/unwanted sounds, it should be removed, simplified, or skipped.

Most new features should obey this rule:

**Off or zero amount should preserve the current loved core sound whenever the feature is not intentionally part of the always-on voice character.**

Some calibrated voice-level behavior, such as final Body or Voice Card tuning, may become part of the default sound once it is fully refined.

## Direction Decision: Rev2 / Prophet-08, Not Poly Mod

Poly Mod was tested as an experiment and rejected for Polyraw.

Reasons:

- It pushes the synth toward audio-rate FM/cross-mod behavior.
- It often makes pitch unstable or out of tune.
- It is difficult to verify without a Prophet-06 nearby.
- It does not fit the current Polyraw sound goal by ear.
- It feels less understandable than Prophet-08 / Rev2 modulation.

Final rule:

**Polyraw will not include a Poly Mod section.**

The modulation direction is now Prophet-08 / Rev2 style: clear sources, clear destinations, clear amounts, musical ranges, and predictable behavior.

## Voice Count

Current development voice count:

- 6 voices.

Planned 1.0 target:

- 8 voices.

Polyraw should become an 8-voice synth, matching the classic Rev2-8 / Prophet-08 scale rather than the 16-voice Rev2 version. A 16-voice version can be considered later, but the main instrument identity should be designed around 8 rich, characterful voices.

## Current Sound Pillars

These are important to the identity and should be preserved carefully:

- Rev2 / Prophet-08 inspired oscillator architecture with two oscillators, explicit waveform selection, Shape Mod, sync, sub, noise, OSC Mix, and Slop.
- Custom low-pass filter with sweet, creamy, sticky resonance and musical sweep behavior.
- Animated Push drive into the low-pass filter. This is a major part of the final character and should become the default drive behavior.
- Body processing. This currently adds important color, weight, and character. It may later become hidden or fixed inside the voice rather than a visible front-panel control.
- Voice Card behavior. This is useful for tuning and experimentation, but likely should not be exposed in the final 1.0 panel. Once tuned, it can become hidden calibration.
- Analog-style envelopes with selectable curve families during development.
- Hardware-style Pan Spread behavior inspired by Prophet-08 voice panning. This has now been improved and is working well against the hardware reference, so its current core behavior should be preserved.

## Current Known Sound Issues

These need focused refinement before the oscillator section is considered final:

- Triangle currently sounds and scopes too sine-like/rounded. It needs to become a true triangle with clearer straight geometry and a small musical top-end sizzle.
- Pulse/square currently feels a bit too harsh and aggressive compared with the other shapes.
- Saw and Saw + Triangle could be slightly less harsh in the upper frequencies while keeping weight and presence.
- Shape Mod geometry is not expressive enough yet. It should create more obvious Rev2-style waveform movement, not only subtle tone changes.
- Saw + Triangle must remain distinct from pure Saw, not feel like a simple blend that loses its personality.
- Slop needs further refinement toward Prophet-08 / Rev2 behavior: musically unstable early, more wild at higher amounts, but still useful and characterful.

The oscillator section is central to Polyraw's identity. It should sound thick, creamy, alive, and hardware-like before effects are involved.

## Front Panel Philosophy

Everything important should be reachable from the main panel.

The synth should feel like:

- Turn a knob, hear the sound immediately.
- Modulation is visible and understandable.
- No deep page-diving.
- No huge modulation grid.
- No unnecessary feature dump.

The final UI should be inspired by modern Sequential hardware layouts: clear labeled blocks, grouped controls, immediate buttons, and restrained complexity.

## Expected 1.0 Front Panel Sections

Planned 1.0 structure:

- Master / performance
- Central display
- Preset / bank control
- Oscillators
- Mixer
- Drive
- Low-pass filter
- Filter envelope
- Amp envelope
- Aux envelope / Env 3
- 4 LFOs
- Rev2-style Mod Matrix / Mod Assign
- Arpeggiator
- Clock / tempo
- Effects

Important change:

**High-pass filter should not remain as a main synth filter section on the front panel.**

The main subtractive tone path should focus on Drive into the low-pass filter. High-pass filtering can still exist, but it should move into the Effects / utility tone section rather than occupying the same primary panel importance as the low-pass filter.

Temporary tuning sections like Voice Card, Body, experimental saw tone, and experimental drive modes can remain during development, but should likely become hidden, simplified, or consolidated before final UI.

## Central Display

Planned addition.

Polyraw should have a hardware-style display in the top center area of the panel.

Purpose:

- Show preset names.
- Show current parameter name and value when any knob/button/menu is adjusted.
- Show useful musical values such as oscillator tuning, Shape Mod, filter cutoff, clock division, arp mode, LFO rate, envelope times, effect type, and modulation assignment.
- Make the plugin feel like a real hardware instrument rather than a static software panel.

Display behavior:

- When idle, show preset/program name and possibly a small status line.
- When a control moves, temporarily show the parameter name and value.
- For musical controls, show meaningful units where useful:
  - Hz or kHz for filter cutoff / LFO rate when unsynced.
  - Semitones/cents for tuning.
  - Percent or bipolar amount for modulation.
  - Clock divisions for synced rates.
  - Effect names/types for the effects panel.
- Return to the preset/status view after a short timeout.

The display should support future preset browsing, patch saving, and modulation assignment feedback, but it should not become a hidden menu system.

## Preset / Bank Control

Planned addition.

Polyraw should have simple hardware-style preset navigation connected to the central display.

Goal:

- Make browsing and saving patches feel like a real synth.
- Avoid adding a complex workstation menu system.
- Keep patch management visible and immediate.

Recommended controls:

- Bank control.
- Program / preset control.
- One display navigation encoder or value knob near the display.
- Select / Enter button, possibly integrated into the encoder if the UI supports it.
- Compare button.
- Write / Save button.
- Init patch command, either as a small button or a display action.

The display navigation control should be minimal. Polyraw does not need Prophet-08-style Global, Program, Param 1, and Param 2 controls unless future features truly require them.

Default display use:

- Idle: show bank, preset number, and preset name.
- Turning preset/program: browse presets.
- Turning bank: change bank/category.
- Moving any synth control: temporarily show that parameter and value.
- Editing a mod slot: show source, destination, and amount.
- Pressing Compare: A/B the edited sound against the saved preset.
- Pressing Write/Save: save the current patch.

This section should support future preset categories and banks, but it should stay simple enough that the synth still feels fully front-panel driven.

## Master / Performance Controls

Planned final front-panel controls:

- Master volume.
- Pan spread.
- Unison button.
- Transpose buttons:
  - -2
  - -1
  - 0
  - +1
  - +2
- Glide button.
- Glide rate control.
- Hold button.
- Pitch bend and mod wheel support.

Unison should be immediate and musical. It can later include tuned voice spread behavior, but the first version should focus on a strong playable unison sound.

Transpose should behave like hardware panel transpose controls and should be obvious on the front panel.

Glide should be off unless enabled. When enabled, glide should feel analog and smooth, with a dedicated rate control.

Hold should latch played notes/chords in a simple performance-friendly way and should also work naturally with the arpeggiator.

Pan Spread has been improved and is now considered a strong, validated part of the synth. Its behavior compares well with the hardware Prophet-08 reference and should be preserved during future voice-path changes.

Current Pan Spread behavior:

- Each played voice receives its own stereo position.
- At 0, voices remain centered/mono.
- Increasing the knob progressively expands the available voice positions toward the left and right edges.
- At high settings, individual voices can reach convincing hard-left or hard-right positions, with small natural variation between voices.
- The spread updates in real time while the knob is moved, including notes that are already sounding.
- Behavior remains consistent across Osc 1, Osc 2, and centered OSC Mix settings.
- The core effect comes from true per-voice panning, not artificial oscillator splitting, phase tricks, chorus, or fake stereo widening.

The optional Wide experiment may remain available during development for comparison, but it is not the foundation of Pan Spread and should not be required for the final Prophet-08-style behavior.

## Oscillators

Polyraw's oscillator section is now Rev2 / Prophet-08 inspired in layout and workflow.

Important features:

- Osc 1 and Osc 2.
- Both oscillators have coarse frequency and fine tune.
- Each oscillator has an explicit waveform selector:
  - Sawtooth
  - Saw + Triangle
  - Triangle
  - Square / Pulse
- Shape Mod per oscillator.
- Sync.
- Single OSC Mix knob:
  - Fully left: Osc 1.
  - Center: both oscillators.
  - Fully right: Osc 2.
- Slop / analog drift.
- Sub oscillator with selectable shapes:
  - Sine
  - Triangle
  - Square
  - Rounded square
- Noise level.

Desired oscillator character:

- Thick.
- Creamy.
- Alive.
- Not harsh.
- Not digital.
- Not FM-like.
- Not modern wavetable-like.
- Capable of sweet, warm high frequencies without sandiness or brittle edge.

Shape Mod direction:

- Saw, Saw + Triangle, and Triangle should have their normal/default waveform at Shape Mod 0.
- Pulse should have square at Shape Mod 50, with narrow pulse toward both ends.
- Shape Mod should visibly and audibly change waveform geometry in a Rev2-inspired way.
- Shape Mod should be expressive enough to matter, but still musical across the full range.

Osc 2 should primarily behave as an audible oscillator, not as a hidden Poly Mod modulator. Any oscillator modulation should come through the Rev2-style Mod Matrix with clear ranges and understandable destinations.

## Mixer And Drive

Mixer should include:

- OSC Mix crossfade.
- Sub level.
- Noise level.

Drive should live near the mixer/filter area and feed the low-pass filter musically.

Final drive direction:

- Animated Push becomes the default algorithm.
- Drive at 0 should preserve the clean current sound.
- Higher drive should add body, saturation, analog motion, and filter excitement without turning every waveform into the same square-like tone.

Likely main signal path:

`Oscillators / Mixer -> Drive -> Low-Pass Filter -> Amp -> Effects`

High-pass filtering should move out of the main synth filter path and into the effects / utility tone area unless later listening tests prove it belongs elsewhere.

## Low-Pass Filter

The current custom low-pass filter is a core sound pillar.

It should remain:

- Sweet.
- Creamy.
- Sticky.
- Musical across the sweep.
- Strong in low frequencies.
- Resonant without harshness.
- Stable without Moog-style growl/feedback behavior.

The filter should feel like a modern Sequential-inspired analog low-pass: polished, expressive, smooth, and musical.

Planned direct filter controls:

- Cutoff.
- Resonance.
- Envelope amount.
- Velocity behavior.
- Keyboard tracking behavior.

Velocity and keyboard tracking are direct filter performance features, not Poly Mod.

## High-Pass Filtering

High-pass filtering is no longer planned as a primary main-panel synth filter section.

New direction:

- Remove the dedicated high-pass filter section from the main synth panel.
- Keep high-pass filtering available inside the Effects / utility tone section.
- Use it for cleanup, tone shaping, and effect-style sculpting rather than as a central subtractive voice block.

Possible controls in the effects/tone section:

- HP cutoff.
- HP resonance or emphasis, only if it remains musical.
- Placement options can be explored later if needed.

The main instrument identity should not depend on a front-panel HPF section.

## Envelopes

Current envelopes are a major improvement over the original mechanical JUCE ADSR feel.

Final envelope layout:

- Filter Envelope.
- Amp Envelope.
- Aux Envelope / Env 3.

Aux Envelope / Env 3 is part of the Rev2 / Prophet-08 inspired identity and should stay.

Env curve options are useful during development. Final UI may keep a smaller curated set if too many options become distracting.

Envelope character goals:

- Musical.
- Snappy when needed.
- Smooth tails.
- Not clicky.
- Hardware-like response.
- Filter envelope can be punchier.
- Amp envelope can be smoother and elegant.
- Env 3 should be flexible for modulation.

## 4 LFOs

Planned final direction:

Polyraw should move from the current single LFO toward a Rev2-style 4-LFO system.

Each LFO should be usable as a modulation source and should remain understandable from the front panel/display.

Expected controls per LFO, either direct or display-assisted:

- Rate.
- Amount.
- Shape.
- Destination.
- Key Sync.
- Tempo Sync.
- Clock division when synced.

Expected LFO shapes:

- Triangle.
- Saw.
- Reverse saw.
- Square.
- Sample and hold.
- Random.

Design rules:

- The LFO system should feel powerful but not like a hidden software matrix.
- At least the most common LFO destination/amount workflow should be immediate.
- The display should make it clear which LFO is being edited.
- Synced and free-rate modes should be obvious.
- Ranges should be musical and not instantly extreme.

The 4 LFOs can also be sources in the Mod Matrix.

## Rev2-Style Mod Matrix / Mod Assign

Planned addition.

This replaces the Poly Mod idea as Polyraw's main deeper modulation system.

Goal:

- Prophet-08 / Rev2 style flexibility.
- Clear source -> amount -> destination thinking.
- No confusing audio-rate Poly Mod behavior.
- No giant hidden software matrix.
- Everything should be understandable from the front panel and display.

Recommended version 1:

- Start compact and hardware-like.
- Use 2 to 4 front-panel slots depending on final UI space.
- Do not jump straight to a huge hidden 8-slot matrix for 1.0 unless it still feels hardware-simple.

Each slot:

`Source | Amount | Destination`

Recommended sources:

- Off.
- LFO 1.
- LFO 2.
- LFO 3.
- LFO 4.
- Aux Env / Env 3.
- Filter Env.
- Amp Env.
- Velocity.
- Mod Wheel.
- Key Track.
- Random per note.
- Note number / keyboard tracking.

Recommended destinations:

- Osc 1 pitch.
- Osc 2 pitch.
- Osc 1+2 pitch.
- Osc 1 shape mod.
- Osc 2 shape mod.
- OSC Mix.
- Noise level.
- LPF cutoff.
- LPF resonance.
- Drive.
- Pan / pan spread.
- Slop amount.
- LFO amount.
- LFO rate.
- Amp level.
- Effect parameters where musical.

Design rules:

- Modulation ranges should be musical by default.
- Pitch modulation should not throw the synth wildly out of tune unless the user deliberately pushes it.
- Filter and drive modulation should enhance movement, warmth, and expression.
- Every slot should be easy to understand without needing hidden synth architecture knowledge.
- The display should clearly show source, destination, and amount while editing.
- Zero amount must mean no modulation.

Preferred sonic results:

- Expressive filter motion.
- Velocity-sensitive brightness and envelope movement.
- Mod wheel performance control.
- Per-note organic variation.
- Subtle pitch and shape animation when desired.
- Rev2 / Prophet-08 style playable depth, not FM/cross-mod chaos.

## Clock / Tempo

A hardware synth has a clock section because it may run standalone. In a plugin, the DAW already provides tempo and transport, but Polyraw should still have a small clock/tempo section for hardware-style clarity.

Recommended controls:

- Sync: follow DAW tempo.
- BPM: used when Sync is off.
- Division: used by synced LFOs, arp, delay, and future rhythmic features.
- Tap Tempo: optional, not required for 1.0.

Clock can drive:

- Tempo-synced LFOs.
- Arpeggiator.
- Delay sync.
- Future rhythmic modulation.

## Arpeggiator

Planned addition.

Polyraw should include a simple arp. A sequencer is not necessary for 1.0.

Recommended controls:

- On.
- Mode:
  - Up.
  - Down.
  - Up/Down.
  - Random.
  - As Played.
- Rate / division.
- Octaves.
- Gate.
- Hold.

Keep it immediate and musical.

## Sequencer

Not planned for 1.0.

Sequential synths often include sequencers, but Polyraw does not need one at this stage. It would add complexity and panel space pressure without being central to the sound.

## Effects

Planned 1.0 effect panel should be simple but high quality.

Initial effects:

- Reverb:
  - Small.
  - Medium.
  - Big / Hall.
- Delay.
- Stereo analog distortion.
- Chorus.
- High-pass filter / tone cleanup utility.

Possible future effects:

- Ring modulator.
- Phaser.
- Flanger.

For 1.0, reverb, delay, distortion, chorus, and a practical HP/tone utility are enough.

Effect design rules:

- Effects should not define the raw sound. The synth must sound beautiful dry.
- Effects should feel hardware-like and immediate.
- The panel should allow choosing/updating effect types in future versions without redesigning the whole synth.
- Avoid deep hidden menus.
- High-pass filtering in this section should be musical and useful, but not distract from the main low-pass filter identity.

## Hidden Or Development-Only Controls

These are useful while building and tuning, but may not belong on the final front panel:

- Voice Card on/off.
- Voice Card tuning controls.
- Body on/off.
- Body tuning.
- Multiple experimental drive modes.
- Multiple experimental saw tones.
- Too many envelope curve experiments.
- Temporary oscillator debug / raw oscillator bypass modes.

Final version should keep the best tuned behavior and expose only what feels like a real instrument control.

## Explicit Non-Goals For 1.0

Polyraw should not include these unless the direction changes later:

- Poly Mod.
- Prophet-5-style instability as a target.
- FM-focused sound design.
- Giant hidden modulation pages.
- A built-in step sequencer.
- Excessive effects just because they are possible.
- A front-panel high-pass filter section competing with the main low-pass filter.

## Feature Discipline

Polyraw should not add features only because they are possible.

Before adding any feature, ask:

1. Does this make Polyraw sound more alive, musical, or Sequential-like?
2. Can the user understand it from the front panel quickly?
3. Does it preserve the existing sound when off, unless it is intentionally part of the calibrated core voice?
4. Does it fit the modern analog hardware identity?

If the answer is no, the feature should wait or be skipped.

## Near-Term Roadmap

Likely next major additions, in a careful order:

1. Debug and refine the oscillator section:
   - Fix triangle so it is no longer sine-like.
   - Tame pulse harshness.
   - Make saw and saw/triangle sweeter.
   - Improve Shape Mod geometry and expressiveness.
   - Rework Slop toward Prophet-08 / Rev2 behavior.
2. Upgrade voice count from 6 to 8 voices.
3. Finalize the main Drive -> Low-Pass Filter core path.
4. Move high-pass filtering out of the main panel plan and into Effects / utility tone design.
5. Add filter performance controls: velocity and keyboard tracking for LPF.
6. Design and implement the 4-LFO system.
7. Design and implement the Rev2-style Mod Matrix / Mod Assign section.
8. Central display, parameter feedback behavior, and preset/bank navigation.
9. Performance controls: unison, transpose, glide, and hold.
10. Clock and simple arpeggiator.
11. Effects panel.
12. Finalize hidden voice/body calibration.
13. Hardware-style visual UI redesign.

The current core sound is already special. Future work should deepen that identity, not replace it.
