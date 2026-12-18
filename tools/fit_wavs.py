#!/usr/bin/env python3
"""Inverse-fit Minitonic classic synth parameters to one-shot WAV files."""
import argparse
import json
import math
import os
import random
import sys
import time
import zlib
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path

import cma
import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
from convert_presets import state_xml, write_vstpreset
from fit_core import (
    FEATURE_WEIGHTS, FIT_ORDER, MAX_SECONDS, NOTE, ROOT, SR, VELOCITY,
    TargetLoss, decode_vector, encode_params, extract_features, feature_vector,
    load_bridge, load_target, read_vstpreset_params, render_voice, safe_name, stereo_rms_db, stereo_width, write_audio,
)

DEFAULT_TARGET_ROOT = Path(os.environ.get("TRIAZ_ROOT", "Triaz"))
DEFAULT_OUT = ROOT / "analysis" / "triaz_fit"
SEED_SECONDS = 2.0


def build_factory_cache(lib, preset_root=ROOT / "Presets", cache_path=None, force=False):
    cache_path = Path(cache_path) if cache_path else None
    if cache_path and cache_path.exists() and not force:
        data = json.loads(cache_path.read_text(encoding="utf-8"))
        if data.get("version") == 4:
            return data["entries"]
    entries = []
    files = sorted(Path(preset_root).rglob("*.vstpreset"))
    for i, path in enumerate(files):
        try:
            params = read_vstpreset_params(path)
            if len(params) < 23:
                continue
            audio = render_voice(params, SEED_SECONDS, lib)
            entries.append({
                "path": str(path.relative_to(ROOT)), "name": path.stem, "category": path.parent.name,
                "params": params, "features": extract_features(audio),
            })
        except Exception as e:
            print(f"seed render skipped {path}: {e}", file=sys.stderr)
        if (i + 1) % 100 == 0:
            print(f"factory cache: {i + 1}/{len(files)}")
    if cache_path:
        cache_path.parent.mkdir(parents=True, exist_ok=True)
        cache_path.write_text(json.dumps({"version": 4, "entries": entries}), encoding="utf-8")
    return entries


def rank_seeds(target_features, entries):
    factory = np.array([feature_vector(e["features"]) for e in entries], dtype=np.float64)
    mean = np.mean(factory, axis=0)
    std = np.std(factory, axis=0)
    std = np.where(std < 1e-6, 1.0, std)
    tv = (feature_vector(target_features) - mean) / std
    distances = []
    for row in factory:
        sv = (row - mean) / std
        distances.append(float(np.sqrt(np.sum(((sv - tv) * FEATURE_WEIGHTS) ** 2))))
    return sorted(enumerate(distances), key=lambda x: x[1])


def choose_seed(target_features, entries):
    idx, distance = rank_seeds(target_features, entries)[0]
    return entries[idx], distance


def choose_targets(root, count, seed=7):
    root = Path(root)
    files = sorted(root.rglob("*.wav"))
    by_category = {}
    for p in files:
        rel = p.relative_to(root)
        cat = rel.parts[1] if len(rel.parts) > 2 else rel.parts[0]
        by_category.setdefault(cat, []).append(p)
    rng = random.Random(seed)
    if count <= 0:
        return files
    pools = {}
    for cat, xs in by_category.items():
        xs = list(xs)
        rng.shuffle(xs)
        pools[cat] = xs
    chosen = []
    round_index = 0
    while len(chosen) < count:
        added = False
        for cat in sorted(pools):
            xs = pools[cat]
            if round_index < len(xs):
                chosen.append(xs[round_index])
                added = True
                if len(chosen) >= count:
                    break
        if not added:
            break
        round_index += 1
    return chosen


def render_with_matched_level(p, seconds, lib, target_rms_db, target_peak_db=None):
    audio = render_voice(p, seconds, lib)
    current = stereo_rms_db(audio)
    adjusted = dict(p)
    wanted_delta = target_rms_db - current
    adjusted["level"] = float(max(-60.0, min(10.0, float(p.get("level", 0.0)) + wanted_delta)))
    actual_delta = adjusted["level"] - float(p.get("level", 0.0))
    if abs(actual_delta) > 1e-6:
        audio = audio * float(10.0 ** (actual_delta / 20.0))
    if target_peak_db is not None:
        peak_db = 20.0 * math.log10(float(np.max(np.abs(audio))) + 1e-9)
        peak_delta = min(0.0, target_peak_db - peak_db)
        if peak_delta < -1e-6:
            before = float(adjusted["level"])
            adjusted["level"] = float(max(-60.0, before + peak_delta))
            audio = audio * float(10.0 ** ((adjusted["level"] - before) / 20.0))
    return adjusted, audio


