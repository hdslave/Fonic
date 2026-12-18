#!/usr/bin/env python3
"""Validate fitted .vstpreset files by loading them into the actual Minitonic VST3."""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
from ab_compare import MINI_VST3, clamp
from fit_core import SR, TargetLoss, load_bridge, load_target, render_voice

CONTINUOUS = {
    "oscWave": "osc_waveform", "oscFreq": "osc_freq", "pitchModAmt": "pitch_mod_amount",
    "pitchModRate": "pitch_mod_rate", "oscAttack": "osc_attack", "oscDecay": "osc_decay",
    "noiseFiltMode": "filter_mode", "noiseFiltFreq": "filter_freq", "noiseQ": "filter_q",
    "noiseAttack": "noise_attack", "noiseDecay": "noise_decay", "mix": "mix",
    "eqFreq": "eq_freq", "eqGain": "eq_gain", "distort": "distort", "level": "level", "pan": "pan",
    "velOsc": "vel_osc", "velNoise": "vel_noise", "velMod": "vel_mod",
}
CHOICES = {
    "pitchModShape": ("pitch_mod_shape", ["Decaying", "Sine", "Random"]),
    "noiseEnvShape": ("noise_env_shape", ["Exponential", "Linear", "Clap"]),
    "noiseStereo": ("noise_stereo", ["Off", "On"]),
}


def render_loaded_preset(plugin, seconds, velocity=127, sample_rate=SR, warmup=0.1):
    midi = [(bytes([0x90, 60, int(clamp(velocity, 1, 127))]), warmup)]
    audio = plugin(midi, duration=seconds + warmup, sample_rate=sample_rate,
                   num_channels=2, buffer_size=512, reset=True)
    audio = np.asarray(audio, dtype=np.float32)
    if audio.ndim == 1:
        audio = np.stack([audio, audio])
    return audio[:, int(sample_rate * warmup):]


def validate_entry(entry, plugin, lib):
    preset = str(Path(entry["preset"]).resolve())
    plugin.load_preset(preset)
    expected = entry["params"]
    mismatches = []
    for param, prop in CONTINUOUS.items():
        actual = float(getattr(plugin, prop))
        want = float(expected[param])
        if abs(actual - want) > max(2e-3, abs(want) * 2e-4):
            mismatches.append({"param": param, "expected": want, "actual": actual})
    for param, (prop, labels) in CHOICES.items():
        actual_value = getattr(plugin, prop)
        actual = float(int(bool(actual_value)) if param == "noiseStereo" else labels.index(actual_value))
        want = float(expected[param])
        if abs(actual - want) > 0.1:
            mismatches.append({"param": param, "expected": want, "actual": actual})

    target = load_target(entry["target"])
    seconds = target.shape[1] / SR
    direct = render_voice(expected, seconds, lib)
    loaded = render_loaded_preset(plugin, seconds)
    n = min(direct.shape[1], loaded.shape[1])
    direct = direct[:, :n]
    loaded = loaded[:, :n]
    if n < target.shape[1]:
        missing = target.shape[1] - n
        direct = np.pad(direct, ((0, 0), (0, missing)), mode="constant")
        loaded = np.pad(loaded, ((0, 0), (0, missing)), mode="constant")
        n = target.shape[1]
    a = direct.ravel()
    b = loaded.ravel()
    denom = float(np.sqrt(np.sum(a * a) * np.sum(b * b)))
    corr = float(np.sum(a * b) / denom) if denom > 1e-12 else 0.0
    max_diff = float(np.max(np.abs(a - b)))
    # Noise and random pitch modulation make exact waveform correlation depend on the
    # current noise state. Use perceptual-loss equivalence whenever noise is audible.
    noise_audible = float(expected.get("mix", 0.0)) > 0.02
    strict_render = int(round(expected.get("pitchModShape", 0.0))) != 2 and not noise_audible
    loss_delta = 0.0
    error_ratio = float(np.sqrt(np.mean((a - b) ** 2)) / (np.sqrt(np.mean(a * a)) + 1e-12))
    if strict_render:
        render_ok = corr > 0.999 and error_ratio < 0.05
    else:
        target_loss = TargetLoss(target)
        direct_losses = []
        for realization in (0, 1, 2):
            realization_audio = render_voice(expected, seconds, lib, realization=realization)[:, :n]
            direct_losses.append(float(target_loss.compare(realization_audio)[0]))
        loaded_loss, _ = target_loss.compare(loaded)
        direct_loss = float(np.mean(direct_losses))
        loss_delta = float(loaded_loss - direct_loss)
        render_ok = min(direct_losses) - 0.25 <= loaded_loss <= max(direct_losses) + 0.25
    ok = not mismatches and render_ok
    return {
        "target": entry["target"], "preset": preset, "ok": ok,
        "param_mismatches": mismatches, "render_correlation": corr, "render_max_diff": max_diff,
        "render_error_ratio": error_ratio, "random_mode_loss_delta": loss_delta,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("report", help="fit_report.json from tools/fit_wavs.py")
    ap.add_argument("--out", help="validation JSON output path")
    ap.add_argument("--limit", type=int, default=0)
    args = ap.parse_args()

    from pedalboard import load_plugin
    report = json.loads(Path(args.report).read_text(encoding="utf-8"))
    entries = [x for x in report["entries"] if "error" not in x]
    if args.limit:
        entries = entries[:args.limit]
    plugin = load_plugin(str(MINI_VST3))
    lib = load_bridge()
    rows = []
    for i, entry in enumerate(entries):
        try:
            row = validate_entry(entry, plugin, lib)
        except Exception as e:
            row = {"target": entry.get("target"), "preset": entry.get("preset"), "ok": False,
                   "error": f"{type(e).__name__}: {e}"}
        rows.append(row)
        status = "ok" if row.get("ok") else "FAIL"
        print(f"{i + 1}/{len(entries)} {status} {Path(str(entry['target'])).name}")
    valid = [x for x in rows if x.get("ok")]
    result = {
        "report": str(Path(args.report).resolve()), "count": len(rows), "ok_count": len(valid),
        "mean_render_correlation": float(np.mean([x.get("render_correlation", 0.0) for x in rows])),
        "max_render_diff": float(max([x.get("render_max_diff", 999.0) for x in rows] or [0.0])),
        "entries": rows,
    }
    out = Path(args.out) if args.out else Path(args.report).with_name("vst3_validation.json")
    out.write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(f"validated {len(valid)}/{len(rows)}; wrote {out}")
    return 0 if len(valid) == len(rows) else 1


if __name__ == "__main__":
    sys.exit(main())
