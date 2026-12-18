#!/usr/bin/env python3
"""Offline A/B renderer for original Microtonic.dll and Minitonic.vst3.

This is a measurement tool, not a product dependency. It renders one .mtdrum patch
through both engines at 44.1 kHz and writes aligned WAVs plus objective metrics.
"""
import argparse
import ctypes
import math
import os
import sys
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
from convert_presets import parse_patch, map_params

ROOT = Path(__file__).resolve().parents[1]
MICROTONIC_DLL = Path(os.environ.get("MINITONIC_REFERENCE_DLL", r"C:\VSTs\Sonic Charge\Microtonic.dll"))
MINI_VST3 = ROOT / "Builds/VisualStudio2026/x64/Release/VST3/Minitonic.vst3/Contents/x86_64-win/Minitonic.vst3"

VstIntPtr = ctypes.c_int64
DISPATCH = ctypes.WINFUNCTYPE(VstIntPtr, ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32, VstIntPtr, ctypes.c_void_p, ctypes.c_float)
PROCESS = ctypes.WINFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(ctypes.POINTER(ctypes.c_float)), ctypes.POINTER(ctypes.POINTER(ctypes.c_float)), ctypes.c_int32)
SETPARAM = ctypes.WINFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int32, ctypes.c_float)
GETPARAM = ctypes.WINFUNCTYPE(ctypes.c_float, ctypes.c_void_p, ctypes.c_int32)
MASTER = ctypes.WINFUNCTYPE(VstIntPtr, ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32, VstIntPtr, ctypes.c_void_p, ctypes.c_float)


class AEffect(ctypes.Structure):
    _fields_ = [
        ("magic", ctypes.c_int32), ("dispatcher", DISPATCH), ("process", PROCESS),
        ("setParameter", SETPARAM), ("getParameter", GETPARAM),
        ("numPrograms", ctypes.c_int32), ("numParams", ctypes.c_int32),
        ("numInputs", ctypes.c_int32), ("numOutputs", ctypes.c_int32), ("flags", ctypes.c_int32),
        ("resvd1", VstIntPtr), ("resvd2", VstIntPtr), ("initialDelay", ctypes.c_int32),
        ("realQualities", ctypes.c_int32), ("offQualities", ctypes.c_int32), ("ioRatio", ctypes.c_float),
        ("object", ctypes.c_void_p), ("user", ctypes.c_void_p), ("uniqueID", ctypes.c_int32), ("version", ctypes.c_int32),
        ("processReplacing", PROCESS), ("processDoubleReplacing", ctypes.c_void_p), ("future", ctypes.c_char * 56),
    ]


class VstMidiEvent(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int32), ("byteSize", ctypes.c_int32), ("deltaFrames", ctypes.c_int32), ("flags", ctypes.c_int32),
        ("noteLength", ctypes.c_int32), ("noteOffset", ctypes.c_int32), ("midiData", ctypes.c_char * 4),
        ("detune", ctypes.c_char), ("noteOffVelocity", ctypes.c_char), ("reserved1", ctypes.c_char), ("reserved2", ctypes.c_char),
    ]


EventPtrs = ctypes.POINTER(VstMidiEvent) * 2


class VstEvents(ctypes.Structure):
    _fields_ = [("numEvents", ctypes.c_int32), ("reserved", VstIntPtr), ("events", EventPtrs)]


def clamp(x, lo=0.0, hi=1.0):
    return max(lo, min(hi, x))


def solve_monotonic(fn, target, lo=1e-8, hi=1.0):
    if target <= fn(lo):
        return 0.0 if target <= 0 else lo
    for _ in range(60):
        mid = (lo + hi) * 0.5
        if fn(mid) < target:
            lo = mid
        else:
            hi = mid
    return (lo + hi) * 0.5


def freq_x(hz):
    return clamp(math.log10(max(20.0, hz) / 20.0) / 3.0)


def decay_x(ms):
    return clamp((math.log10(max(10.0, ms)) - 1.0) / 3.0)


