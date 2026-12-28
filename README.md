# Fonic

Fonic is a Microtonic-style monophonic drum synthesizer. It is a fork of Nicolas Kaniak's Minitonic. This repository contains two implementations of the same DSP voice:

- `clap/` — the SP-16 CLAP plug-in, including the device screen, encoder pages, state handling, and 462 bundled factory presets.
- `Source/` plus `Fonic.jucer` — the desktop JUCE plug-in, and the shared `DrumVoice.h` DSP implementation.

Both are independent implementations and are not affiliated with Sonic Charge.

Push the selector on the SP-16 or choose **Presets → Advanced** for the [extra controls](clap/README.md#advanced-controls). On desktop, click **Advanced**. Both editions share velocity and filter envelopes, gated playback, expression, morphing, attack shaping, a second oscillator and FM. Save a copy before using advanced settings in projects that also need to open in older versions.

[**Download Fonic 0.2.2 for SP-16**](https://github.com/hdslave/Fonic/releases/download/v0.2.2/Fonic-0.2.2-SP-16.zip)

**SP-16 0.2.2** uses `com.hdslave.fonic`. Back up projects and presets before upgrading. Open a copy in [DriftOS with project and preset migration](https://github.com/hdslave/DriftOS/commit/551c9fffe91e823f1a82366228bdad1638352390) or a later build. Your earlier user presets remain available. Saving an edit creates a copy under the new ID.

**Fonic 0.2.1 for SP-16** adds smoother lettering and a [choice of panel skins](clap/README.md#sp-16-screen). Tap **Presets** or the preset name, then choose **Classic** or **Desktop**. Fonic remembers the choice on the stick across tracks, projects and restarts.

The [Flux bank and pad guide](Presets/Flux.md) covers 32 new factory sounds. Select **Presets → Flux** on the SP-16 or load the [desktop patches](Presets/Flux%20Patches) in a VST3 host. Try 24 Crowd Clap with Morph or 29 Fold Bass with overlapping notes and pressure.

## Build the SP-16 CLAP plug-in

See [clap/README.md](clap/README.md). In short, desktop smoke test on Windows:

```bat
clap\build.bat
```

The SP-16 ARM build uses the sp16plugins Docker toolchain described there. The release ZIP is unzipped on the computer, and `Fonic.clap` and the `Fonic` folder are dragged into the `Plugins` folder of the SP-16 USB stick. The ZIPs up to 0.1.16 have an older layout: copy only the `.clap` file from them into that folder.

## Build the desktop JUCE plug-in

Open `Fonic.jucer` in Projucer and regenerate the exporters, or open `Builds/VisualStudio2026/Fonic.sln` directly when JUCE 9.0.7 or newer is installed at `C:\JUCE` (the path stored in the generated exporter).

## Development material

`Presets/` holds the desktop `.vstpreset` files. Run `python3 -B tools/gen_presets.py` for the original CLAP bank. Run `python3 -B tools/gen_flux.py` to build both Flux formats from `tools/flux.py`. Add `--check` to the Flux command to verify them without writing. `tools/`, `analysis/`, and `Research_microtonic-architecture.md` are the measurement, fitting, and reverse-engineering notes used during development; they are not needed to build the plug-in.

## Licence

MIT for Fonic itself, in the name of the Minitonic authors. Bundled third-party components keep their own notices; see `clap/release-docs/LICENSES.txt` and `clap/LICENSE-sp16plugins`.
