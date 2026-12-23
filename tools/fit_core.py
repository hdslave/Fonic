"""Core audio, feature, loss, and parameter-transform helpers for inverse fitting."""
import ctypes
import math
import re
from pathlib import Path

import librosa
import numpy as np
import scipy.ndimage
import scipy.signal
import soundfile as sf

ROOT = Path(__file__).resolve().parents[1]
BRIDGE_DLL = ROOT / "tools" / "voice_bridge_build" / "Release" / "fonic_voice_bridge.dll"
SR = 44100
MAX_SECONDS = 2.0
NOTE = 60
VELOCITY = 1.0

PARAM_ORDER = [
    "oscWave", "oscFreq", "pitchModShape", "pitchModAmt", "pitchModRate", "oscAttack", "oscDecay",
    "noiseFiltMode", "noiseFiltFreq", "noiseQ", "noiseEnvShape", "noiseAttack", "noiseDecay", "noiseStereo",
    "mix", "eqFreq", "eqGain", "distort", "level", "pan", "velOsc", "velNoise", "velMod",
]
FIT_ORDER = [
    "oscWave", "oscFreq", "pitchModAmt", "pitchModRate", "oscAttack", "oscDecay",
    "noiseFiltMode", "noiseFiltFreq", "noiseQ", "noiseAttack", "noiseDecay",
    "mix", "eqFreq", "eqGain", "distort",
]
FEATURE_NAMES = [
    "log_duration", "log_attack", "log_decay20", "log_decay40", "burst_count", "log_crest",
    "log_centroid", "band0_120", "band120_500", "band500_2k", "band2k_6k", "band6k_up",
    "log_low_peak", "low_strength", "log_side_ratio", "bright_evolution",
]
FEATURE_WEIGHTS = np.array([1.0, 0.5, 1.0, 1.0, 0.5, 0.5, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 0.7, 0.3, 0.5, 0.5])


def clamp(x, lo, hi):
    return max(lo, min(hi, x))


def log1p_ms(x):
    return math.log1p(max(0.0, x))


def load_bridge(path=BRIDGE_DLL):
    if not Path(path).exists():
        raise FileNotFoundError(f"voice bridge not built: {path}")
    lib = ctypes.CDLL(str(Path(path).resolve()))
    lib.fonic_render.argtypes = [
        ctypes.POINTER(ctypes.c_float), ctypes.c_int, ctypes.c_int, ctypes.c_float,
        ctypes.c_double, ctypes.POINTER(ctypes.c_float),
    ]
    lib.fonic_render.restype = None
    lib.fonic_render_seeded.argtypes = [
        ctypes.POINTER(ctypes.c_float), ctypes.c_int, ctypes.c_int, ctypes.c_float,
        ctypes.c_double, ctypes.POINTER(ctypes.c_float),
        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
    ]
    lib.fonic_render_seeded.restype = None
    return lib


def params_to_array(p):
    return np.array([float(p[k]) for k in PARAM_ORDER], dtype=np.float32)


def render_voice(p, seconds, lib, sample_rate=SR, velocity=VELOCITY, warmup=0.1, realization=0):
    n = max(1, int(round(seconds * sample_rate)))
    warm = int(round(warmup * sample_rate))
    values = params_to_array(p)
    out = np.zeros(n * 2, dtype=np.float32)
    args = (
        values.ctypes.data_as(ctypes.POINTER(ctypes.c_float)),
        n, warm, ctypes.c_float(velocity), ctypes.c_double(sample_rate),
        out.ctypes.data_as(ctypes.POINTER(ctypes.c_float)),
    )
    if realization:
        step = 0x9E3779B9 * int(realization)
        lib.fonic_render_seeded(
            *args, ctypes.c_uint32((22222 + step) & 0xffffffff),
            ctypes.c_uint32((0x6D2B79F5 + step * 2) & 0xffffffff),
            ctypes.c_uint32((0x12345678 + step * 3) & 0xffffffff),
        )
    else:
        lib.fonic_render(*args)
    audio = out.reshape(2, n)
    if not np.all(np.isfinite(audio)):
        return np.zeros((2, n), dtype=np.float32)
    return audio


def as_stereo_rows(audio):
    x = np.asarray(audio, dtype=np.float32)
    if x.ndim == 1:
        x = np.stack([x, x])
    elif x.shape[0] != 2 and x.shape[1] == 2:
        x = x.T
    elif x.shape[0] != 2:
        x = np.mean(x, axis=0, keepdims=True)
        x = np.repeat(x, 2, axis=0)
    return np.nan_to_num(x, nan=0.0, posinf=0.0, neginf=0.0)