def attack_x(ms):
    seconds = max(0.0, ms) / 1000.0
    if seconds <= 0.0:
        return 0.0
    return clamp(solve_monotonic(lambda x: x * 10.0 ** ((12.0 * x - 7.0) / 5.0), seconds))


def level_x(db):
    if db <= -60.0:
        return 0.0
    return clamp(solve_monotonic(lambda x: 60.0 * x - 49.0 - 1.0 / x, db))


def mod_rate_x(mode, rate):
    if rate <= 0.0:
        return 0.0
    if mode == 0:  # decay time in ms
        return clamp(1.03 / (1.0 + 0.003 * rate))
    if mode == 1:  # sine rate Hz
        return clamp(solve_monotonic(lambda x: 2000.0 * x * 10.0 ** (3.5 * (x - 1.0)), rate))
    return clamp(solve_monotonic(lambda x: 20000.0 * x * 10.0 ** (4.0 * (x - 1.0)), rate))


def mod_amount_x(mode, semitones):
    limit = 96.0 if mode == 0 else 48.0
    mag = math.sqrt(clamp(abs(semitones) / limit))
    return clamp(0.5 + (-0.5 if semitones < 0 else 0.5) * mag)


def discrete_x(index):
    return (0.0, 0.5, 1.0)[int(index)]


