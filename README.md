# Fonic

Fonic is a Microtonic-style monophonic drum synthesizer. It began as Minitonic, and the desktop plug-in still has that name. This repository contains two implementations of the same DSP voice:

- `clap/` — Fonic, the SP-16 CLAP plug-in, including the device screen, encoder pages, state handling, and 430 bundled factory presets.
- `Source/` plus `Minitonic.jucer` — Minitonic, the desktop JUCE plug-in, and the shared `DrumVoice.h` DSP implementation.

Both are independent implementations and are not affiliated with Sonic Charge.

## Build the SP-16 CLAP plug-in

See [clap/README.md](clap/README.md). In short, desktop smoke test on Windows:

```bat
clap\build.bat
```

The SP-16 ARM build uses the sp16plugins Docker toolchain described there. The release ZIP is unpacked at the root of the SP-16 USB stick.

## Build the desktop JUCE plug-in

Open `Minitonic.jucer` in Projucer and regenerate the exporters, or open `Builds/VisualStudio2026/Minitonic.sln` directly when JUCE 9.0.7 or newer is installed at `C:\JUCE` (the path stored in the generated exporter).

## Development material

`Presets/` holds the desktop `.vstpreset` files baked into the CLAP plug-in. `tools/`, `analysis/`, and `Research_microtonic-architecture.md` are the measurement, fitting, and reverse-engineering notes used during development; they are not needed to build the plug-in.

## Licence

MIT for Fonic and Minitonic themselves. Bundled third-party components keep their own notices; see `clap/release-docs/LICENSES.txt` and `clap/LICENSE-sp16plugins`.
