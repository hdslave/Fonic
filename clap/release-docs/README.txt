Fonic 0.2.2 for the SP-16
=========================

A CLAP drum instrument for the SP-16: a Microtonic-style drum voice with a sine/triangle/saw oscillator, pitched
sweep or random pitch modulation, a noise source through a resonant filter, distortion and EQ. One voice, the last
note retriggers it; key 60 (middle C) plays the pitch set on OSC Freq.

Fonic was called Minitonic before.

Fonic starts in Classic on a new stick. Tap Presets or the preset
name, choose Classic or Desktop under Skin, then tap Close. Fonic
remembers the choice on the stick across tracks, projects and restarts.
If "Skin not saved" appears, check that the stick is writable and tap
the skin again to retry.

The active tab is lime in Classic and blue in Desktop. Tap a section
to put it on the encoders. Drag a dial vertically or move a slider
along its track. The browser shows each preset's full name.

Flux factory bank
-----------------

Open Presets and tap Flux. The original 430 sounds keep their numbers.
Flux adds two sets of individual voices in matching order. Use one
Fonic instance per track. Play note 60 for the sound as programmed.

     431-446 Pulse          447-462 Alloy
     01 Piston Kick         17 Arc Kick
     02 Deep End Kick       18 Fault Sub
     03 Canvas Snare        19 Chrome Snare
     04 Teak Rim            20 Wire Rim
     05 Pin Hat             21 Foil Hat
     06 Mist Hat            22 Halo Hat
     07 Pocket Clap         23 Relay Clap
     08 Room Clap           24 Crowd Clap
     09 Hide Tom            25 Orbit Tom
     10 Clay Bongo          26 Drop Bongo
     11 Palm Shaker         27 Ratchet
     12 Tin Ride            28 Nickel Ride
     13 Slide Bass          29 Fold Bass
     14 Glass Keys          30 Ice Keys
     15 Bubble Zap          31 Laser Zap
     16 Air Brake           32 Jet Wash

Try soft ghost notes on Canvas Snare. Hold Mist Hat and cut it short
with note-off. Overlap notes on Slide Bass for a smooth pitch glide.

Alloy loads both A and B, replacing any B you stored. Revert restores
the last replacement. Load B alone takes the selected sound's A.
Soft strikes move toward B. To compare, play full velocity with no
pressure. Try Morph at 0 and 100 on Crowd Clap for six close bursts
or nine spaced taps. Pressure brings out FM on Fold Bass. On Laser
Zap, turn Morph between strikes to reverse the sweep.

Advanced controls
-----------------

Push the selector or tap Presets then Advanced. Turn the selector to
change pages. Drag a dial up or down. Tap a switch to cycle its values.
Back returns to the main panel.

Protect an existing project by saving a copy before using new settings.
Old projects start with the extra features off. A project saved with
advanced features, locks or a second sound needs this build or later.

Play a softer hit with Velocity > OSC Decay, Noise Decay or Filter above
zero to shorten the body, shorten the noise or darken the sound. Negative
values reverse the effect. The HIT line shows the target on the last
routed strike. Full velocity leaves these three targets unchanged.

On Filter, Blend offsets the LP, BP or HP selection. Depth, Attack and
Decay add a moving cutoff. OSC Key at 100% follows the notes as usual.
Both tracking dials pivot around key 60.

A hit normally plays to the end. On Play, turn Gate on for note-off
release. Legato retunes overlapping notes and Glide sets the transition
time. Turn Bend on for pitch control from the host. Choose a pressure
target and set AT Depth on Perform.

Perform
-------

The knobs edit sound A. Copy A>B takes a snapshot. Load B lets you
choose a factory sound without replacing A. Close the browser and turn
Morph from 0% (A) to 100% (B). Record that knob to move between sounds
with one motion lane. Velocity and pressure can also move Morph.

Hear A or Hear B temporarily chooses an endpoint. Tap again or press
Back to return to Morph. Swap brings B to the controls for editing.
Clear B removes it. Revert restores the last sound replacement.
Playback settings, pressure routing and snapping stay with A.

Lock a dial or use Lock Page to protect its values during browsing,
variation and morphing. Explicit edits always work. Tap the category
name to cycle through the bank. Random chooses a related sound.
Use Less or More to set the amount for Mutate. Tap the percentage to
return to 25%. Both tools keep level and pan.