def load_target(path, sample_rate=SR, max_seconds=MAX_SECONDS):
    data, sr = sf.read(str(path), always_2d=True)
    x = as_stereo_rows(data.T)
    if sr != sample_rate:
        gcd = math.gcd(sr, sample_rate)
        x = scipy.signal.resample_poly(x, sample_rate // gcd, sr // gcd, axis=1)
    mono = np.mean(x, axis=0)
    if len(mono) < 16 or float(np.max(np.abs(mono))) < 1e-6:
        raise ValueError("target is silent or too short")
    env = np.convolve(np.abs(mono), np.ones(16, dtype=np.float32) / 16.0, mode="same")
    peak = float(np.max(env))
    threshold = max(peak * 0.02, 1e-5)
    hits = np.flatnonzero(env >= threshold)
    if not len(hits):
        raise ValueError("target onset not found")
    onset = max(0, int(hits[0]) - int(0.002 * sample_rate))
    active_hits = np.flatnonzero(env >= threshold)
    active_end = int(active_hits[-1]) if len(active_hits) else len(mono)
    wanted = onset + max(int(0.3 * sample_rate), min(int(max_seconds * sample_rate), active_end - onset + int(0.08 * sample_rate)))
    end = min(len(mono), wanted, onset + int(max_seconds * sample_rate))
    return x[:, onset:end].copy()


def smooth_env(mono, sample_rate=SR):
    if len(mono) < 32:
        return np.abs(mono)
    width = max(3, int(0.001 * sample_rate))
    power = scipy.ndimage.uniform_filter1d(np.asarray(mono, dtype=np.float32) ** 2, width, mode="nearest")
    return np.sqrt(np.maximum(power, 0.0))


def envelope_points(mono, sample_rate=SR, count=160):
    env = smooth_env(mono, sample_rate)
    scale = max(float(np.max(env)), 1e-8)
    xs = np.linspace(0, len(env) - 1, min(count, len(env)))
    return np.interp(xs, np.arange(len(env)), env).astype(np.float32) / scale


def extract_features(audio, sample_rate=SR):
    x = as_stereo_rows(audio)
    mono = np.mean(x, axis=0)
    n = len(mono)
    duration_ms = 1000.0 * n / sample_rate
    peak = float(np.max(np.abs(mono))) + 1e-12
    rms = float(np.sqrt(np.mean(mono * mono))) + 1e-12
    env = smooth_env(mono, sample_rate)
    env_peak = float(np.max(env)) + 1e-12
    peak_idx = int(np.argmax(env))
    attack_ms = 1000.0 * peak_idx / sample_rate
    rise_ms = attack_ms
    if peak_idx > 0:
        before = env[:peak_idx + 1]
        lo = np.flatnonzero(before >= env_peak * 0.1)
        hi = np.flatnonzero(before >= env_peak * 0.9)
        if len(lo) and len(hi):
            rise_ms = max(0.0, 1000.0 * (int(hi[0]) - int(lo[0])) / sample_rate)

    def decay_time(ratio):
        below = np.flatnonzero(env[peak_idx:] <= env_peak * ratio)
        return float(1000.0 * below[0] / sample_rate) if len(below) else duration_ms

    decay20 = decay_time(0.1)
    decay40 = decay_time(0.01)
    active = np.flatnonzero(env >= env_peak * 0.02)
    active_duration_ms = duration_ms if not len(active) else max(1.0, 1000.0 * (int(active[-1]) + 1) / sample_rate)
    peaks, _ = scipy.signal.find_peaks(env, distance=max(1, int(0.02 * sample_rate)), prominence=env_peak * 0.08)
    nperseg = min(len(mono), 4096)
    freqs, power = scipy.signal.welch(mono, sample_rate, nperseg=nperseg)
    total = float(np.sum(power)) + 1e-18
    bands = []
    for lo, hi in [(0, 120), (120, 500), (500, 2000), (2000, 6000), (6000, 20000)]:
        mask = (freqs >= lo) & (freqs < hi)
        bands.append(float(np.sum(power[mask]) / total))
    centroid = float(np.sum(freqs * power) / total)

    mask = (freqs >= 30.0) & (freqs <= 700.0)
    if np.any(mask):
        band = power[mask]
        bf = freqs[mask]
        bi = int(np.argmax(band))
        low_peak = float(bf[bi])
        low_strength = float(max(0.0, 10.0 * math.log10(float(band[bi]) / (float(np.median(band)) + 1e-18) + 1e-9)))
    else:
        low_peak = low_strength = 0.0

    side_ratio = stereo_width(x)
    half = max(1, len(mono) // 2)

    def local_centroid(seg):
        if len(seg) < 64:
            return centroid
        nf, pw = scipy.signal.welch(seg, sample_rate, nperseg=min(len(seg), 1024))
        return float(np.sum(nf * pw) / (np.sum(pw) + 1e-18))

    c1 = local_centroid(mono[:half])
    c2 = local_centroid(mono[half:])
    return {
        "log_duration": log1p_ms(active_duration_ms), "log_attack": log1p_ms(attack_ms),
        "log_decay20": log1p_ms(decay20), "log_decay40": log1p_ms(decay40),
        "burst_count": float(min(len(peaks), 20)), "log_crest": math.log(max(peak / rms, 1e-6)),
        "log_centroid": math.log(max(centroid, 1.0)), "band0_120": bands[0], "band120_500": bands[1],
        "band500_2k": bands[2], "band2k_6k": bands[3], "band6k_up": bands[4],
        "log_low_peak": math.log(max(low_peak, 1.0)), "low_strength": min(low_strength, 45.0),
        "log_side_ratio": math.log1p(side_ratio * 10.0), "bright_evolution": float(clamp((c2 + 1.0) / (c1 + 1.0), 0.1, 4.0)),
        "duration_ms": duration_ms, "attack_ms": attack_ms, "attack_rise_ms": rise_ms, "decay20_ms": decay20, "decay40_ms": decay40,
    }


def feature_vector(features):
    return np.array([float(features[k]) for k in FEATURE_NAMES], dtype=np.float64)


def read_vstpreset_params(path):
    b = Path(path).read_bytes()
    pairs = re.findall(rb'<PARAM\s+id="([^"]+)"\s+value="([^"]+)"\s*/?>', b)
    return {k.decode("ascii"): float(v.decode("ascii")) for k, v in pairs}


def mel_log(audio, n_fft, hop, sample_rate=SR, n_mels=64):
    x = as_stereo_rows(audio)
    scale = max(float(np.max(np.abs(x))), 1e-8)
    power = None
    for ch in x:
        s = librosa.feature.melspectrogram(y=ch / scale, sr=sample_rate, n_fft=n_fft, hop_length=hop, power=2.0, n_mels=n_mels)
        power = s if power is None else power + s
    power = power * 0.5
    return librosa.power_to_db(power, ref=1.0, amin=1e-10, top_db=90.0).astype(np.float32)


def linear_low_log(audio, sample_rate=SR):
    x = as_stereo_rows(audio)
    scale = max(float(np.max(np.abs(x))), 1e-8)
    power = None
    freqs = None
    for ch in x:
        nperseg = min(2048, len(ch))
        noverlap = min((3 * nperseg) // 4, nperseg - 1)
        freqs, _, z = scipy.signal.stft(ch / scale, fs=sample_rate, window="hann", nperseg=nperseg, noverlap=noverlap, padded=True, boundary=None)
        p = np.abs(z) ** 2
        power = p if power is None else power + p
    mag = np.sqrt(power * 0.5) + 1e-6
    rows = (freqs >= 20.0) & (freqs <= 2500.0)
    return (20.0 * np.log10(mag[rows, :])).astype(np.float32)


def envelope_points_stereo(audio, sample_rate=SR, count=160):
    x = as_stereo_rows(audio)
    power = sum(smooth_env(ch, sample_rate).astype(np.float64) ** 2 for ch in x) * 0.5
    env = np.sqrt(np.maximum(power, 0.0))
    scale = max(float(np.max(env)), 1e-8)
    xs = np.linspace(0, len(env) - 1, min(count, len(env)))
    return np.interp(xs, np.arange(len(env)), env).astype(np.float32) / scale



def stereo_width(audio):
    x = as_stereo_rows(audio)
    left_power = float(np.mean(x[0] * x[0]))
    right_power = float(np.mean(x[1] * x[1]))
    den = math.sqrt(left_power * right_power)
    if den <= 1e-12:
        return 0.0
    corr = float(np.mean(x[0] * x[1]) / (den + 1e-12))
    return float(max(0.0, min(1.0, 1.0 - max(0.0, corr))))

def stereo_rms_db(audio):
    x = as_stereo_rows(audio)
    rms = float(np.sqrt(np.mean(x[0] * x[0] + x[1] * x[1]) * 0.5))
    return 20.0 * math.log10(rms + 1e-9)


def spectrum_stats(mono, sample_rate=SR):
    nperseg = min(len(mono), 4096)
    freqs, power = scipy.signal.welch(mono, sample_rate, nperseg=nperseg)
    total = float(np.sum(power)) + 1e-18
    bands = []
    for lo, hi in [(0, 120), (120, 500), (500, 2000), (2000, 6000), (6000, 20000)]:
        mask = (freqs >= lo) & (freqs < hi)
        bands.append(float(np.sum(power[mask]) / total))
    centroid = float(np.sum(freqs * power) / total)
    mask = (freqs >= 30.0) & (freqs <= 700.0)
    if np.any(mask):
        band = power[mask]
        bf = freqs[mask]
        bi = int(np.argmax(band))
        low_peak = float(bf[bi])
        low_strength = float(max(0.0, 10.0 * math.log10(float(band[bi]) / (float(np.median(band)) + 1e-18) + 1e-9)))
    else:
        low_peak = low_strength = 0.0
    return {"centroid": centroid, "bands": np.array(bands, dtype=np.float32),
            "low_peak": low_peak, "low_strength": low_strength}


def spectral_peak_track(mono, sample_rate=SR):
    # Dominant low-frequency spectral peak, intended as a cheap drum-pitch trajectory.
    frame_len, nfft, hop = 2048, 4096, 512
    x = np.asarray(mono, dtype=np.float32)
    if len(x) < frame_len:
        x = np.pad(x, (0, frame_len - len(x)))
    count = max(1, 1 + (len(x) - frame_len) // hop)
    offsets = np.arange(count)[:, None] * hop + np.arange(frame_len)[None, :]
    frames = x[offsets] * np.hanning(frame_len).astype(np.float32)
    mag = np.abs(np.fft.rfft(frames, nfft, axis=1))
    freqs = np.fft.rfftfreq(nfft, 1.0 / sample_rate)
    selected = (freqs >= 25.0) & (freqs <= 1500.0)
    ff = freqs[selected]
    mag = mag[:, selected]
    rows = np.arange(count)
    peak_index = np.argmax(mag, axis=1)
    freq = ff[peak_index].copy()
    valid = (peak_index > 0) & (peak_index < mag.shape[1] - 1)
    if np.any(valid):
        rr = rows[valid]
        jj = peak_index[valid]
        lm = np.log(mag + 1e-12)
        a, b, c = lm[rr, jj - 1], lm[rr, jj], lm[rr, jj + 1]
        den = a - 2.0 * b + c
        dj = np.zeros_like(den)
        nonzero = np.abs(den) > 1e-9
        dj[nonzero] = np.clip(0.5 * (a[nonzero] - c[nonzero]) / den[nonzero], -1.0, 1.0)
        freq[valid] = ff[jj] + dj * (ff[1] - ff[0])
    peak = mag[rows, peak_index]
    strength = peak / (np.median(mag, axis=1) + 1e-12)
    tonal = np.clip((np.log10(strength + 1e-12) - 1.0) / 1.5, 0.0, 1.0)
    rms = np.sqrt(np.mean(frames * frames, axis=1))
    audible = np.clip(rms / (0.03 * max(float(np.max(rms)), 1e-9)), 0.0, 1.0)
    confidence = tonal * audible
    return (freq.astype(np.float32), confidence.astype(np.float32),
            tonal.astype(np.float32), rms.astype(np.float32))


def pitch_track_distance(target, candidate):
    tf, tc = target[:2]
    cf, cc = candidate[:2]
    n = min(len(tf), len(cf))
    if n == 0:
        return 0.0
    target_tone = tc[:n]
    cand_tone = cc[:n]
    ratio_err = np.abs(np.log2((cf[:n] + 1e-6) / (tf[:n] + 1e-6))) / 2.0
    ratio_err = np.clip(ratio_err, 0.0, 1.0)
    overlap = np.minimum(target_tone, cand_tone)
    presence_err = np.abs(target_tone - cand_tone)
    frame_err = overlap * ratio_err + presence_err
    tone_w = np.maximum(target_tone, cand_tone)

    def weighted(mask):
        w = tone_w[mask]
        return float(np.sum(w * frame_err[mask]) / (np.sum(w) + 1e-9)) if np.sum(w) > 1e-8 else None

    overall = weighted(np.ones(n, dtype=bool)) or 0.0
    # Percussion pitch is most salient around the strike; an incorrect slow sweep
    # can otherwise hide inside a long correct tail.
    times = np.arange(n, dtype=np.float32) * 512.0 / SR
    early = weighted(times < 0.15)
    return overall if early is None else 0.65 * early + 0.35 * overall


def mel_band_trajectories(spec):
    # Collapse the fast mel spectrogram into broad time-varying frequency regions.
    # This catches energy moving too slowly or lingering in the wrong band, which
    # pointwise smoothed spectral error can understate.
    edges = (0, 12, 24, 40, spec.shape[0])
    rows = []
    for lo, hi in zip(edges[:-1], edges[1:]):
        rows.append(np.mean(spec[lo:hi, :], axis=0))
    return np.stack(rows).astype(np.float32)


def smooth_spec_db(spec):
    # Noise is a stochastic texture: compare its spectral envelope, not frame-random detail.
    return scipy.ndimage.uniform_filter(spec, size=(3, 2), mode="nearest")


class TargetLoss:
    def __init__(self, audio, sample_rate=SR):
        self.audio = as_stereo_rows(audio)
        self.sample_rate = sample_rate
        self.mono = np.mean(self.audio, axis=0)
        self.n = len(self.mono)
        self.env = envelope_points_stereo(self.audio, sample_rate)
        self.short_len = min(len(self.mono), int(0.1 * sample_rate))
        self.transient_env = envelope_points_stereo(self.audio[:, :self.short_len], sample_rate, count=80)
        self.mel_fast = smooth_spec_db(mel_log(self.audio, 512, 128, sample_rate))
        self.mel_mid = smooth_spec_db(mel_log(self.audio, 2048, 256, sample_rate))
        self.band_motion = mel_band_trajectories(self.mel_fast)
        self.low = smooth_spec_db(linear_low_log(self.audio, sample_rate))
        self.spec = spectrum_stats(self.mono, sample_rate)
        self.pitch = spectral_peak_track(self.mono, sample_rate)
        self.rms_db = stereo_rms_db(self.audio)
        self.peak_db = 20.0 * math.log10(float(np.max(np.abs(self.audio))) + 1e-9)
        side = (self.audio[0] - self.audio[1]) * 0.5
        self.side_ratio = stereo_width(self.audio)
        left_power = float(np.mean(self.audio[0] * self.audio[0]))
        right_power = float(np.mean(self.audio[1] * self.audio[1]))
        self.pan_ratio = float((right_power - left_power) / (right_power + left_power + 1e-12))

    def compare(self, audio):
        cand = as_stereo_rows(audio)
        if cand.shape[1] != self.n:
            raise ValueError(f"render length mismatch: {cand.shape[1]} vs {self.n}")
        mono = np.mean(cand, axis=0)
        peak = float(np.max(np.abs(cand)))
        if peak < 1e-6 or not np.all(np.isfinite(cand)):
            return 100.0, {"silent": 1.0}

        def scaled_db_distance(a, b):
            return float(np.sqrt(np.mean(((a - b) / 6.0) ** 2)))

        cand_mel_fast = smooth_spec_db(mel_log(cand, 512, 128, self.sample_rate))
        mel_fast = scaled_db_distance(self.mel_fast, cand_mel_fast)
        mel_mid = scaled_db_distance(self.mel_mid, smooth_spec_db(mel_log(cand, 2048, 256, self.sample_rate)))
        band_motion = scaled_db_distance(self.band_motion, mel_band_trajectories(cand_mel_fast))
        low = scaled_db_distance(self.low, smooth_spec_db(linear_low_log(cand, self.sample_rate)))
        env_now = envelope_points_stereo(cand, self.sample_rate)
        env_err = float(np.sqrt(np.mean((self.env - env_now) ** 2)))
        trans_now = envelope_points_stereo(cand[:, :self.short_len], self.sample_rate, count=80)
        transient_err = float(np.sqrt(np.mean((self.transient_env - trans_now) ** 2)))
        rms_db = stereo_rms_db(cand)
        loud_err = abs(self.rms_db - rms_db) / 12.0
        stereo_err = abs(self.side_ratio - stereo_width(cand))
        left_power = float(np.mean(cand[0] * cand[0]))
        right_power = float(np.mean(cand[1] * cand[1]))
        pan_ratio = float((right_power - left_power) / (right_power + left_power + 1e-12))
        pan_err = abs(self.pan_ratio - pan_ratio)
        cand_spec = spectrum_stats(mono, self.sample_rate)
        centroid_err = min(abs(math.log((cand_spec["centroid"] + 1.0) / (self.spec["centroid"] + 1.0), 2.0)) / 2.0, 1.0)
        band_db = 10.0 * np.log10((cand_spec["bands"] + 1e-4) / (self.spec["bands"] + 1e-4))
        band_err = float(np.sqrt(np.mean((band_db / 18.0) ** 2)))
        low_conf = min(1.0, self.spec["low_strength"] / 30.0)
        low_peak_err = 0.0
        if self.spec["low_peak"] > 0.0 and cand_spec["low_peak"] > 0.0:
            low_peak_err = low_conf * min(abs(math.log(cand_spec["low_peak"] / self.spec["low_peak"], 2.0)) / 2.0, 1.0)
        pitch_err = pitch_track_distance(self.pitch, spectral_peak_track(mono, self.sample_rate))
        parts = {
            "mel_fast": mel_fast, "mel_mid": mel_mid, "low_spectrum": low,
            "envelope": env_err, "transient": transient_err, "loudness": loud_err, "stereo": stereo_err, "pan": pan_err,
            "centroid": centroid_err, "bands": band_err, "low_peak": low_peak_err, "pitch": pitch_err,
            "band_motion": band_motion,
        }
        total = (1.2 * mel_fast + 1.0 * mel_mid + 0.8 * low + 1.0 * band_motion + 2.0 * env_err
                 + 0.8 * transient_err + 0.15 * loud_err + 0.30 * stereo_err + 0.30 * pan_err
                 + 0.5 * centroid_err + 0.8 * band_err + 0.4 * low_peak_err + 1.8 * pitch_err)
        return float(total), parts


def transform_def(name):
    return {
        "oscWave": (0.0, 2.0, "linear"), "oscFreq": (20.0, 20000.0, "log"),
        "pitchModAmt": (-96.0, 96.0, "linear"), "pitchModRate": (0.0, 20000.0, "cubic"),
        "oscAttack": (0.0, 10000.0, "cubic"), "oscDecay": (10.0, 10000.0, "log"),
        "noiseFiltMode": (0.0, 2.0, "linear"), "noiseFiltFreq": (20.0, 20000.0, "log"),
        "noiseQ": (0.1, 10000.0, "log"), "noiseAttack": (0.0, 10000.0, "cubic"),
        "noiseDecay": (6.6667, 10000.0, "log"), "mix": (0.0, 1.0, "linear"),
        "eqFreq": (20.0, 20000.0, "log"), "eqGain": (-40.0, 40.0, "linear"),
        "distort": (0.0, 1.0, "linear"), "level": (-60.0, 10.0, "linear"), "pan": (-1.0, 1.0, "linear"),
    }[name]


def effective_range(name, base):
    lo, hi, kind = transform_def(name)
    if name == "pitchModAmt":
        limit = 96.0 if int(round(base.get("pitchModShape", 0.0))) == 0 else 48.0
        lo, hi = -limit, limit
    if name == "pitchModRate" and int(round(base.get("pitchModShape", 0.0))) == 1:
        hi = 2000.0
    return lo, hi, kind


def decode_vector(x, base):
    p = dict(base)
    for name, xv in zip(FIT_ORDER, x):
        xv = clamp(float(xv), 0.0, 1.0)
        lo, hi, kind = effective_range(name, base)
        if kind == "linear":
            value = lo + (hi - lo) * xv
        elif kind == "log":
            value = math.exp(math.log(lo) + (math.log(hi) - math.log(lo)) * xv)
        else:
            value = lo + (hi - lo) * xv ** 3
        p[name] = float(value)
    return p


def encode_params(params):
    out = []
    for name in FIT_ORDER:
        lo, hi, kind = effective_range(name, params)
        v = clamp(float(params[name]), lo, hi)
        if kind == "linear":
            x = (v - lo) / (hi - lo)
        elif kind == "log":
            x = (math.log(max(v, lo)) - math.log(lo)) / (math.log(hi) - math.log(lo))
        else:
            x = (max(0.0, v - lo) / (hi - lo)) ** (1.0 / 3.0)
        out.append(clamp(float(x), 0.0, 1.0))
    return np.array(out, dtype=np.float64)


def write_audio(path, audio, sample_rate=SR):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    sf.write(str(path), as_stereo_rows(audio).T, sample_rate, subtype="PCM_16")


def safe_name(rel):
    text = "-".join(Path(rel).with_suffix("").parts)
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", text)[:140]