class MicrotonicVST2:
    def __init__(self, dll_path=MICROTONIC_DLL, sample_rate=44100.0, block_size=512):
        self.sample_rate = sample_rate
        self.block_size = block_size
        self.lib = ctypes.CDLL(str(dll_path))

        @MASTER
        def master(effect, opcode, index, value, ptr, opt):
            if opcode == 1:  # audioMasterVersion
                return 2400
            if opcode == 6:  # deprecated wantMidi
                return 1
            if opcode == 16:
                return int(sample_rate)
            if opcode == 17:
                return block_size
            if opcode in (18, 19):
                return 0
            if opcode == 23:  # realtime process level
                return 2
            if opcode in (32, 33) and ptr:
                text = b"Devin" if opcode == 32 else b"Minitonic measurement"
                ctypes.memmove(ptr, text, len(text) + 1)
                return 1
            if opcode == 34:
                return 1
            if opcode == 37 and ptr:  # canDo
                question = ctypes.string_at(ptr).decode("latin1", "replace")
                return int(question in {"receiveVstEvents", "receiveVstMidiEvent"})
            return 0

        self.master_callback = master
        entry = self.lib.VSTPluginMain
        entry.restype = ctypes.c_void_p
        entry.argtypes = [MASTER]
        self.effect_ptr = entry(self.master_callback)
        if not self.effect_ptr:
            raise RuntimeError("Microtonic VSTPluginMain returned null")
        self.effect = ctypes.cast(self.effect_ptr, ctypes.POINTER(AEffect)).contents
        if self.effect.magic != 0x56737450:
            raise RuntimeError("not a VST2 effect")
        self.dispatch(0)  # effOpen
        self.dispatch(10, opt=sample_rate)
        self.dispatch(11, value=block_size)
        self.dispatch(12, value=1)  # mains on

    def close(self):
        if getattr(self, "effect_ptr", None):
            self.dispatch(1)
            self.effect_ptr = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def dispatch(self, opcode, index=0, value=0, ptr=None, opt=0.0):
        return self.effect.dispatcher(self.effect_ptr, opcode, index, value, ptr, opt)

    def set_param(self, index, value):
        self.effect.setParameter(self.effect_ptr, index, ctypes.c_float(float(value)))

    def param_display(self, index):
        buf = ctypes.create_string_buffer(256)
        self.dispatch(7, index=index, ptr=ctypes.cast(buf, ctypes.c_void_p))
        return buf.value.decode("latin1", "replace")

    def set_patch(self, p, channel=0):
        # Only the selected channel sounds; every patch routes to output A.
        for ch in range(8):
            self.set_param(6 + ch, 0.0 if ch == channel else 1.0)
            self.set_param(206 + ch, 0.0)  # choke off
        self.set_param(214, 0.0)  # morph fully left

        base = 14 + channel * 23
        mode = int(p["pitchModShape"])
        env_mode = int(p["noiseEnvShape"])
        linear_scale = 1.5 if env_mode == 1 else 1.0
        values = [
            (0, discrete_x(int(p["oscWave"]))),
            (1, freq_x(p["oscFreq"])),
            (2, decay_x(p["oscDecay"])),
            (3, discrete_x(mode)),
            (4, mod_rate_x(mode, p["pitchModRate"])),
            (5, mod_amount_x(mode, p["pitchModAmt"])),
            (6, discrete_x(int(p["noiseFiltMode"]))),
            (7, freq_x(p["noiseFiltFreq"])),
            (8, clamp(math.log10(max(0.1, p["noiseQ"]) / 0.1) / 5.0)),
            (9, 1.0 if p["noiseStereo"] >= 0.5 else 0.0),
            (10, discrete_x(env_mode)),
            (11, attack_x(p["noiseAttack"] * linear_scale)),
            (12, decay_x(p["noiseDecay"] * linear_scale)),
            (13, clamp(p["mix"])),
            (14, clamp(p["distort"])),
            (15, freq_x(p["eqFreq"])),
   
            (16, clamp((p["eqGain"] + 40.0) / 80.0)),
            (17, level_x(p["level"])),
            (18, clamp((p["pan"] + 1.0) * 0.5)),
            (19, 0.0),  # output A
            (20, clamp(p["velOsc"] * 0.5)),
            (21, clamp(p["velNoise"] * 0.5)),
            (22, clamp(p["velMod"] * 0.5)),
        ]
        # Set mode selectors before mode-dependent rates/times.
        by_offset = dict(values)
        for offset in (0, 3, 6, 9, 10):
            self.set_param(base + offset, by_offset[offset])
        for offset, value in values:
            self.set_param(base + offset, value)
        self.set_param(198 + channel, attack_x(p["oscAttack"]))

    def render(self, note=36, velocity=127, seconds=2.0, warmup=0.1):
        total = int(self.sample_rate * seconds)
        result = np.zeros((2, total), dtype=np.float32)
        inputs = (ctypes.POINTER(ctypes.c_float) * max(self.effect.numInputs, 1))()

        # Run silence first: Microtonic's noise filter is free-running, so a real
        # host never excites it from zero state when the first note arrives.
        warm = int(self.sample_rate * warmup)
        pos = 0
        while pos < warm:
            n = min(self.block_size, warm - pos)
            raw_outputs = [(ctypes.c_float * n)() for _ in range(self.effect.numOutputs)]
            output_ptrs = (ctypes.POINTER(ctypes.c_float) * self.effect.numOutputs)()
            for ch in range(self.effect.numOutputs):
                output_ptrs[ch] = ctypes.cast(raw_outputs[ch], ctypes.POINTER(ctypes.c_float))
            self.effect.processReplacing(self.effect_ptr, inputs, output_ptrs, n)
            pos += n

        event = VstMidiEvent()
        event.type = 1
        event.byteSize = ctypes.sizeof(VstMidiEvent)
        event.deltaFrames = 0
        event.midiData = bytes([0x90, note, int(clamp(velocity, 1, 127)), 0])
        event_ptr = ctypes.pointer(event)
        events = VstEvents(1, 0, EventPtrs(event_ptr, ctypes.cast(None, ctypes.POINTER(VstMidiEvent))))
        self.dispatch(25, ptr=ctypes.cast(ctypes.pointer(events), ctypes.c_void_p))  # effProcessEvents

        pos = 0
        while pos < total:
            n = min(self.block_size, total - pos)
            raw_outputs = [(ctypes.c_float * n)() for _ in range(self.effect.numOutputs)]
            output_ptrs = (ctypes.POINTER(ctypes.c_float) * self.effect.numOutputs)()
            for ch in range(self.effect.numOutputs):
                output_ptrs[ch] = ctypes.cast(raw_outputs[ch], ctypes.POINTER(ctypes.c_float))
            self.effect.processReplacing(self.effect_ptr, inputs, output_ptrs, n)
            for ch in range(2):
                result[ch, pos:pos + n] = np.frombuffer(
                    ctypes.string_at(ctypes.addressof(raw_outputs[ch]), n * 4), dtype=np.float32)
            pos += n
        return result