Shaping a hit
-------------

Pitch + Clap adds an independent signed sweep. Select Clap on the
Noise page to use Bursts, Spacing and Fall. Auto uses the classic attack
timing. One burst starts directly on the noise decay.

Attack sets starting phase and per-hit Variation. Add a filtered Click
or accent the start of the hit with Punch. Both use Length. Leave
headroom when combining accents, high resonance and EQ boosts.

Oscillator 2 follows the first at a ratio and fine offset in cents.
Its sine shares the amplitude envelope. FM can modulate oscillator 1
with the second oscillator's direct Mix at zero. Leave both amounts
at zero to skip the oscillator entirely.

Smoother controls and less work in 0.1.17
-----------------------------------------

Turning Pan, Mix, Waveform, EQ Freq, EQ Gain, Filter Mode, Filter Freq,
Filter Q or a light Distort during a hit now glides instead of stepping.

- Pitch modulation keeps its limits from the first sample of a hit. Mod
  Amount and Mod Rate show the values that you hear.
- An edited preset keeps its name in the project.
- A preset loaded while a finger is on the screen keeps all its values.
- The big knob uses its whole turn and stops at the ends of the list.
- With SNAP off, the first degree you tap turns it on with that degree.
- Long scale names no longer run into their label.
- A Level just above zero no longer breaks the sound.

A held sound takes about 39% fewer processor instructions than in
0.1.16, and the heaviest moments 17 to 43% fewer. This was counted in an
emulator, not timed on an SP-16.

The 430 presets sound the same as in 0.1.16. Saved projects keep their
settings.

Encoder order and names in 0.1.16
---------------------------------

The Oscillator encoders now follow the panel. Encoders 3 to 6 are Mod
Amount, Mod Rate, Attack and Decay. Attack and Decay are on encoders 5
and 6, as on the Noise page. The sound, saved projects, automation and
presets are the same.

Opening the screen or tapping a section always puts the encoders on that
section. Before, tapping the lit section did nothing, even when the
encoders were still on another one.

The plug-in file is now Fonic.clap. See Installing if you had an earlier
version.

Distortion and pan in 0.1.15
----------------------------

Turning Distort down to 1% during a hit now reaches the same dry signal
as starting at that setting. The voice picks the distortion mode when
the control changes. Pan edits keep the original control timing while
skipping unrelated level and stereo-width calculations. The Fonic
screen, saved parameters and 430 factory sounds are unchanged.

Live pitch control in 0.1.14
----------------------------

Moving Pitch Mod Amount during a hit now reaches the selected depth
when the next step becomes too small to change the current value.
The SP-16 build uses less temporary storage and shares work across
oscillator and envelope samples. The 430 factory sounds retain their
pitch, attack and decay. The panel and browser keep the Fonic logo.

Fonic screen in 0.1.13
----------------------
Tap a section to assign its controls to the encoders. Drag dials vertically.
The displays illustrate the waveform blend and filter shape. Tap the
preset name to browse, choose a category and turn the selector to step
through sounds. Saved settings stay compatible.
All 430 presets use the same audio engine as 0.1.12.

Live controls in 0.1.12
-----------------------
The equalizer now engages when you move EQ Gain from zero to exactly
+0.5 or -0.5 dB during a hit. The factory settings are unchanged.

Live controls in 0.1.11
-----------------------
Changing oscillator frequency during a hit now lands on the requested
pitch. The voice uses less temporary space for envelopes. All 430
presets retain their 0.1.10 pitch, attack and sound.

Live controls in 0.1.10
-----------------------
After the glide, hard pan silences the opposite channel and the noise
end of Mix fully mutes the oscillator input. The ARM oscillator needs
fewer instructions. All 430 presets retain their 0.1.9 settings.

Live controls in 0.1.9
----------------------
If a host supplies only one output channel, the plug-in combines both sides
so hard-left hits remain audible. Stereo playback keeps the same pan law.
Snap Time follows tempo changes within a block on the next trigger.
All 430 factory presets keep their 0.1.8 settings.

Live controls in 0.1.8
----------------------
Chokes fade smoothly to zero over the same 64 frames. Snap Time follows a
tempo change on the next hit. A ringing note keeps its original envelope.
Pan changes and pitch sweeps use less processing on the SP-16 build.
All 430 factory presets keep their 0.1.7 settings.

