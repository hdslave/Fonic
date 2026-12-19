# SPDX-License-Identifier: MIT
"""Check source attack conversion and the CLAP factory transient adjustments."""
import csv
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from gen_presets import inv_attack, parse_vstpreset


def attack_ms(x):
    return x * 10 ** ((12 * x - 7) / 5) * 1000


def main():
    for i in range(10001):
        x = i / 10000
        if abs(inv_attack(attack_ms(x)) - x) > 1e-10:
            raise ValueError(f"Attack inverse failed at {x}")

    bank = ROOT / "clap/src/preset_data.inc"
    with tempfile.TemporaryDirectory() as folder:
        generated = Path(folder) / bank.name
        subprocess.run([sys.executable, "-B", str(ROOT / "tools/gen_presets.py"),
                        "--output", str(generated)], check=True)
        if generated.read_bytes() != bank.read_bytes():
            raise ValueError("Regenerate the CLAP factory bank with tools/gen_presets.py")

        subprocess.run([sys.executable, "-B", str(ROOT / "tools/gen_presets.py"),
                        "--source-attacks", "--output", str(generated)], check=True)
        source = generated.read_text(encoding="utf-8").splitlines()[1:]

    def unpack(row):
        return json.loads(row.rstrip(",").replace("{", "[").replace("}", "]"))

    with (ROOT / "tools/clap_attacks.csv").open(newline="") as f:
        edits = {r["key"]: r for r in csv.DictReader(f)}
    shipped = bank.read_text(encoding="utf-8").splitlines()[1:]
    if len(source) != len(shipped) or len(shipped) != 430:
        raise ValueError("Missing factory presets")
    for row, original in zip(shipped, source):
        key, name, category, values = unpack(row)
        src_key, _, _, source_values = unpack(original)
        if key != src_key or any(x != y for i, (x, y) in enumerate(zip(values, source_values)) if i not in (5, 11)):
            raise ValueError(f"Unexpected non-attack edit in {key}")
        edit = edits.get(key, {})
        patch = ROOT / "Presets" / (category + " Patches") / (name + ".vstpreset")
        params = parse_vstpreset(patch)
        for tag, index in (("oscAttack", 5), ("noiseAttack", 11)):
            src_ms = params[tag]
            if not math.isclose(attack_ms(source_values[index]), src_ms, rel_tol=1e-5):
                raise ValueError(f"Incorrect source time for {key} {tag}")
            override = edit.get(tag + "Ms")
            ms = float(override) if override else src_ms
            if override and not 0 <= ms < src_ms:
                raise ValueError(f"Expected a shorter factory attack for {key} {tag}")
            result = attack_ms(values[index])
            # The bank serializes normalised controls with six significant digits.
            if not math.isclose(result, ms, rel_tol=1e-5) or (ms == 0) != (result == 0):
                raise ValueError(f"{key} {tag} expected {ms} ms, got {result} ms")
    print(f"Checked {len(shipped)} presets including {len(edits)} factory attack adjustments")


if __name__ == "__main__":
    main()