def render_mini(p, seconds, velocity, sample_rate=44100.0, warmup=0.1, plugin=None):
    from pedalboard import load_plugin
    if plugin is None:
        plugin = load_plugin(str(MINI_VST3))
    choices = {
        "pitch_mod_shape": ["Decaying", "Sine", "Random"],
        "noise_env_shape": ["Exponential", "Linear", "Clap"],
        "noise_stereo": ["Off", "On"],
    }
    values = {
        "osc_waveform": p["oscWave"], "osc_freq": p["oscFreq"],
        "pitch_mod_shape": int(p["pitchModShape"]), "pitch_mod_amount": p["pitchModAmt"],
        "pitch_mod_rate": p["pitchModRate"], "osc_attack": p["oscAttack"], "osc_decay": p["oscDecay"],
        "filter_mode": p["noiseFiltMode"], "filter_freq": p["noiseFiltFreq"], "filter_q": p["noiseQ"],
        "noise_env_shape": int(p["noiseEnvShape"]), "noise_attack": p["noiseAttack"], "noise_decay": p["noiseDecay"],
        "noise_stereo": int(round(p["noiseStereo"])), "mix": p["mix"], "eq_freq": p["eqFreq"],
        "eq_gain": p["eqGain"], "distort": p["distort"], "level": p["level"], "pan": p["pan"],
        "vel_osc": p["velOsc"], "vel_noise": p["velNoise"], "vel_mod": p["velMod"],
    }
    for key, value in values.items():
        setattr(plugin, key, bool(value) if key == "noise_stereo" else (choices[key][value] if key in choices else value))
    midi = [(bytes([0x90, 60, int(clamp(velocity, 1, 127))]), warmup)]
    audio = plugin(midi, duration=seconds + warmup, sample_rate=sample_rate, num_channels=2, buffer_size=512, reset=True)
    audio = np.asarray(audio, dtype=np.float32)
    if audio.ndim == 1:
        audio = np.stack([audio, audio])
    return audio[:, int(sample_rate * warmup):]


def db(x):
    return 20.0 * math.log10(max(float(x), 1e-9))


def analyze(audio, sample_rate=44100):
    mono = np.mean(audio, axis=0)
    absmono = np.abs(mono)
    peak = float(np.max(absmono))
    rms = float(np.sqrt(np.mean(mono * mono)))
    nonzero = np.flatnonzero(absmono > 1e-5)
    onset_ms = float(nonzero[0] * 1000 / sample_rate) if len(nonzero) else math.nan

    windows_ms = [0, 5, 10, 25, 50, 100, 200, 400, 800, 1600, int(len(mono) * 1000 / sample_rate)]
    profile = []
    total_energy = max(float(np.sum(mono * mono)), 1e-18)
    for a, b in zip(windows_ms[:-1], windows_ms[1:]):
        seg = mono[int(a * sample_rate / 1000):int(b * sample_rate / 1000)]
        profile.append(db(np.sum(seg * seg) / total_energy + 1e-12) if len(seg) else -180.0)

    spec = np.abs(np.fft.rfft(mono * np.hanning(len(mono)))) ** 2
    freqs = np.fft.rfftfreq(len(mono), 1.0 / sample_rate)
    bands = []
    for lo, hi in [(20, 80), (80, 160), (160, 500), (500, 2000), (2000, 6000), (6000, 20000)]:
        mask = (freqs >= lo) & (freqs < hi)
        bands.append(10.0 * math.log10(max(float(np.sum(spec[mask])) / max(float(np.sum(spec)), 1e-18), 1e-12)))
    centroid = float(np.sum(freqs * spec) / max(float(np.sum(spec)), 1e-18))
    return {"peak_db": db(peak), "rms_db": db(rms), "onset_ms": onset_ms, "profile": profile, "bands": bands, "centroid": centroid}