def harmonic_ratios_db(mono, f0, sample_rate=SR):
    n = len(mono)
    start = int(0.12 * n)
    length = min(int(0.28 * n), int(0.35 * sample_rate))
    seg = np.asarray(mono[start:start + length], dtype=np.float32)
    if len(seg) < 512 or f0 <= 0.0:
        return None
    seg = seg * np.hanning(len(seg)).astype(np.float32)
    nfft = 16384
    spec = np.abs(np.fft.rfft(seg, nfft))
    freqs = np.fft.rfftfreq(nfft, 1.0 / sample_rate)
    harmonic_mag = []
    for harmonic in (1, 2, 3, 4, 5):
        center = harmonic * f0
        mask = (freqs > center * 0.96) & (freqs < center * 1.04)
        harmonic_mag.append(float(np.max(spec[mask])) if np.any(mask) else 1e-12)
    return [20.0 * math.log10((harmonic_mag[i] + 1e-12) / (harmonic_mag[0] + 1e-12)) for i in range(1, 5)]


def estimate_osc_wave(ratios):
    if ratios is None:
        return None
    h2, h3, _, _ = ratios
    if h2 > -32.0:
        return float(1.0 + max(0.0, min(1.0, (h2 + 18.0) / 12.0)))
    if h3 > -45.0:
        return float(max(0.0, min(1.0, (h3 + 34.0) / 15.0)))
    return 0.0


