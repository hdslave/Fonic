# Minitonic CLAP (SP-16)

CLAP 1.2 instrument following the [sp16plugins](https://github.com/hdslave/sp16plugins) standard. The sound is
`../Source/DrumVoice.h`, shared unchanged with the JUCE plug-in; `src/plugin_base.*`, `cmake/`, `external/` and
`package.sh` come from the sp16plugins template (MIT, see `LICENSE-sp16plugins`).

- Plug-in id `io.github.nicokaniak.minitonic` (never change once released).
- 33 parameters, 6 encoder pages (Oscillator, Noise, Output, Velocity, Snap Pitch, Snap Time), `clap.state`, note port
  (CLAP dialect), NOTE_END, choke (64-frame fade), `CLAP_PROCESS_SLEEP` when silent. One monophonic voice, last note
  retriggers; key 60 = pitch 0.
- Screen page (org.sixteen.screen v1+v2) and the 430 factory presets are built in.

## Desktop build + smoke test (Windows/MSVC)

    clap\build.bat

## SP-16 build (32-bit ARM, Cortex-A9/NEON, softfp, glibc 2.13, static C++ runtime)

    docker build -t sp16plugins-toolchain <sp16plugins>/toolchain        # once, an hour or more
    docker run --rm -v "%CD%":/repo -w /repo/clap sp16plugins-toolchain sh -c "cmake -S . -B build-unit -DCMAKE_TOOLCHAIN_FILE=cmake/sp16plugins-unit.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build-unit"

The mount must be the repository root (DrumVoice.h is included from ../Source). sp16plugins-check is built from the
sp16plugins repo inside the same image. Copy the .clap into the container first: stat() on the Windows-mounted volume
fails with EOVERFLOW under qemu-arm, which the checker reports as "no such file or bundle binary".

    docker run --rm -v "%CD%":/repo -v <sp16plugins>:/sp16 sp16plugins-toolchain sh -c "cp /repo/clap/build-unit/minitonic.clap /tmp/ && qemu-arm -L /opt/sp16/sysroot /sp16/build-unit/conformance/sp16plugins-check --unit -j 3 --timeout 1800 /tmp/minitonic.clap"
    docker run --rm -v "%CD%":/repo sp16plugins-toolchain sh -c "cp /repo/clap/build-unit/minitonic.clap /tmp/ && cp -r /repo/clap/release-docs /tmp/docs && cd /tmp && bash /repo/clap/package.sh --name Minitonic /tmp/minitonic.clap /tmp/docs /tmp/minitonic-0.1.0.zip && cp /tmp/minitonic-0.1.0.zip /repo/clap/"

Known warnings: the checker reports block-split differences up to ~3e-4 (WARN, tolerance 1e-4, limit 1e-2). Cause:
control-rate smoothing steps per 32-sample block inside DrumVoice. Within spec; identical behaviour in the JUCE version.

Unzip the ZIP at the root of the stick. `release-docs/` is the documentation payload shipped beside the plug-in.
