#!/usr/bin/env python3
"""Convert Sonic Charge Microtonic .mtdrum patches into Fonic .vstpreset files.

Reads the text patch format from the Microtonic Drum Patches folder, maps the values
into Fonic's parameter units/ranges, and writes one .vstpreset per patch,
mirroring the category folders. Run:

    python tools/convert_presets.py

Output: Presets/<Category>/<Name>.vstpreset next to this script's repo root.
"""
import os
import re
import struct
import sys

SRC = r"C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category"
DST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Presets")

# component class id of the Fonic VST3, from moduleinfo.json
CID = "ABCDEF019182FAEB4D616E7541647070"

WAVE = {"Sine": 0, "Triangle": 1, "Saw": 2}
MOD_MODE = {"Decay": 0, "Sine": 1, "Noise": 2}
FILT = {"LP": 0, "BP": 1, "HP": 2}
ENV_SHAPE = {"Exp": 0, "Linear": 1, "Mod": 2}


def clamp(x, lo, hi):
    return max(lo, min(hi, x))


def num(v):
    m = re.match(r"\s*([+-]?\d+(?:\.\d+)?(?:e[+-]?\d+)?)", v, re.I)
    if m:
        return float(m.group(1))
    return float("-inf") if v.lstrip().lower().startswith("-inf") else 0.0


def parse_patch(path):
    d = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"\s*(\w+)\s*[=:]\s*(.+?)\s*$", line)  # V1/V2 use '=', V3 uses ':'
            if m:
                d[m.group(1)] = m.group(2)
    return d


def map_params(d):
    """.mtdrum units -> Fonic plain parameter values."""
    p = {}
    p["oscWave"] = float(WAVE.get(d.get("OscWave", "Sine"), 0))
    p["oscFreq"] = clamp(num(d.get("OscFreq", "100")), 20.0, 20000.0)
    p["oscAttack"] = clamp(num(d.get("OscAtk", "0")), 0.0, 10000.0)
    p["oscDecay"] = clamp(num(d.get("OscDcy", "316.23")), 10.0, 10000.0)

    p["pitchModShape"] = float(MOD_MODE.get(d.get("ModMode", "Decay"), 0))
    # units are mode-dependent: decay sweep time in ms ("inf" means hold), sine/random rates in Hz.
    rate_text = d.get("ModRate", "353.33")
    p["pitchModRate"] = 0.0 if "inf" in rate_text.lower() else clamp(num(rate_text), 0.0, 20000.0)
    p["pitchModAmt"] = clamp(num(d.get("ModAmt", "0")), -96.0, 96.0)

    p["noiseFiltMode"] = float(FILT.get(d.get("NFilMod", "LP"), 0))
    p["noiseFiltFreq"] = clamp(num(d.get("NFilFrq", "20000")), 20.0, 20000.0)
    p["noiseQ"] = clamp(num(d.get("NFilQ", "0.70710683")), 0.1, 10000.0)

    p["noiseEnvShape"] = float(ENV_SHAPE.get(d.get("NEnvMod", "Exp"), 0))
    p["noiseAttack"] = clamp(num(d.get("NEnvAtk", "0")), 0.0, 10000.0)
    p["noiseDecay"] = clamp(num(d.get("NEnvDcy", "316.23")), 6.6667, 10000.0)
    p["noiseStereo"] = 1.0 if d.get("NStereo", "Off").lower() == "on" else 0.0

    # mix is written "osc% / noise%"
    mixv = d.get("Mix", "50/50").split("/")
    noise_pct = num(mixv[1]) if len(mixv) > 1 else 50.0
    p["mix"] = clamp(noise_pct / 100.0, 0.0, 1.0)

    p["eqFreq"] = clamp(num(d.get("EQFreq", "1000")), 20.0, 20000.0)
    p["eqGain"] = clamp(num(d.get("EQGain", "0")), -40.0, 40.0)
    p["distort"] = clamp(num(d.get("DistAmt", "0")) / 100.0, 0.0, 1.0)

    ldb = num(d.get("Level", "0"))
    p["level"] = clamp(ldb, -60.0, 10.0)

    p["pan"] = clamp(num(d.get("Pan", "0")) / 100.0, -1.0, 1.0)

    p["velOsc"] = clamp(num(d.get("OscVel", "100")) / 100.0, 0.0, 2.0)
    p["velNoise"] = clamp(num(d.get("NVel", "100")) / 100.0, 0.0, 2.0)
    p["velMod"] = clamp(num(d.get("ModVel", "0")) / 100.0, 0.0, 2.0)
    return p


def state_xml(params):
    # matches the ValueTree XML written by apvts.copyState() and read by replaceState()
    rows = "".join(
        f'  <PARAM id="{k}" value="{v:.6g}"/>\n' for k, v in params.items()
    )
    return "<PARAMETERS>\n" + rows + "</PARAMETERS>\n"


def vstpreset_bytes(comp_bytes, cid=CID):
    # layout per Steinberg spec: header, chunk data, then the chunk list at the end
    header_size = 4 + 4 + 32 + 8
    comp_off = header_size
    list_off = comp_off + len(comp_bytes)

    out = b"VST3" + struct.pack("<i", 1) + cid.encode("ascii") + struct.pack("<q", list_off)
    out += comp_bytes
    out += b"List" + struct.pack("<i", 1)
    out += b"Comp" + struct.pack("<q", comp_off) + struct.pack("<q", len(comp_bytes))

    return out


def write_vstpreset(path, comp_bytes, cid=CID):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(vstpreset_bytes(comp_bytes, cid))


# The original factory voice held these three notes steady at 44.1 and 48 kHz.
# Keep their random rates available for editing with the full-resolution filter.
STEADY_EFFECTS = {"RD UnstableFX", "SC Clock Nexus", "SC Wiggly Bizzy"}


def main():
    if not os.path.isdir(SRC):
        print(f"source not found: {SRC}", file=sys.stderr)
        return 1
    count = skipped = 0
    for dp, _, fns in os.walk(SRC):
        for fn in sorted(fns):
            if not fn.lower().endswith(".mtdrum"):
                continue
            src = os.path.join(dp, fn)
            d = parse_patch(src)
            if "OscFreq" not in d:
                skipped += 1
                continue
            rel = os.path.relpath(src, SRC)
            out = os.path.join(DST, os.path.splitext(rel)[0] + ".vstpreset")
            params = map_params(d)
            if os.path.dirname(rel) == "Effect Patches" and os.path.splitext(fn)[0] in STEADY_EFFECTS:
                params["pitchModAmt"] = 0.0
            xml = state_xml(params)
            write_vstpreset(out, xml.encode("utf-8"))
            count += 1
    print(f"converted {count}, skipped {skipped} -> {os.path.abspath(DST)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