def guided_initial_params(target, features, base):
    """Target-analysis starting point; caller still compares it against the raw seed."""
    p = dict(base)
    freq, conf, tonal, track_rms = target.pitch
    strong = np.flatnonzero(conf > 0.35)
    weights = track_rms * track_rms
    tonalness = float(np.sum(weights * tonal) / (np.sum(weights) + 1e-12)) if len(tonal) else 0.0

    if len(strong) >= 3 and tonalness > 0.05:
        tail_idx = strong[max(0, int(len(strong) * 0.65)):]
        tail_freq = float(np.exp(np.mean(np.log(freq[tail_idx] + 1e-6))))
        if math.isfinite(tail_freq):
            p["oscFreq"] = float(max(20.0, min(20000.0, tail_freq)))
            wave = estimate_osc_wave(harmonic_ratios_db(target.mono, tail_freq, target.sample_rate))
            if wave is not None and tonalness > 0.15:
                p["oscWave"] = wave
        if tonalness > 0.25:
            p["pitchModShape"] = 0.0

        early_idx = strong[:max(2, min(5, len(strong) // 4))]
        early_freq = float(np.exp(np.mean(np.log(freq[early_idx] + 1e-6))))
        if int(round(p.get("pitchModShape", 0.0))) == 0 and tail_freq > 0.0:
            offset = 12.0 * math.log2((early_freq + 1e-6) / tail_freq)
            if abs(offset) > 1.5:
                # Short analysis windows underestimate fast sweeps; expand the first estimate.
                p["pitchModAmt"] = float(max(-96.0, min(96.0, offset * 1.8)))
                offsets = 12.0 * np.log2((freq + 1e-6) / tail_freq)
                times = np.arange(len(freq), dtype=np.float32) * 512.0 / SR
                crossing = float(offset / math.e)
                for idx in strong:
                    if abs(float(offsets[idx])) <= abs(crossing) and np.sign(float(offsets[idx]) or offset) == np.sign(offset):
                        rate_ms = float(times[idx] * 6907.0)
                        if math.isfinite(rate_ms):
                            p["pitchModRate"] = float(max(40.0, min(3000.0, rate_ms)))
                        break

    p["mix"] = float(max(0.05, min(0.95, 1.0 - math.sqrt(max(0.0, tonalness)))))

    decay_estimates = []
    if features.get("decay20_ms", 0.0) > 0.0:
        decay_estimates.append(3.0 * float(features["decay20_ms"]))
    if features.get("decay40_ms", 0.0) > 0.0:
        decay_estimates.append(1.5 * float(features["decay40_ms"]))
    if decay_estimates:
        decay = float(max(20.0, min(8000.0, sorted(decay_estimates)[len(decay_estimates) // 2])))
        p["oscDecay"] = decay
        p["noiseDecay"] = decay

    attack = float(features.get("attack_rise_ms", 0.0))
    if attack < 2.0:
        attack = 0.0
    attack = float(max(0.0, min(1000.0, attack)))
    p["oscAttack"] = attack
    p["noiseAttack"] = attack

    bands = target.spec["bands"]
    high = float(bands[3] + bands[4])
    low = float(bands[0] + bands[1])
    if float(p["mix"]) > 0.5:
        centroid = float(target.spec["centroid"])
        if math.isfinite(centroid):
            p["noiseFiltFreq"] = float(max(100.0, min(12000.0, centroid)))
        if high > 0.55 and low < 0.10:
            p["noiseFiltMode"] = 1.6
        elif high > 0.35 and low < 0.25:
            p["noiseFiltMode"] = 1.2
        elif low > 0.50:
            p["noiseFiltMode"] = 0.2
        else:
            p["noiseFiltMode"] = 0.8

    left = float(np.mean(target.audio[0] * target.audio[0]))
    right = float(np.mean(target.audio[1] * target.audio[1]))
    if left + right > 1e-12:
        power_ratio = max(-1.0, min(1.0, (right - left) / (right + left)))
        p["pan"] = float(max(-0.9, min(0.9, math.asin(power_ratio) / (0.5 * math.pi))))
    return p


def fit_one(path, seed_entry, lib, maxiter=60, cma_seed=1):
    target_audio = load_target(path)
    seconds = target_audio.shape[1] / SR
    target = TargetLoss(target_audio, SR)
    seed_entries = seed_entry if isinstance(seed_entry, list) else [seed_entry]
    target_features = extract_features(target_audio)

    def evaluate_params(p):
        adjusted, audio = render_with_matched_level(p, seconds, lib, target.rms_db, target.peak_db)
        loss, parts = target.compare(audio)
        if int(round(adjusted.get("pitchModShape", 0.0))) != 2:
            return loss, parts, adjusted, audio

        # Random pitch modulation produces a different realization on every hit.
        # Score the statistic over several fixed noise-seed offsets instead of overfitting one sequence.
        losses = [loss]
        all_parts = [parts]
        for realization in (1, 2):
            other = render_voice(adjusted, seconds, lib, realization=realization)
            other_loss, other_parts = target.compare(other)
            losses.append(other_loss)
            all_parts.append(other_parts)
        mean_parts = {k: float(np.mean([row[k] for row in all_parts])) for k in parts}
        robust_loss = float(np.mean(losses) + 0.2 * np.std(losses))
        return robust_loss, mean_parts, adjusted, audio

    def evaluate_with_base(x, base):
        return evaluate_params(decode_vector(x, base))[0]

    def run_cma(x0, base, starting_loss, iterations, sigma, seed):
        opts = {
            "bounds": [[0.0] * len(FIT_ORDER), [1.0] * len(FIT_ORDER)],
            "maxiter": int(iterations), "popsize": 8, "seed": int(seed),
            "verbose": -9, "tolfun": 1e-5, "tolx": 1e-4,
        }
        es = cma.CMAEvolutionStrategy(x0, sigma, opts)
        best_x = np.array(x0, dtype=np.float64)
        best_loss = float(starting_loss)
        while not es.stop():
            xs = es.ask()
            xs_eval = [np.clip(np.asarray(x, dtype=np.float64), 0.0, 1.0) for x in xs]
            losses = []
            for x in xs_eval:
                loss = evaluate_with_base(x, base)
                losses.append(loss)
                if loss < best_loss:
                    best_loss = float(loss)
                    best_x = np.array(x, dtype=np.float64)
            es.tell(xs_eval, losses)
        return best_x, best_loss, int(es.result.evaluations), str(es.stop())

    def coordinate_refine(x0, starting_loss, base, rounds=3):
        current = np.array(x0, dtype=np.float64)
        current_loss = float(starting_loss)
        step = 0.06
        evaluations = 0
        for _ in range(int(rounds)):
            improved = False
            for dim in range(len(current)):
                for sign in (1.0, -1.0):
                    trial = np.array(current, dtype=np.float64)
                    trial[dim] = np.clip(trial[dim] + sign * step, 0.0, 1.0)
                    if abs(trial[dim] - current[dim]) < 1e-12:
                        continue
                    loss = evaluate_with_base(trial, base)
                    evaluations += 1
                    if loss < current_loss:
                        current = trial
                        current_loss = float(loss)
                        improved = True
            if not improved:
                step *= 0.5
        return current, current_loss, evaluations

    starts = []
    initial_loss = None
    left = float(np.mean(target.audio[0] * target.audio[0]))
    right = float(np.mean(target.audio[1] * target.audio[1]))
    power_ratio = max(-1.0, min(1.0, (right - left) / (right + left + 1e-12)))
    target_pan = float(max(-0.9, min(0.9, math.asin(power_ratio) / (0.5 * math.pi))))
    for seed_index, candidate_seed in enumerate(seed_entries):
        base = dict(candidate_seed["params"])
        # Pan and the noise stereo switch are globally measurable imaging choices;
        # fix them directly so spectral optimization cannot misuse them as lossy width controls.
        base["pan"] = target_pan
        base["noiseStereo"] = 1.0 if stereo_width(target.audio) > 0.05 else 0.0
        guided = guided_initial_params(target, target_features, base)
        best_candidate_start = None
        for start_params in (base, guided):
            start_base = dict(base)
            for discrete in ("pitchModShape", "noiseEnvShape"):
                start_base[discrete] = start_params[discrete]
            x = encode_params(start_params)
            loss = evaluate_with_base(x, start_base)
            if initial_loss is None or loss < initial_loss:
                initial_loss = float(loss)
            if best_candidate_start is None or loss < best_candidate_start[1]:
                best_candidate_start = (x, loss, start_base)
        starts.append((best_candidate_start[0], best_candidate_start[1], best_candidate_start[2], candidate_seed, seed_index))

    short_iter = max(4, int(maxiter) // 10)
    total_evaluations = 0
    stops = []
    tournament = []
    for x0, start_loss, base, candidate_seed, seed_index in starts:
        best_x, best_loss, evaluations, stop = run_cma(
            x0, base, start_loss, short_iter, 0.18, cma_seed + seed_index * 17
        )
        total_evaluations += evaluations
        stops.append(stop)
        tournament.append((best_loss, best_x, base, candidate_seed, seed_index))

    tournament_loss, x0, base, seed_entry, winning_seed_index = min(tournament, key=lambda row: row[0])
    refine_iter = max(1, int(maxiter) - short_iter * len(starts))
    best_x, best_loss, evaluations, stop = run_cma(
        x0, base, tournament_loss, refine_iter, 0.12, cma_seed + 1000
    )
    total_evaluations += evaluations
    stops.append(stop)

    best_x, best_loss, coordinate_evaluations = coordinate_refine(best_x, best_loss, base)
    total_evaluations += coordinate_evaluations

    final_params = decode_vector(best_x, base)
    final_loss, parts, final_params, final_audio = evaluate_params(final_params)
    return {
        "params": final_params, "initial_loss": float(initial_loss), "final_loss": float(final_loss),
        "parts": parts, "target_audio": target_audio, "final_audio": final_audio,
        "evaluations": int(total_evaluations), "stop": " | ".join(stops[-2:]), "seed_entry": seed_entry,
    }


def previous_fit_entries(report_path):
    """Load fitted presets keyed by normalized target path for warm-start refinement."""
    data = json.loads(Path(report_path).read_text(encoding="utf-8"))
    entries = {}
    for row in data.get("entries", []):
        if "error" in row or not row.get("preset"):
            continue
        try:
            params = read_vstpreset_params(row["preset"])
            if len(params) < 23:
                continue
            key = str(Path(row["target"]).resolve()).lower()
            entries[key] = {
                "path": row["preset"], "name": Path(row["preset"]).stem,
                "category": "previous_fit", "params": params, "seed_distance": 0.0,
            }
        except Exception as e:
            print(f"previous fit skipped {row.get('preset')}: {e}", file=sys.stderr)
    return entries


def fit_worker(task):
    try:
        lib = load_bridge()
        result = fit_one(task["target_path"], task["seed_entry"], lib,
                         maxiter=task["maxiter"], cma_seed=task["cma_seed"])
        selected_seed = result.get("seed_entry", task["seed_entry"])
        row = save_outputs(result, task["target_path"], task["target_root"], selected_seed,
                           task["outdir"], save_previews=task["save_previews"])
        row["seed_distance"] = selected_seed.get("seed_distance", task.get("seed_distance", 0.0))
        row["index"] = task["index"]
        return row
    except Exception as e:
        return {"target": str(task["target_path"]), "index": task["index"], "error": f"{type(e).__name__}: {e}"}


def relative_target_path(path, root):
    try:
        return Path(path).relative_to(root)
    except ValueError:
        return Path(path).name


def save_outputs(result, target_path, target_root, seed_entry, outdir, save_previews=False):
    outdir = Path(outdir)
    rel = relative_target_path(target_path, target_root)
    slug = safe_name(rel)
    renders = outdir / "renders"
    if save_previews:
        write_audio(renders / f"{slug}-target.wav", result["target_audio"])
        write_audio(renders / f"{slug}-fit.wav", result["final_audio"])
    rel_parts = Path(rel).parts
    preset_rel = Path(*rel_parts[1:]) if len(rel_parts) > 2 else Path(rel)
    preset_path = outdir / "presets" / preset_rel.with_suffix(".vstpreset")
    write_vstpreset(str(preset_path), state_xml(result["params"]).encode("utf-8"))
    return {
        "target": str(target_path), "relative_target": str(rel), "preset": str(preset_path),
        "target_preview": str(renders / f"{slug}-target.wav") if save_previews else None,
        "fit_preview": str(renders / f"{slug}-fit.wav") if save_previews else None,
        "seed_preset": seed_entry["path"], "seed_name": seed_entry["name"],
        "inherited_velocity": {k: float(seed_entry["params"][k]) for k in ("velOsc", "velNoise", "velMod")},
        "initial_loss": result["initial_loss"], "final_loss": result["final_loss"],
        "improvement": result["initial_loss"] - result["final_loss"], "parts": result["parts"],
        "evaluations": result["evaluations"], "stop": result["stop"], "params": result["params"],
    }


def self_test(lib):
    base = {
        "oscWave": 0.35, "oscFreq": 120.0, "pitchModShape": 0.0, "pitchModAmt": 18.0,
        "pitchModRate": 400.0, "oscAttack": 2.0, "oscDecay": 300.0, "noiseFiltMode": 0.4,
        "noiseFiltFreq": 5000.0, "noiseQ": 0.9, "noiseEnvShape": 0.0, "noiseAttack": 0.0,
        "noiseDecay": 220.0, "noiseStereo": 0.0, "mix": 0.45, "eqFreq": 900.0,
        "eqGain": 1.0, "distort": 0.2, "level": 0.0, "pan": 0.0,
        "velOsc": 0.2, "velNoise": 0.3, "velMod": 0.0,
    }
    x = encode_params(base)
    decoded = decode_vector(x, base)
    err = max(abs(decoded[k] - base[k]) / max(1.0, abs(base[k])) for k in FIT_ORDER)
    assert err < 0.03, f"encode/decode error {err}"
    audio = render_voice(base, 0.3, lib)
    assert audio.shape == (2, int(0.3 * SR))
    assert np.all(np.isfinite(audio)) and float(np.max(np.abs(audio))) > 0.02
    target = TargetLoss(audio, SR)
    loss, parts = target.compare(audio)
    assert math.isfinite(loss) and loss < 1e-5, (loss, parts)
    stereo_test = np.stack([audio[0], np.roll(audio[1], 17) * 0.7])
    stereo_target = TargetLoss(stereo_test, SR)
    stereo_loss, stereo_parts = stereo_target.compare(stereo_test)
    assert math.isfinite(stereo_loss) and stereo_loss < 1e-5, (stereo_loss, stereo_parts)
    vec = feature_vector(extract_features(audio))
    assert len(vec) == len(FEATURE_WEIGHTS) and np.all(np.isfinite(vec))
    print("fit_wavs self-test passed")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("targets", nargs="*", help="optional WAV files; otherwise stratified scan of --target-root")
    ap.add_argument("--target-root", default=str(DEFAULT_TARGET_ROOT))
    ap.add_argument("--out", default=str(DEFAULT_OUT))
    ap.add_argument("--count", type=int, default=24, help="stratified prototype count; 0 means all")
    ap.add_argument("--maxiter", type=int, default=60)
    ap.add_argument("--seed", type=int, default=7, help="target-selection seed")
    ap.add_argument("--cma-seed", type=int, help="optimizer random seed; defaults to --seed")
    ap.add_argument("--workers", type=int, default=min(8, os.cpu_count() or 1), help="parallel target workers")
    ap.add_argument("--seed-candidates", type=int, default=4, help="nearest factory seeds competitively evaluated per target")
    ap.add_argument("--start-report", help="previous fit_report.json; use its presets as warm-start seeds")
    ap.add_argument("--refresh-cache", action="store_true")
    ap.add_argument("--save-previews", action="store_true", help="write diagnostic target/fit WAV pairs; off by default")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    lib = load_bridge()
    if args.self_test:
        self_test(lib)
        return 0

    outdir = Path(args.out)
    outdir.mkdir(parents=True, exist_ok=True)
    print("building/loading factory seed cache")
    entries = build_factory_cache(lib, cache_path=outdir / "factory_cache.json", force=args.refresh_cache)
    if not entries:
        raise RuntimeError("no factory presets could be loaded")
    print(f"{len(entries)} factory seeds available")
    warm_entries = previous_fit_entries(args.start_report) if args.start_report else {}
    if args.start_report:
        print(f"{len(warm_entries)} previous-fit warm starts loaded")

    targets = [Path(x) for x in args.targets] if args.targets else choose_targets(args.target_root, args.count, seed=args.seed)
    if not targets:
        raise RuntimeError("no target WAVs found")
    print(f"fitting {len(targets)} target(s)")

    tasks = []
    for i, target_path in enumerate(targets):
        try:
            target_audio = load_target(target_path)
            target_features = extract_features(target_audio)
            ranked = rank_seeds(target_features, entries)[:max(1, args.seed_candidates)]
            seed_candidates = []
            warm = warm_entries.get(str(target_path.resolve()).lower())
            if warm is not None:
                seed_candidates.append(warm)
            for seed_idx, seed_distance in ranked:
                candidate = dict(entries[seed_idx])
                candidate["seed_distance"] = seed_distance
                seed_candidates.append(candidate)
            seed_entry = seed_candidates[0]
            print(f"{i + 1}/{len(targets)} {target_path.name}: seed {seed_entry['path']} distance {seed_entry['seed_distance']:.2f}")
            tasks.append({
                "index": i, "target_path": target_path, "target_root": args.target_root,
                "seed_entry": seed_candidates, "seed_distance": seed_entry["seed_distance"], "outdir": outdir,
                "maxiter": args.maxiter,
                "cma_seed": (zlib.crc32(str(target_path).lower().encode("utf-8")) + (args.cma_seed if args.cma_seed is not None else args.seed)) % (2 ** 31),
                "save_previews": args.save_previews,
            })
        except Exception as e:
            tasks.append({"index": i, "target_path": target_path, "prepare_error": f"{type(e).__name__}: {e}"})

    report = []
    start = time.time()
    workers = max(1, min(args.workers, len(tasks)))
    if workers == 1:
        rows = [fit_worker(t) for t in tasks if "prepare_error" not in t]
        rows.extend({"target": str(t["target_path"]), "index": t["index"], "error": t["prepare_error"]}
                    for t in tasks if "prepare_error" in t)
    else:
        rows = [{"target": str(t["target_path"]), "index": t["index"], "error": t["prepare_error"]}
                for t in tasks if "prepare_error" in t]
        with ProcessPoolExecutor(max_workers=workers) as pool:
            futures = [pool.submit(fit_worker, t) for t in tasks if "prepare_error" not in t]
            for future in as_completed(futures):
                rows.append(future.result())
    rows.sort(key=lambda r: r.get("index", 0))
    for row in rows:
        if "error" in row:
            print(f"  ERROR {Path(row['target']).name}: {row['error']}")
        else:
            print(f"  {Path(row['target']).name}: loss {row['initial_loss']:.3f} -> {row['final_loss']:.3f} evals {row['evaluations']}")
    report = rows

    report_path = outdir / "fit_report.json"
    report_path.write_text(json.dumps({
        "version": 1, "target_root": args.target_root, "reference_note": NOTE, "reference_velocity": 127,
        "snapping": "excluded/disabled", "entries": report, "elapsed_seconds": time.time() - start,
    }, indent=2), encoding="utf-8")
    errors = sum(1 for r in report if "error" in r)
    print(f"wrote {report_path}; errors={errors}; elapsed={time.time() - start:.1f}s")
    return 1 if errors == len(report) else 0


if __name__ == "__main__":
    sys.exit(main())
