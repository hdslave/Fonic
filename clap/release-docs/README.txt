Minitonic 0.1.0
================

A CLAP drum instrument for the SP-16: a Microtonic-style drum voice with a sine/triangle/saw oscillator, pitched
sweep or random pitch modulation, a noise source through a resonant filter, distortion and EQ. One voice, the last
note retriggers it; key 60 (middle C) plays the pitch set on OSC Freq.

Installing
----------
Unzip this file at the root of the USB stick you start your host app from with the boot menu. It adds

  Plugins/minitonic.clap
  PluginDocs/minitonic-docs/   (this folder)

and nothing else. To remove the plug-in, delete those two.

Then, in the host app, put the instrument on a track, as the host's own documentation says.

Controls
--------
Six encoder pages: Output (mix, distortion, EQ, level, pan), Oscillator (waveform, frequency, decay, pitch
modulation), Noise (filter mode/frequency/Q, envelope, stereo), Velocity (how strongly velocity drives the
oscillator, the noise and the pitch modulation), Snap Pitch (key/scale quantization for the oscillator and noise
filter frequency) and Snap Time (tempo quantization for attack and decay times).

Licence
-------
See LICENSES.txt in this folder.