Live controls in 0.1.7
----------------------
Level moves smoothly between control updates and reaches silence at minimum.
New hits start at the selected level. Pan automation uses less processing.
All 430 presets keep their 0.1.6 settings.

Noise Stereo in 0.1.6
---------------------
Switching Noise Stereo during a hit now fades the right channel between
mono and stereo over 1.5 ms to avoid a click. A new hit takes the selected
setting immediately. All 430 presets retain their 0.1.5 settings.

Filter switching in 0.1.5
-------------------------
Changing Noise Filter Mode during a hit now blends level-matched outputs
to avoid loud jumps at high resonance. Pitch processing, mixing and snapping
use less CPU work. All 430 factory presets keep their 0.1.4 settings.

Factory attacks in 0.1.4
------------------------
86 presets regain their faster CLAP attacks on the affected oscillator and
noise layers. The other 344 retain their 0.1.3 settings. The optimized filter,
pitch corrections and sample-accurate envelopes are unchanged.
Saved sessions keep their own settings. Save any custom edits before reloading
a factory preset to get its revised attack.

Factory tuning
--------------
RD UnstableFX, SC Clock Nexus and SC Wiggly Bizzy now hold their original pitch.
Saved sessions keep the modulation depth you saved. To steady one of these sounds
without changing your other edits, centre Oscillator > Pitch Mod Amount at 0 st.
A zero Random rate still picks a different fixed pitch on each hit.

Installing
----------
Unzip this file on your computer. On the USB stick you start your host app from, open
the Plugins folder (make it at the root of the stick if there is none) and drag these
two into it:

  Fonic.clap
  Fonic   (a folder: this file is in its docs folder)

If the computer asks, replace the older copies of these two. Eject the stick before you
pull it out.

Fonic.clap replaces minitonic.clap. Delete that file if it is still in the Plugins
folder. This build uses com.hdslave.fonic. Back up your projects and
presets. Use DriftOS with project and preset migration. Open a project
copy first. Saving changes to an older preset keeps the original.

To remove the plug-in, delete Fonic.clap and the Fonic folder.
The hidden file Plugins/.fonic-skin keeps your choice through updates.
You can also remove that file to forget the choice.

Then, in the host app, put the instrument on a track, as the host's own documentation says.

Controls
--------
Twelve encoder pages. The first four are the sections of the screen, read from top
to bottom. Output goes along each row from left to right. Below the frequency
slider, Oscillator and Noise go down each column in turn, from left to right, so
Rate comes straight after the Amount above it.

Page        1         2         3         4         5       6
Output      Mix       EQ Freq   Distort   EQ Gain   Level   Pan
Oscillator  Waveform  OSC Freq  Amount    Rate      Attack  Decay
Noise       Mode      Freq      Q         Env       Attack  Decay
Velocity    OSC       Noise     Mod       OSC Decay Noise Dec Filter
Filter      Blend     Depth     Attack    Decay     Filt Key  OSC Key
Play        Gate      Release   Bend      Legato    Glide     Pressure
Perform     AT Depth  Morph     Vel Morph
Pitch+Clap  Sweep     Time      Bursts    Spacing   Fall
Attack      Phase     Variation Click     Tone      Length    Punch
OSC 2       Ratio     Fine      Mix       FM Depth

Amount and Rate are the pitch modulation. Its shape is on the screen (DECAY,
SINE, RANDOM), and on SHIFT + encoder 1 where the host offers that. Noise Stereo
works the same way. Velocity sets how strongly a hit's velocity drives the
oscillator, the noise and the pitch modulation.

Pages 5 and 6 control KEY, SCALE, SNAP and SYNC.

Snap Pitch  Key, Scale, OSC Snap, OSC Degrees, Noise Snap, Noise Degrees
Snap Time   OSC Attack, OSC Decay, Noise Attack, Noise Decay

These two belong to no section, so no tab is lit while the encoders are on them.

SNAP opens the scale degrees. While it is off, the first degree you tap turns it on.

Rate reads in milliseconds for DECAY and in Hz or kHz for SINE and RANDOM. "Hold"
means no movement: RANDOM then picks one pitch for each hit. Amount goes to 48 st for
SINE and RANDOM, and to 96 st for DECAY.

Licence
-------
See LICENSES.txt in this folder.
