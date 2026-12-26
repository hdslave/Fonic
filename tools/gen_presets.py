#!/usr/bin/env python3
"""Bake Presets/<Category>/<Name>.vstpreset into clap/src/preset_data.inc for the CLAP port.

The .vstpreset files hold JUCE plain parameter values (Hz, ms, dB, ...). The CLAP plug-in stores
0..1 or ranged values and maps them in fonic.cpp. Selected factory patches keep their
percussive CLAP attacks. Use --source-attacks to hear the unmodified source times.
"""
import argparse
import csv
import math
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SRC = os.path.join(ROOT, "Presets")
OUT = os.path.join(ROOT, "clap", "src", "preset_data.inc")

# parameter order must match enum Param in fonic.cpp
ORDER = [
    "oscWave", "oscFreq", "pitchModShape", "pitchModAmt", "pitchModRate", "oscAttack", "oscDecay",
    "noiseFiltMode", "noiseFiltFreq", "noiseQ", "noiseEnvShape", "noiseAttack", "noiseDecay", "noiseStereo",
    "mix", "eqFreq", "eqGain", "distort", "level", "pan",
    "velOsc", "velNoise", "velMod",
]


def clamp(x, lo, hi):
    return max(lo, min(hi, x))


def inv_freq(f):  # rFreq: 20 * 1000^x
    return clamp(math.log(clamp(f, 20.0, 20000.0) / 20.0) / math.log(1000.0), 0.0, 1.0)


def inv_mod_amt(a):  # rModAmt: b|b|96, b = 2x-1
    a = clamp(a, -96.0, 96.0)
    b = math.copysign(math.sqrt(abs(a) / 96.0), a) if a else 0.0
    return clamp((b + 1.0) / 2.0, 0.0, 1.0)


def inv_rate(r):  # rRate: 20000 * x^(1/0.3)
    return clamp((clamp(r, 0.0, 20000.0) / 20000.0) ** 0.3, 0.0, 1.0)


def inv_attack(t):
    # Invert x * 10^((12x-7)/5) * 1000 ms, matching the JUCE range.
    if t <= 0.0:
        return 0.0
    if t >= 10000.0:
        return 1.0
    lo, hi = 0.0, 1.0
    for _ in range(40):
        x = (lo + hi) * 0.5
        if x * 10.0 ** ((12.0 * x - 7.0) / 5.0) * 1000.0 < t:
            lo = x
        else:
            hi = x
    return (lo + hi) * 0.5


def inv_decay(t):  # rDecay: 10^(3x+1) ms
    return clamp((math.log10(clamp(t, 10.0, 10000.0)) - 1.0) / 3.0, 0.0, 1.0)


def inv_q(q):  # rQ: 0.1 * 100000^x
    return clamp(math.log10(clamp(q, 0.1, 10000.0) / 0.1) / 5.0, 0.0, 1.0)


def inv_noise_decay(t):  # rNoiseDecay: 6.6667 + (10000-6.6667) x^(1/0.3)
    x = (clamp(t, 6.6667, 10000.0) - 6.6667) / (10000.0 - 6.6667)
    return clamp(x ** 0.3, 0.0, 1.0)


def inv_level(db):  # rLevel: 60x - 49 - 1/x  ->  60x^2 - (49+L)x - 1 = 0
    if db <= -60.0:
        return 0.0
    db = clamp(db, -60.0, 10.0)
    return clamp(((49.0 + db) + math.sqrt((49.0 + db) ** 2 + 240.0)) / 120.0, 0.0, 1.0)


# plain units -> stored value, per parameter id. Missing entries pass through clamped to their range.
INVERSE = {
    "oscFreq": inv_freq,
    "pitchModAmt": inv_mod_amt,
    "pitchModRate": inv_rate,
    "oscAttack": inv_attack,
    "noiseAttack": inv_attack,
    "oscDecay": inv_decay,
    "noiseFiltFreq": inv_freq,
    "noiseQ": inv_q,
    "noiseDecay": inv_noise_decay,
    "eqFreq": inv_freq,
    "level": inv_level,
}

