# Fonic

Fonic is a Microtonic-style monophonic drum synthesizer. It is a fork of Nicolas Kaniak's Minitonic. This repository contains two implementations of the same DSP voice:

- `clap/` — the SP-16 CLAP plug-in, including the device screen, encoder pages, state handling, and 430 bundled factory presets.
- `Source/` plus `Fonic.jucer` — the desktop JUCE plug-in, and the shared `DrumVoice.h` DSP implementation.

Both are independent implementations and are not affiliated with Sonic Charge.

Push the selector on the SP-16 or choose **Presets → Advanced** for the [extra controls](clap/README.md#advanced-controls). On desktop, click **Advanced**. Both editions share velocity and filter envelopes, gated playback, expression, morphing, attack shaping, a second oscillator and FM. Save a copy before using advanced settings in projects that also need to open in older versions.

## Build the SP-16 CLAP plug-in

See [clap/README.md](clap/README.md). In short, desktop smoke test on Windows:

```bat
clap\build.bat
```

The SP-16 ARM build uses the sp16plugins Docker toolchain described there. The release ZIP is unzipped on the computer, and `Fonic.clap` and the `Fonic` folder are dragged into the `Plugins` folder of the SP-16 USB stick. The ZIPs up to 0.1.16 have an older layout: copy only the `.clap` file from them into that folder.

## Build the desktop JUCE plug-in

Open `Fonic.jucer` in Projucer and regenerate the exporters, or open `Builds/VisualStudio2026/Fonic.sln` directly when JUCE 9.0.7 or newer is installed at `C:\JUCE` (the path stored in the generated exporter).

## Development material

`Presets/` holds the desktop `.vstpreset` files baked into the CLAP plug-in. `tools/`, `analysis/`, and `Research_microtonic-architecture.md` are the measurement, fitting, and reverse-engineering notes used during development; they are not needed to build the plug-in.

## Licence

MIT for Fonic itself, in the name of the Minitonic authors. Bundled third-party components keep their own notices; see `clap/release-docs/LICENSES.txt` and `clap/LICENSE-sp16plugins`.
