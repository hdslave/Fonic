# Fonic CLAP (SP-16)

CLAP 1.2 instrument following the [sp16plugins](https://github.com/PimpMySP16/sp16plugins) standard. The sound is
`../Source/DrumVoice.h`, shared unchanged with the JUCE plug-in; `src/plugin_base.*`, `cmake/`, `external/` and
`package.sh` come from the sp16plugins template (MIT, see `LICENSE-sp16plugins`).

- Plug-in id `com.hdslave.fonic`. Use DriftOS with project ID migration to open older projects. The file is `Fonic.clap`. Up to 0.1.15 it was
  `minitonic.clap`.
- 66 parameters, 12 [encoder pages](#encoders), `clap.state`, note port
  (CLAP dialect), NOTE_END, choke (64-frame fade), `CLAP_PROCESS_SLEEP` when silent. One monophonic voice, last note
  retriggers; key 60 = pitch 0.
- Screen page (org.sixteen.screen v1+v2) and 462 factory presets are built in.

**SP-16 0.2.2** uses `com.hdslave.fonic`. Back up projects and presets before upgrading. Open a copy in [DriftOS with project and preset migration](https://github.com/hdslave/DriftOS/commit/551c9fffe91e823f1a82366228bdad1638352390) or a later build. Your earlier user presets remain available. Saving an edit creates a copy under the new ID.

## SP-16 screen

Version 0.2.1 adds antialiased lettering and two skins. The controls, saved sounds and 462 factory presets are unchanged from 0.2.0.

![Fonic SP-16 in Classic](screen.png)

Fonic starts in **Classic** on a new stick. Tap **Presets** or the current preset name, choose **Classic**
or [**Desktop**](desktop.png) under **Skin**, then tap **Close**. The change takes effect immediately.

Fonic remembers the choice in `Plugins/.fonic-skin` on the stick. All tracks use that skin the next time
you open Fonic, even after restarting or updating the plug-in. Presets and projects keep their sound data
unchanged. If **Skin not saved** appears, check that the stick is writable and tap the skin again to retry.

Tap a section to put its parameters on the encoders. The active tab is lime in Classic and blue in Desktop.
Drag a dial vertically or move a slider along its track. The curves show the waveform blend and filter shape.

Tap the preset name to browse the bank. Select a category, then tap a row or turn the selector.
Long names are shortened on the main screen and shown in full in the browser. Tap **Close** to return.

[Key](popup.png) and scale apply to both pitch menus. Tap **snap** to choose degrees.
Each **sync** switch follows the host tempo for the next hit.

Both skins use [Barlow SemiBold](release-docs/OFL-barlow.txt). Classic also uses Barlow Condensed Bold Italic
for headings and lists. The plug-in includes the antialiased glyphs. To regenerate them, see
[gen_panel_font.py](../tools/gen_panel_font.py).

## Encoders

The first four pages follow their section on the screen from top to bottom. Output goes along each row from left to
right. Below the frequency slider, Oscillator and Noise go down each column in turn, from left to right, so Mod Rate
comes straight after the Mod Amount above it. Tapping a section, or opening the screen, puts the encoders on the page of
the lit section. The Snap pages belong to no section: with the encoders there, no tab is lit, and the screen opens
again with the same page.

| Page | 1 | 2 | 3 | 4 | 5 | 6 | SHIFT + 1 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Output | Mix | EQ Freq | Distort | EQ Gain | Level | Pan | |
| Oscillator | Waveform | OSC Freq | Mod Amount | Mod Rate | Attack | Decay | Mod Shape |
| Noise | Filter Mode | Filter Freq | Filter Q | Env Shape | Attack | Decay | Stereo |
| Velocity | OSC | Noise | Mod | OSC Decay | Noise Decay | Filter | |
| Snap Pitch | Key | Scale | OSC Snap | OSC Degrees | Noise Snap | Noise Degrees | |
| Snap Time | OSC Attack | OSC Decay | Noise Attack | Noise Decay | | | |
| Filter | Blend | Depth | Attack | Decay | Filter Key | OSC Key | |
| Play | Gate | Release | Bend | Legato | Glide | Pressure | |
| Perform | AT Depth | Morph | Vel Morph | | | | |
| Pitch + Clap | Sweep | Time | Bursts | Spacing | Fall | | |
| Attack | Phase | Variation | Click | Tone | Length | Punch | |
| Oscillator 2 | Ratio | Fine | Mix | FM Depth | | | |

Slot 7 is under SHIFT on hosts that offer it. Its controls are also buttons on the main screen.

## Flux factory bank in 0.2.0

Open **Presets → Flux**. Slots 431–446 are Pulse and 447–462 are Alloy. Each group follows the same 16-pad order, starting with two kicks. Each preset plays one voice. Alloy presets include a second sound. Play softly to move toward B or adjust Morph on Perform. [Pad guide and playing tips](../Presets/Flux.md)

## Advanced controls

Push the selector or open **Presets → Advanced**. Turn the selector to move between pages. Tap a switch or drag a dial vertically. Back returns to the previous main page. The original IDs 0–32 and their occupied slots are unchanged. Advanced state requires this version or later. Back up projects before opening them with an older plug-in.

- **Velocity** adds bipolar decay and cutoff depths. Full hits keep the displayed times and cutoff. Positive amounts shorten or darken quieter hits. Filter Blend moves from the stepped mode towards the adjacent modes. Filter and oscillator tracking pivot at note 60.
- **Play** defaults to one-shot. Gate releases the current note on a matching note-off. Legato keeps the envelopes going on overlapping notes. Glide controls the pitch transition. Bend accepts host tuning. Choose a pressure destination and turn up AT Depth on Perform.
- **Perform** edits A. Use Copy A>B to save the current sound, or Load B to choose a preset without replacing A. Swap puts B on the dials and reverses Morph. Hear A and Hear B temporarily override Morph. Tap again or leave Advanced to stop comparing. Clear B removes the second sound. Revert restores the last replacement.
- Record **Morph** to move one voice between the endpoints. Velocity and pressure can offset its position. Pitch mode and its rate switch together on a strike. Playback, routing and snapping stay with A. Use Lock or Lock Page to keep controls through browsing, variation and morphing. A direct edit still changes a locked dial.
- Tap the category name to cycle through the bank. Random selects a related set of dial values. Less and More adjust the percentage used by Mutate. Tap the percentage to return to 25%. A zero-percent mutation does nothing. Both operations protect level and pan, and limit increases in resonance.
- **Pitch + Clap** adds an independent signed pitch sweep. Choose Clap on the Noise page. Auto retains the original burst pattern. A count of one plays just the decay. Larger counts use Spacing and Fall between bursts.
- **Attack** sets phase in degrees, randomizes it per hit with Variation, and adds a short filtered click and gain accent before drive. Length controls both. **Oscillator 2** follows the played pitch at the selected ratio and cents offset. Its sine shares the original amplitude envelope. FM works with Mix at zero.

The desktop editor offers the same synthesis controls under Advanced and saves a B snapshot with the session. The SP-16 browser, locks and variation tools use the device screen.

## Desktop build + smoke test (Windows/MSVC)

    clap\build.bat

## SP-16 build (32-bit ARM, Cortex-A9/NEON, softfp, glibc 2.13, static C++ runtime)

    docker build -t sp16plugins-toolchain <sp16plugins>/toolchain        # once, an hour or more
    docker run --rm -v "%CD%":/repo -w /repo/clap sp16plugins-toolchain sh -c "cmake -S . -B build-unit -DCMAKE_TOOLCHAIN_FILE=cmake/sp16plugins-unit.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build-unit"

The mount must be the repository root (DrumVoice.h is included from ../Source). sp16plugins-check is built from the
sp16plugins repo inside the same image. Copy the .clap into the container first: stat() on the Windows-mounted volume
fails with EOVERFLOW under qemu-arm, which the checker reports as "no such file or bundle binary".

    docker run --rm -v "%CD%":/repo -v <sp16plugins>:/sp16 sp16plugins-toolchain sh -c "cp /repo/clap/build-unit/Fonic.clap /tmp/ && qemu-arm -L /opt/sp16/sysroot /sp16/build-unit/conformance/sp16plugins-check --unit -j 3 --timeout 1800 /tmp/Fonic.clap"

The release ZIP, `build-unit/Fonic-<version>-SP-16.zip`, takes its version from CMakeLists.txt:

    docker run --rm -v "%CD%":/repo -w /repo/clap sp16plugins-toolchain cmake --build build-unit --target sp16-zip

## Fixes and lower cost in 0.1.17

- Pan, Mix, Waveform, EQ Freq, EQ Gain, Filter Mode, Filter Freq, Filter Q and light Distort glide during a hit
  instead of stepping every 32 samples. A settled sound and the 430 presets are bit-identical to 0.1.16.
- Pitch modulation keeps its limits from the first sample of a hit: Amount stops at 48 st for Sine and Random, Rate at
  2 kHz for Sine. The readouts show the limited value, Mod Rate in ms, Hz or kHz.
- A velocity that is not a number counts as zero. A Level just above zero no longer breaks the sound.
- A preset loaded while a finger is on the screen keeps all its values, and the host gets the END of the drag.
- A project keeps the name of an edited preset, in one extra state record that older versions skip.
- A full queue of screen edits always keeps room for the END of a drag. When the host refuses an edit and sets the
  same control itself, its value wins and the older edits are dropped.
- Every text a parameter shows can be typed back, and Mod Rate reads "Hold" at zero for all three shapes. A new Mod
  Shape makes the host read the texts of Mod Amount and Mod Rate again, once for each change. In the snap menu, the
  first degree tapped while snap is off turns it on with that degree in.
- The big knob uses its whole turn, stops at the ends without loading a preset again, and leaves a Snap page for the
  last section.
- Long scale names no longer run into their label, and Level no longer reads "-0.0 dB".
- The SP-16 build does about 39 % less work for a held sound and 3 % less with every control moving (instructions per
  64-frame block on an emulated Cortex-A9). Its dearest blocks need 17 to 43 % less.
- JUCE plug-in: key, scale, snap and sync are saved with the project, any block size works, a mono output carries both
  sides, and synced times follow the tempo. Opening a project does not snap its times to another tempo.

`test/voice.cpp` and `test/host.cpp` cover these, except the JUCE plug-in.

## Encoder order and names in 0.1.16

The Oscillator page now follows the panel. Encoders 3 to 6 are Mod Amount, Mod Rate, Attack and Decay, so Attack and
Decay are on the same encoders as on the Noise page. Before, encoder 3 turned Decay, the last control of the section.
The parameters, saved projects, automation and presets are the same. The encoders also return to the lit section each
time the screen opens and each time a section is tapped, when the host's page had moved in between.

The plug-in file is now `Fonic.clap`, its documentation folder `Fonic-docs` and the name it gives the host Fonic.
**It replaces `Plugins/minitonic.clap`.** Delete that file if it is still there. Back up standalone user presets before upgrading.

## Distortion and pan in 0.1.15

Turning Distort down to 1% during a hit now reaches the same dry signal
as starting at that setting. The voice picks the distortion mode when
the control changes. Pan edits keep the original control timing while
skipping unrelated level and stereo-width calculations. The Fonic
screen, saved parameters and 430 factory sounds are unchanged.

On the Cortex-A9 QEMU fixture at 44.1 kHz and 64 frames, all 54,197
factory callbacks used fewer guest instructions. The bank total fell
from 728,591,442 to 719,862,617 and the highest call from 54,801 to
54,601. Across 30 playback and automation scenes the peak fell from
50,281 to 49,865. These counts exclude the host outside the callback.

Continuous pan automation gave the same results with short and long
guest stacks. The first callback used 31,039 instructions, down from
31,076. In blocks 0–47 the modeled L1 data misses fell from 232 to 223
and first instruction fetches from 650 to 633, with zero repeat fetches
on either build. Block 128 used 111 distinct data lines instead of 113.
Blocks 48–1,200 had zero misses in both caches and their peak fell from
37,902 to 37,579 instructions. Each cache models 32 KiB with 32-byte
lines, four ways and LRU replacement. Device timing remains unmeasured.

ARM CLAP files used for this comparison, identified by SHA-256

- 0.1.14 `d83619e386b67b1b59e2939066a05a784ff8f69b63b607b2d955141f1dfb8597`
- 0.1.15 `dff3bc96566d0c1bf2046ceff86d27d9e76ea9249a9382f61234edadbe863885`

## Live pitch control in 0.1.14

Moving Pitch Mod Amount during a hit now reaches the selected depth
when the next step becomes too small to change the current value.
The SP-16 build uses less temporary storage and shares work across
oscillator and envelope samples. The 430 factory sounds retain their
pitch, attack and decay. The panel and browser keep the Fonic logo.

## Fonic screen in 0.1.13

The SP-16 screen uses the Fonic name. The CLAP ID, saved parameters
and 430 factory presets are those of the first release.

## Audio changes in 0.1.12

Moving EQ Gain from bypass to exactly +0.5 or −0.5 dB during a hit now
engages the equalizer at the selected gain. All 430 factory presets retain
their original attack and pitch. Velocity scaling shares one calculation
per hit, and idle controls and the empty screen queue cost less on ARM.

## Audio changes in 0.1.11

When you turn oscillator frequency during a hit, the glide now reaches
the selected pitch even when the final step is too small to change a
float. The initial pitch and envelope timing of all 430 presets are unchanged.

The oscillator and noise paths share a temporary buffer. The ARMv7 build
also stores eight envelope samples together while retaining the original
double-precision attack and decay calculations.

## Audio changes in 0.1.10

Moving Pan all the way left or right now silences the opposite channel
when the glide settles. Moving Mix fully to noise also removes the last
trace of the oscillator at the mixer input. The 430 factory settings,
attack times and pitch curves are unchanged.

On the SP-16, the oscillator evaluates four sine samples or four waveform
corrections at a time. The phase still advances in double precision and
the eight correction samples still add up in the same order.

## Audio changes in 0.1.9

The instrument still advertises a stereo output. If the host supplies only
one buffer, the plug-in sends the average of left and right. A hard-left hit
now survives mono playback. Stereo playback and the 430 preset settings are
unchanged.

Snap Time now handles tempo events within an audio block. A note triggered
after the event uses the new tempo. An active hit keeps its envelope.

The ARM mixer reuses filter and distortion coefficients across each span.
The oscillator skips triangle width interpolation above 5 kHz and shares
pitch factors across groups of four samples.

## Audio changes in 0.1.8

A choked note now fades smoothly to zero on its original last frame. Tempo
changes take effect on the next hit with Snap Time enabled. A ringing note
keeps its original attack and decay.

The ARM build shares the pan calculation across both channels, selects the
stereo distortion path once per span and avoids repeated searches during
pitch sweeps. All 430 factory presets retain their 0.1.7 settings.

## Audio changes in 0.1.7

Live Level changes ramp between control ticks. Turning Level down to its minimum
during a hit now reaches silence. New hits use the selected level immediately.

The CLAP voice updates pan independently when other settings are stable and time
snap is off. Other edits keep the full control path. The ARM pitch calculation
uses the same sign bit as the scalar path. All 430 presets retain their settings.

## Audio changes in 0.1.6

Noise Stereo now crossfades the right channel over 1.5 ms when switched during a hit.
The left channel continues as before. A new trigger starts at the selected width immediately.
All 430 factory presets keep their tuning, attacks and levels.

The voice processes up to 64 frames together while controls are stationary. Live edits
retain the 32-sample control grid. Pitch modulation runs in spans, bass sines use the
flat portion of the gain curve directly, and the ARM stereo mixer stays vectorized
through the last noise sample when the oscillator rings longer.

## Audio changes in 0.1.5

Switching the noise filter mode during a hit now blends level-matched filter outputs. This
prevents the band-pass gain from boosting the other modes at high resonance. The factory
bank, including the 0.1.4 attack settings and pitch corrections, is unchanged.

The SP-16 can evaluate four pitch ratios together using NEON. Mono and stereo mixing keep
coefficients and filter history local to each span. A muted oscillator keeps its phase while
skipping waveform design, and pitch and time snapping search fewer candidates.

## Factory attacks in 0.1.4

The source attack times introduced in 0.1.3 softened some hits. 86 presets now use the earlier
CLAP times on the affected oscillator and noise layers. The other 344 presets keep their 0.1.3
settings. The envelope engine, optimized filter and pitch corrections are unchanged.

Run `python3 tools/gen_presets.py` to regenerate the original bank. Run `python3 -B tools/gen_flux.py` separately to rebuild Flux. `tools/clap_attacks.csv` lists the
shorter times in milliseconds. A blank keeps the source value and zero gives an instant attack.
Use `--source-attacks --output clap/build/source-attacks.inc` to compare with the 0.1.3 settings.
Saved sessions keep their values. Save custom edits before reloading a factory preset.

## Audio changes in 0.1.3

Version 0.1.3 applied the source attack times to 38 oscillator and 151 noise attacks across 166 presets.

Exponential attacks reach their peak on the intended sample. Clap bursts follow the hit timestamp, and
slow sweeps and sine pitch modulation accumulate less drift. The voice signals the end of a note at
the sample where it finishes. The oscillator shares waveform calculations and idle controls skip
redundant parameter reads. The optimized filter and the three tuning corrections from 0.1.2 remain.

## Audio changes in 0.1.2

RD UnstableFX, SC Clock Nexus and SC Wiggly Bizzy retain their original steady pitch. Only their factory
Pitch Mod Amount changed. The Random rate remains editable. Saved sessions still recall their own values.
To restore steady pitch in an existing instance, centre Pitch Mod Amount at 0 st or reload the factory preset.

The peaking EQ and resonant noise filter now integrate small changes more accurately at low frequencies.
The oscillator carries full phase precision through saw resets. Noise-only patches skip waveform synthesis
while phase keeps advancing, and the oscillator and noise envelopes can finish independently.

## Audio changes in 0.1.1

Linear noise attacks now start from silence and continue through their full decay. Slow random pitch modulation
works below 1 Hz. The oscillator updates its gain when the waveform changes at constant pitch and fades out by
Nyquist. These changes and more accurate pitch and level curves can change the sound of saved patches.
Parameter IDs, preset keys, the state format and the asymmetric distortion curve are unchanged.

Control smoothing follows a 32-sample grid starting at each hit. On ARMv7 the stereo mixer uses NEON for
long enough spans with both channels active, round-to-nearest and flush-to-zero. Run
`ctest --test-dir clap/build --output-on-failure` for the desktop suite. The `fonic_voice` test also checks
the scalar and vector paths on ARM using one-frame renders as the reference.

The contents of the release ZIP, `Fonic.clap` and the `Fonic` folder, are dragged into the stick's `Plugins` folder.
`release-docs/` is the documentation payload, in `Fonic/docs/` there. The ZIPs up to 0.1.16 have the older
layout, with a `Plugins` and a `PluginDocs` folder.