DIRECT_RANGE = {  # id: (min, max) for the pass-through parameters
    "oscWave": (0, 2), "pitchModShape": (0, 2), "noiseFiltMode": (0, 2), "noiseEnvShape": (0, 2),
    "noiseStereo": (0, 1), "mix": (0, 1), "eqGain": (-40, 40), "distort": (0, 1), "pan": (-1, 1),
    "velOsc": (0, 2), "velNoise": (0, 2), "velMod": (0, 2),
}

PARAM_RE = re.compile(r'<PARAM id="(\w+)" value="([^"]+)"/>')


def parse_vstpreset(path):
    with open(path, "rb") as f:
        data = f.read().decode("utf-8", errors="replace")
    return {m.group(1): float(m.group(2)) for m in PARAM_RE.finditer(data)}


def slug(text):
    return re.sub(r"-+", "-", re.sub(r"[^a-z0-9]+", "-", text.lower())).strip("-")


def factory_attacks():
    # Milliseconds from the earlier CLAP bank, only on layers that lost
    # their transient. A blank cell keeps the source time. Zero is instant.
    edits = {}
    with open(os.path.join(ROOT, "tools", "clap_attacks.csv"), newline="") as f:
        for row in csv.DictReader(f):
            key, osc, noise = row["key"], row["oscAttackMs"], row["noiseAttackMs"]
            if key in edits or not (osc or noise):
                raise ValueError(f"Duplicate or empty factory attack entry: {key}")
            edits[key] = {pid: float(ms) for pid, ms in (("oscAttack", osc), ("noiseAttack", noise)) if ms}
    return edits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", default=OUT, help="destination for the generated include file")
    parser.add_argument("--source-attacks", action="store_true", help="use unmodified source attack times")
    args = parser.parse_args()
    edits = {} if args.source_attacks else factory_attacks()

    rows = []
    seen_keys = {}
    for dp, dirs, fns in os.walk(SRC):
        if dp == SRC and "Flux Patches" in dirs:
            dirs.remove("Flux Patches")  # gen_flux.py handles the extended presets
        for fn in sorted(fns):
            if not fn.lower().endswith(".vstpreset"):
                continue
            category = os.path.relpath(dp, SRC).replace(os.sep, "/")
            category = re.sub(r"\s*Patches\s*$", "", category, flags=re.I).strip() or "Other"
            name = os.path.splitext(fn)[0]
            plain = parse_vstpreset(os.path.join(dp, fn))
            if "oscFreq" not in plain:
                continue
            key = slug(category) + "/" + slug(name)
            n = seen_keys.get(key, 0)
            seen_keys[key] = n + 1
            if n:
                key += "-" + str(n + 1)
            for pid, ms in edits.pop(key, {}).items():
                if not 0 <= ms < plain[pid]:
                    raise ValueError(f"Expected a shorter factory attack for {key} {pid}")
                plain[pid] = ms
            values = []
            for pid in ORDER:
                v = plain.get(pid, 0.0)
                if pid in INVERSE:
                    v = INVERSE[pid](v)
                else:
                    lo, hi = DIRECT_RANGE[pid]
                    v = clamp(v, lo, hi)
                values.append(v)
            rows.append((key, name, category, values))
    if edits:
        raise ValueError(f"Unknown factory attack keys: {sorted(edits)}")
    rows.sort(key=lambda r: (r[2].lower(), r[1].lower()))

    with open(args.output, "w", newline="\n") as f:
        f.write("// Generated by tools/gen_presets.py from Presets/. Do not edit.\n")
        for key, name, category, values in rows:
            vals = ", ".join(f"{v:.6g}" for v in values)
            f.write(f'{{"{key}", "{name}", "{category}", {{{vals}}}}},\n')
    print(f"{len(rows)} presets -> {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
