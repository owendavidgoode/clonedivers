"""Deterministic 48 kHz renders for the build 25480438 Wwise overlays."""
from __future__ import annotations

import importlib
import math
import struct

import numpy as np
from scipy import signal

voices = importlib.import_module("verify-voices-v25")
RATE = 48000


def lufs(x):
    if x.ndim == 1:
        return voices.loudness(x)
    data = np.pad(x, ((0, max(0, 19200 - len(x))), (0, 0)))
    return float(voices.meter().integrated_loudness(data))


def true_peak(x):
    return float(np.max(np.abs(signal.resample_poly(x, 4, 1, axis=0))))


def fade(x, attack=.0005, release=.005):
    x = x.copy()
    for end, seconds in ((x, attack), (x[::-1], release)):
        n = min(len(x), round(RATE * seconds))
        ramp = np.sin(np.linspace(0, np.pi / 2, n)) ** 2
        end[:n] *= ramp if x.ndim == 1 else ramp[:, None]
    return x


def master(x, target):
    """Match BS.1770 with a soft knee for outliers and headroom for the codec."""
    if not np.isfinite(target) or not len(x) or not np.all(np.isfinite(x)):
        raise ValueError("Invalid target or audio samples")
    gain = 1.
    ceiling = .87
    for _ in range(10):
        y = x * gain
        over = np.abs(y) > .65 * ceiling
        y[over] = np.sign(y[over]) * ceiling * (
            .65 + .35 * np.tanh((np.abs(y[over]) / ceiling - .65) / .35))
        delta = target - lufs(y)
        if not math.isfinite(delta):
            raise ValueError("Inaudible render")
        if abs(delta) < .05:
            peak = true_peak(y)
            if peak <= .945:
                return y
            ceiling *= .932 / peak
        gain *= 10 ** (delta / 20)
    raise ValueError(f"Unreachable target {target:.2f} LUFS, residual {delta:.3f} LU")


def encode(x):
    if (x.ndim != 1 and (x.ndim != 2 or x.shape[1] != 2)) or not len(x):
        raise ValueError("Expected nonempty mono or stereo")
    peak = np.max(abs(x))
    if not np.isfinite(peak) or not .001 < peak < .999:
        raise ValueError(f"Silent or clipped output, peak {peak}")
    if x.ndim == 1:
        return voices.pcm(x)
    data = bytearray(voices.pcm(x))
    struct.pack_into("<H", data, 22, 2)
    struct.pack_into("<IH", data, 28, RATE * 4, 4)
    struct.pack_into("<I", data, 40, 0x3102)
    return bytes(data)


def band(x, edges, order=3):
    sos = signal.butter(order, edges, "bandpass", fs=RATE, output="sos")
    return signal.sosfilt(sos, x, axis=0)


def pitched(x, cents):
    # A bounded rational ratio keeps filter sizes small even for one-off takes.
    return signal.resample_poly(x, 1024, round(1024 * 2 ** (cents / 1200)), axis=0)


def layer(x, add, start, gain):
    n = min(len(x) - start, len(add))
    if n > 0:
        x[start:start+n] += gain * add[:n]


def helmet(x, seed):
    """Keep voice length, effort, and dynamics. Key off over the end of the line."""
    if x.ndim != 1 or len(x) < RATE // 20:
        raise ValueError("Expected a mono combat line")
    rng = np.random.default_rng(seed)
    y = band(x, (320, 3400), 4)
    b, a = signal.iirpeak(2050, 1.85, fs=RATE)
    y += .65 * signal.lfilter(b, a, y)
    scale = np.quantile(abs(y), .995)
    if scale < 1.e-6:
        raise ValueError("No voice energy in the radio band")
    # Bias the mic preamp before saturation. Re-block DC and control harmonics.
    y = np.tanh(y * (1.65 / scale) + .14) - np.tanh(.14)
    y = band(y, (320, 3400), 2)
    n = int(rng.integers(624, 1009))  # 13-21 ms
    t = np.arange(n) / RATE
    gate = np.flatnonzero(abs(y) > np.max(abs(y)) * .055)
    start = min(len(y) - n, gate[-1] + 72)
    click = .32 * np.sin(2 * np.pi * rng.uniform(1120, 1620) * t) * np.exp(-t * 680)
    hiss = band(rng.normal(size=n), (1100, 3360), 2)
    click += .24 * hiss * np.exp(-t * 132)
    layer(y, fade(click, .00015, .002), start, 1.)
    return master(fade(y, .0003, .0007), lufs(x)), n


