# Research: Microtonic Architecture and Design Discussions
- **Author:** Devin
- **Date:** 2026-12-07
- **Audience:** Minitonic implementation
- **Goal:** Find where people discuss how Sonic Charge Microtonic was made, what its architecture is, and which small design choices create its distinctive sound.
- **Confidence:** High for the user-visible architecture (official manual + developer posts); Medium for exact DSP internals (closed source; reverse-engineered implementations disagree in details).

## Scope & Questions
1. Is there a forum or other public place where Microtonic's design/architecture is discussed?
2. What is the sound-engine architecture?
3. What is known about the implementation/software architecture?
4. What are the "special" elements hidden inside its apparently simple design?
5. What should Minitonic copy or avoid copying?

## Source Log
| Type | Reference | Date | Notes |
|---|---|---:|---|
| Official manual | [Microtonic User Guide](https://github.com/malstrom72/microtonic-scripts-sdk/blob/main/docs/Microtonic%20User%20Guide.md) | v3.3.4 | Best authoritative architecture description. |
| Official SDK | [microtonic-scripts-sdk](https://github.com/malstrom72/microtonic-scripts-sdk) | 2023+ | GUI scripting and resource architecture; also contains the manual. |
| Official forum | [Roland Kicks](https://soniccharge.com/forum/topic/124-roland-kicks) | 2011 | Magnus explains x0x analysis and 808/909 kick approximations. |
| Official forum | [uTonic unwanted sound randomness](https://soniccharge.com/forum/topic/97-utonic-strange-behavior-unwanted-sound-randomness) | 2011 | Magnus explains oscillator reset vs free-running noise behavior. |
| Official forum | [Noise filter frequency modulation](https://soniccharge.com/forum/topic/355-microtonic-noise-filter-frequence-modulation) | 2013 | Magnus explains deliberate feature exclusion and the original cheap filter constraint. |
| Official forum | [Waveshaper for oscillator](https://soniccharge.com/forum/topic/50-an-idea-for-microtonic-waveshaper-for-the-oscillator-) | 2011 | Magnus confirms proprietary post-mix saturation waveshaper before EQ. |
| Interview | [AudioNewsRoom: Off-the-record Sonic Charge](https://audionewsroom.net/2007/09/off-the-record-sonic-charge-eng.html) | 2007 | Product philosophy and vintage pattern-engine intent. |
| Hardware story | [Teenage Engineering PO-32 page](https://teenage.engineering/products/po-32) | 2017+ | Magnus describes cycle-counted DSP recreation and parameter-tweaking punch-in effects. |
| Reverse engineering | [libpo SYNTH.md](https://github.com/ericlewis/libpo/blob/main/core/docs/SYNTH.md), [PATCH_PARAMETERS.md](https://github.com/ericlewis/libpo/blob/main/core/docs/PATCH_PARAMETERS.md) | 2026 | Detailed PO-32/Microtonic-derived host reconstruction and parameter mappings. Not sample-exact. |
| Community port | [supercollider-microtonic](https://github.com/schollz/supercollider-microtonic), [lines supertonic thread](https://llllllll.co/t/supertonic/45551) | 2021 | Ear-matched SuperCollider recreation; author explicitly says it captures only part of the magic. |
| Community discussion | [Gearspace Microtonic vs Waldorf Attack](https://gearspace.com/threads/microtonic-vs-waldorf-attack-vst.1419207/) | 2023 | Informal but accurate high-level signal-path description. |
| Official forum | [Programming languages used in Sonic Charge plug-ins](https://beta.soniccharge.com/forum/topic/2957-what-programming-languages-are-used-in-creating-sonic-charge-plug-ins) | 2024 | Fredrik: mainly C++, plus proprietary languages/engines. |

## Key Findings

### 1. Yes: the best discussion is the official Sonic Charge forum
The highest-quality public discussion is not a reverse-engineering forum thread; it is the official Sonic Charge forum, where Magnus Lidström directly answers design questions. Important threads:

- **Roland Kicks**: he says the engine was designed for "great versatility on a small number of parameters" after analyzing x0x drum-machine circuitry. It is not a literal circuit model; it is a compact abstraction that can imitate many classic sounds.
- **Randomness/noise behavior**: oscillator phase resets on note-on for a consistent attack, but noise is intentionally not reset because analog noise cannot be reset. This makes repeated hits subtly different, especially with high-Q band-passed noise.
- **Noise filter modulation**: noise-filter sweeping was deliberately omitted, partly for UI simplicity and partly because the original 2002 filter algorithm was cheap and did not sweep well. This is a useful reminder that limitations can become product identity.
- **Waveshaper question**: distortion is a proprietary saturation shape, placed **after the oscillator/noise mix and before the EQ**.

Caveat: soniccharge.com is currently showing a "moving day" placeholder, so some forum links may be temporarily unavailable even though indexed content still exists.

### 2. Official sound architecture is deliberately small and universal
Microtonic uses **one universal drum voice architecture** for all eight stereo drum channels. There are no samples or pre-rendered waveforms. Per channel:

```text
oscillator ─┐
            ├─ mix ─> proprietary distortion/waveshaper ─> single-band EQ ─> level/pan/output
noise ──────┘

pitch modulation ─> oscillator frequency
separate envelopes ─> oscillator amp and noise amp
velocity ─> osc level, noise level, pitch-mod depth
```

The manual groups controls into:

- **Mixing section**: osc/noise mix, distortion, EQ frequency/gain, level, pan, choke, output.
- **Oscillator section**: sine/triangle/saw, frequency, attack/decay, pitch-mod mode/rate/amount.
- **Noise section**: LP/BP/HP filter, frequency, Q, stereo mode, envelope shape/attack/decay.
- **Velocity sensitivity**: independent osc, noise, and pitch-mod depth response.

A full preset = eight drum patches + 12 patterns + global parameters. Morph interpolates all drum-patch parameters between two endpoints.

### 3. The real "special element" is the pitch modulator
The manual calls the pitch modulator one of Microtonic's most powerful features. It has only three modes, but each covers a lot of sonic territory:

- **Decay**: exponential pitch sweep into the base frequency; creates kick/tom impact and the classic drum pitch drop.
- **Sine**: pitch LFO up to audio rate (2 kHz); at high rates it becomes FM-like and creates metallic hats, bells, cowbells, and inharmonic percussion.
- **Random**: low-pass-filtered noise modulates pitch. At zero rate it randomizes pitch once per hit; at moderate rates it bubbles/jitters; at high rates it effectively adds a controllable band of noise to the oscillator, useful for rattles, shakers, tambourines.

This one modulation system is the main reason a single oscillator does not feel like only a single oscillator.

### 4. The noise section is more important than it looks
The noise path is not just white noise plus a filter:

- Filter resonance goes extremely high (manual range: Q 0.1 to 10000). At high Q, filtered noise becomes a narrow, irregular pitched tone.
- Noise can be stereo using **two uncorrelated noise sources**, producing width and a reverb-like diffusion without an actual reverb.
- Noise has separate amp envelopes: exponential, linear/gated, and modulated/clap.
- Noise is free-running across note-ons, while oscillator phase resets. That combination gives consistent attack plus organic variation.

For Minitonic, this is probably the most under-appreciated part of the design.

### 5. Distortion/EQ ordering matters
The correct order is:

```text
mix -> distortion -> EQ
```

The manual says equalization is applied after distortion; Magnus confirms the distortion is post-mix and pre-EQ. Minitonic currently does the opposite in `Source/DrumVoice.h` (`applyEq` before `tanh` distortion), despite its comment claiming to follow Microtonic. That will change how harmonics are emphasized: Microtonic shapes the distorted spectrum with EQ; Minitonic currently distorts an already-EQ'd spectrum.

Other EQ details:

- Single fixed-Q peaking band.
- Very wide ±40 dB range.
- Positive boost automatically attenuates output for more consistent loudness.
- Negative gain can create notch-like mid-cut effects.

### 6. The distortion is intentionally not perfectly clean
The manual says the oscillator is oversampled and the rest of the engine is designed for clean, high-resolution sound, but the distortion is the deliberate exception:

- It is a proprietary saturation shape.
- Low settings add odd and even harmonics, warm/thick.
- High settings become overdrive/destruction.
- It is not specifically anti-aliased because perfect anti-aliasing would cost CPU, and controlled aliasing can be musically useful.

This is a deliberate product choice, not an accident.

### 7. Hidden nonlinear parameter scaling is part of the sound
The public knobs are simple, but the mappings are not linear. The libpo reconstruction documents PO-32/Microtonic-derived mappings such as:

- Frequency: `20 * 1000^x` Hz.
- Amp decay: `10^(3x - 2)` seconds.
- Attack: `x * 10^((12x - 7) / 5)` seconds.
- Pitch modulation amount: squared bipolar curve, neutral at center.
- Level: `60x - 49 - 1/x` dB.
- EQ boost compensation: positive boost also lowers total output.

Treat these as reverse-engineered approximations, not official formulas. Still, the broader lesson is solid: **simple controls + carefully tuned nonlinear ranges** are a major part of the "magic".

### 8. Envelopes and timing are unusually sharp
Official claims:

- Drum triggering is sample-accurate.
- Envelopes/modulators run at the highest practical rate.
- Oscillator attack is exponential, not the usual linear attack.
- Zero attack gives an immediate full-force transient and a useful click.
- Exponential decay is the default because it sounds natural.

The sound depends on fast, clean transients. A control-rate envelope or sloppy trigger timing would miss the point.

### 9. Software architecture is also proprietary and minimal at the core
Publicly known implementation facts:

- Sonic Charge plug-ins are mainly **C++**.
- They use proprietary technology for DSP prototyping, GUI markup, vector graphics, scripting, and their own JavaScript engine.
- Microtonic GUI scripting uses **NuXJS**, an ECMAScript-3-compatible proprietary JS engine; older scripts use **PikaScript**.
- GUI technologies include **Cushy** layout, **ImpD**, **IVG** vector graphics, **Makaron** macros, and **Numbstrict** object notation.
- Scripts cannot process real-time audio/MIDI; they manipulate data/UI while the editor window is open.
- Magnus wrote the code himself; Sonic Charge was a very small team.

So the product architecture is not "simple" internally in a naive sense: it is a compact C++ DSP core surrounded by a lot of custom infrastructure. But the user-facing sound architecture is extremely constrained.

### 10. PO-32 confirms the design scales down rather than changes shape
For PO-32, Magnus says he spent months counting CPU cycles and optimizing recreations of the Microtonic oscillators, filters, and envelopes, using 99.99% of the device's CPU/memory. PO-32 has only four mono channels vs Microtonic's eight stereo channels.

Notably, PO-32 punch-in effects are mostly **weird parameter manipulations of the same synth engine**, not a conventional effects chain. That reinforces the central design lesson: a flexible core voice plus aggressive parameter control can replace a larger feature set.

## What Minitonic Should Copy
1. Keep one universal voice architecture for every drum channel.
2. Correct the chain to `mix -> distortion -> EQ` if exact Microtonic behavior is desired.
3. Invest most design effort in pitch modulation: decay sweep, audio-rate sine/FM-ish modulation, and filtered random pitch modulation.
4. Preserve noise/filter state across hits; reset oscillator phase on note-on but do not reset noise. Black-box retrigger tests show the noise engine freezes during silent gaps rather than advancing in wall-clock time.
5. Add high-Q band-pass noise behavior. High-Q noise becoming an unstable pitched tone is a signature trick.
6. Use stereo uncorrelated noise as a width/reverb substitute.
7. Use exponential envelopes and sample-accurate triggering.
8. Spend time on parameter curves and gain compensation, not extra knobs.
9. Let distortion be characterful; do not over-sanitize it if CPU or simplicity suffers.
10. Keep the sequencer rigid/simple if aiming for the Microtonic feel; the fill button was the one deliberate sequencing innovation Magnus allowed.

## What Not To Copy Blindly
- Do not assume libpo or SuperCollider implementations are sample-accurate. Both are reconstructions; libpo explicitly disclaims sample-for-sample equivalence.
- Do not copy exact proprietary DSP shapes/tables if the goal is a commercial clone. Use the architecture and behavioral ideas, not protected implementation details.
- Do not treat the cheap original filter as a limitation today; it was a 2002 CPU constraint. A better modern filter is fine if it preserves the sound.
- Do not add samples, extra oscillators, filter envelopes, or broad modulation routing if the goal is the Microtonic design philosophy. The power comes from constraint.

## Open Questions / Next Steps
1. Decide whether Minitonic should be a faithful behavioral clone or merely Microtonic-inspired.
2. If faithful: fix distortion/EQ order and tune parameter mappings against `.mtdrum` presets.
3. If inspired: keep the simpler implementation but still copy the high-value behaviors: random pitch mod, persistent noise/filter state, high-Q noise, stereo noise, correct FX order.
4. Build a small preset-comparison harness: render the same parameter set in Minitonic and compare kick/snare/hat/clap behavior by ear and spectrogram.

## Implementation Comparison After the Faithfulness Pass
Minitonic now follows the documented voice order `oscillator/noise -> mix -> distortion -> EQ -> level/pan` and implements these high-value behaviors:

- exponential oscillator attack/decay envelopes with a 0.001 (-60 dB) floor;
- sample-accurate note-on splitting in the host processor;
- decay, sine, and random pitch modulation with mode-dependent semitone limits, zero-rate hold/random-per-hit behavior, nonlinear velocity response, and a recursive sine oscillator;
- persistent noise and pre-envelope noise-filter state across hits; both advance only while the noise envelope renders and freeze during silent gaps, matching retrigger measurements of the original;
- continuously morphing LP/BP/HP noise filtering over Q 0.1-10000 using a TPT state-variable filter whose LP/BP/HP outputs match the RBJ shapes at the exact positions;
- exponential, linear, and clap noise envelopes; the clap mode retriggers short exponentially decaying bursts during the attack phase, using the SuperCollider recreation's measured burst-rate fit;
- the reverse-engineered libpo distortion polynomial, bipolar mix tilt curves, EQ boost compensation, velocity curve, attack/decay/frequency/Q/level parameter mappings;
- oscillator-only 8x oversampling with boxcar decimation, pitch-calibrated PolyBLEP/PolyBLAMP widths, fundamental-level normalization, and a Nyquist fade for extreme pitch sweeps;
- noise amplitude compensation proportional to `sqrt(sampleRate / 44100)`, keeping filtered noise power nearly constant across sample rates (measured RMS ratios: 48k/44.1k = 1.005, 96k/44.1k = 1.043 in the current harness).

The 430 factory `.mtdrum` patches were converted with physical-unit values preserved. Automated validation found all converted values inside Minitonic's parameter ranges. Mode distribution in the converted set: 210 decay, 161 sine, 59 random pitch-mod patches; 276 exponential, 80 linear, 74 clap noise envelopes; 149 stereo-noise patches.

## Remaining Sonic Gaps
1. **Exact proprietary distortion and oscillator implementation are still unknown.** The distortion polynomial and parameter curves come from the MIT-licensed libpo reconstruction, not Sonic Charge source code.
2. **Exact oversampling/decimation filter is inferred, not known.** The measured sine response matches an 8x boxcar-decimated oscillator closely, but extreme audio-rate pitch modulation may still differ from Sonic Charge's proprietary implementation.
3. **Clap envelope timing is an ear-matched approximation.** The official manual confirms retriggered bursts, but not the exact burst-rate equation; the implementation uses the SuperCollider fit because libpo instead documents a damped-cosine model.
4. **Filter topology is approximate.** Microtonic 3.x uses a modified state-variable filter designed to replicate the original response; Minitonic now uses a TPT state-variable filter, which also enables continuous LP-BP-HP morphing. Static responses match the previous RBJ shapes at the exact positions, but the original's measured zeros-at-resonance behavior is still not reproduced.
5. **Mode-dependent control ranges are not dynamic.** Pitch-mod rate/amount retain the correct sound values, but the host knob cannot change its physical range/curve when switching between Decay/Sine/Random the way Microtonic does.
6. **Level bottoms at -60 dB rather than -infinity.** Below that the voice is effectively silent, but the control law is truncated.
7. **Minitonic remains one pitched drum voice, not eight drum channels plus the Microtonic pattern engine.** MIDI note 60 is original pitch and other notes transpose, matching Microtonic's optional pitched-MIDI behavior rather than its standard C1-G1 channel-trigger layout.
8. **No real A/B audio comparison yet.** Numerical/self-tests pass, but faithful tuning ultimately requires rendering the same patches in Microtonic and Minitonic and comparing attack transients, spectra, decays, clap spacing, and high-Q noise behavior by ear.