def write_wav(path, audio, sample_rate=44100):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    data = np.clip(audio.T, -1.0, 1.0)
    pcm = (data * 32767.0).astype(np.int16)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(audio.shape[0])
        w.setsampwidth(2)
        w.setframerate(sample_rate)
        w.writeframes(pcm.tobytes())


def compare_patch(patch_path, seconds=2.0, velocity=127, outdir=None):
    source = parse_patch(str(patch_path))
    p = map_params(source)
    duration = max(seconds, min(10.0, (p["oscAttack"] + p["oscDecay"] + p["noiseAttack"] + p["noiseDecay"]) / 2000.0 + 0.5))

    with MicrotonicVST2() as original:
        original.set_patch(p)
        ref = original.render(note=36, velocity=velocity, seconds=duration)
    clone = np.asarray(render_mini(p, duration, velocity), dtype=np.float32)
    if clone.ndim == 1:
        clone = np.stack([clone, clone])

    # The original reports about 60 samples of latency; oscillator phase
    # measurements here line up best after removing 63 samples.
    latency = 63
    ref = np.pad(ref[:, latency:], ((0, 0), (0, latency)), mode="constant")

    a = analyze(ref)
    b = analyze(clone)
    name = Path(patch_path).stem
    if outdir:
        write_wav(Path(outdir) / f"{name}-original.wav", ref)
        write_wav(Path(outdir) / f"{name}-minitonic.wav", clone)

    print(f"patch: {name}  duration={duration:.2f}s velocity={velocity}")
    print(f"peak dB: original {a['peak_db']:6.2f}  clone {b['peak_db']:6.2f}  delta {b['peak_db']-a['peak_db']:+6.2f}")
    print(f"rms  dB: original {a['rms_db']:6.2f}  clone {b['rms_db']:6.2f}  delta {b['rms_db']-a['rms_db']:+6.2f}")
    print(f"centroid Hz: original {a['centroid']:.1f} clone {b['centroid']:.1f} ratio {b['centroid']/max(a['centroid'],1e-9):.2f}")
    labels = ["0-5ms", "5-10", "10-25", "25-50", "50-100", "100-200", "200-400", "400-800", "800-1600", "1600+"]
    print("time energy delta dB (clone-original):")
    print("  " + " ".join(f"{label}:{x-y:+.1f}" for label, x, y in zip(labels, b["profile"], a["profile"])))
    bandlabels = ["20-80", "80-160", "160-500", "0.5-2k", "2-6k", "6-20k"]
    print("band share delta dB (clone-original):")
    print("  " + " ".join(f"{label}:{x-y:+.1f}" for label, x, y in zip(bandlabels, b["bands"], a["bands"])))
    return {"patch": name, "params": p, "original": a, "clone": b}


def self_test():
    with MicrotonicVST2() as original:
        assert original.effect.numParams == 215, original.effect.numParams
        patch = map_params(parse_patch(r"C:\Program Files\Sonic Charge\Microtonic Drum Patches\By Category\Bass Drum Patches\AC BD Back.mtdrum"))
        original.set_patch(patch)
        audio = original.render(note=36, velocity=127, seconds=0.25)
        assert float(np.max(np.abs(audio))) > 0.1
    print("self-test passed")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("patch", nargs="?", help="path to original .mtdrum patch")
    ap.add_argument("--seconds", type=float, default=2.0)
    ap.add_argument("--velocity", type=int, default=127)
    ap.add_argument("--outdir", default=str(ROOT / "analysis"))
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        self_test()
        return 0
    if not args.patch:
        ap.error("patch is required unless --self-test is used")
    compare_patch(args.patch, args.seconds, args.velocity, args.outdir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