def shield(seed):
    """A short plasma discharge with a damped armor contact, below bark level."""
    rng = np.random.default_rng(seed)
    n = int(rng.integers(3504, 7057))
    t = np.arange(n) / RATE
    hiss = band(rng.normal(size=n), (820, 6800))
    f = rng.uniform(910, 2270)
    y = hiss * np.exp(-t * 190)
    if seed % 3 == 0:  # shield discharge
        phase = 2 * np.pi * f * (t + .003 * (1 - np.exp(-t * 125)))
        y += .33 * np.sin(phase) * np.exp(-t * 70)
        y += .45 * hiss * np.exp(-t * 61)
    elif seed % 3 == 1:  # two damped armor contacts
        y += .46 * np.sin(t * 2 * np.pi * rng.uniform(264, 515)) * np.exp(-t * 70)
        layer(y, y.copy(), int(rng.integers(1040, 2210)), .52)
    else:  # servo closing under a short puff of plasma
        phase = 2 * np.pi * f * (.24*t + 1.9*t*t)
        y += .22 * np.sin(phase) * np.exp(-t * 48)
        layer(y, hiss * np.exp(-t * 88), int(rng.integers(740, 1810)), .74)
    y = fade(y, .0007, .012)
    return y * (rng.uniform(.073, .098) / np.max(abs(y)))


def roar(x, primary, other, cents, seed):
    """Keep the cue onset and duration while varying the throat and body layers."""
    rng = np.random.default_rng(seed)
    base = pitched(primary, cents)
    y = np.zeros_like(x)
    layer(y, base, 0, 1.)
    if primary is not x:
        # Retain the attack and some tail of the event's original recording.
        gain = np.sqrt(np.mean(y*y) / np.mean(x*x))
        t = np.arange(len(y)) / RATE
        envelope = .31 + .56 * np.exp(-t * 18)
        y += x * gain * (envelope if x.ndim == 1 else envelope[:, None])
    low = band(pitched(other, cents - rng.uniform(275, 510)), (62, 1250))
    ratio = np.sqrt(np.mean(y*y) / np.mean(low*low))
    layer(y, low, int(rng.integers(420, 1880)), min(3., ratio * rng.uniform(.22, .38)))
    return master(fade(y, .0004, .018), lufs(x))


def stride(classic, motor, seed):
    """Keep the historical impact and hydraulics up front, add a moving actuator."""
    rng = np.random.default_rng(seed)
    body = band(classic, (32, 11500), 2)
    y = np.repeat(body[:, None], 2, axis=1)
    layer(y, band(motor, (520, 7200)), int(rng.integers(700, 1640)), .30)
    t = np.arange(round(RATE * .39)) / RATE
    freq = rng.uniform(240, 330)
    phase = 2 * np.pi * freq * (t + .065 * (1 - np.exp(-t * 12)))
    piston = .026 * np.sin(phase) + .018 * np.sin(3 * phase)
    piston += .037 * band(rng.normal(size=len(t)), (1700, 6700))
    layer(y, fade(piston, .018, .25)[:, None], int(rng.integers(4000, 6900)), 1.)
    return master(fade(y, .0002, .02), rng.uniform(-13.45, -12.65))


def cannon(classic, kind, seed):
    """Shape near, distant and mechanical layers independently of event routing."""
    rng = np.random.default_rng(seed)
    cents = {"near": 0, "far": -165, "echo": -260, "cycling": 170, "burst": 70,
             "rocket": -30}[kind] + rng.uniform(-75, 75)
    x = pitched(classic, cents)
    x = band(x, (55, 11700 if kind != "far" else 4700), 2)
    if kind in ("cycling", "echo", "burst"):
        end = {"cycling": .154, "echo": .241, "burst": .372}[kind]
        x = x[:round(RATE * rng.uniform(.9, 1.13) * end)]
        x *= np.exp(-np.arange(len(x))[:, None] * (2.85 / len(x)))
    y = x.copy()
    if kind in ("near", "far"):
        # The second gun has a different bore resonance and a slight firing offset.
        twin = pitched(x, rng.choice([-1, 1]) * rng.uniform(65, 136))
        layer(y, twin[:, ::-1], int(rng.integers(1350, 2420)), .57)
    t = np.arange(round(RATE * .18)) / RATE
    transient = np.sin(2 * np.pi * (78*t + 2.3*(1 - np.exp(-t*67))))
    y[:len(transient)] += (.29 * transient * np.exp(-t*25))[:len(y), None]
    target = -12.15 if kind in ("near", "rocket") else -13.5
    return master(fade(y, .00035, .016), target + rng.uniform(-.22, .22))
