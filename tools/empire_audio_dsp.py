"""Deterministic 48 kHz renders for the build 25480438 Wwise overlays."""
from __future__ import annotations

import importlib
import math
import struct
from functools import lru_cache

import numpy as np
from scipy import ndimage, signal

voices = importlib.import_module("verify-voices-v25")
RATE = 48000


@lru_cache(maxsize=8)
def _sinc(factor: int, crossings: int = 64) -> np.ndarray:
    return signal.firwin(2*crossings*factor+1, 1./factor, window=("kaiser", 8.)) * factor


_KAISER_16X = _sinc(16)
_KAISER_4X = _sinc(4)
# Rev 1 used resample_poly's 10-crossing default. Its shorter window can
# over-read clipped transients as well as miss high-frequency overshoots.
_SHORT = {k: signal.firwin(20*k+1, 1./k, window=("kaiser", 5.)) * k for k in (4, 16)}


def lufs(x):
    if x.ndim == 1:
        return voices.loudness(x)
    data = np.pad(x, ((0, max(0, 19200 - len(x))), (0, 0)))
    return float(voices.meter().integrated_loudness(data))


def true_peak(x: np.ndarray) -> float:
    return float(peak_envelope(x, 16).max())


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
    for _ in range(3):
        peak = float(_pcm_peaks(x).max())
        if peak <= .883:
            break
        x = x * (.880/peak)
    else:
        raise ValueError("Unable to master PCM16 true peak")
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
    cents = {"near": 0, "far": -165, "echo": -260, "cycling": 170, "burst": 70}[kind]
    cents += rng.uniform(-75, 75)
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
    target = -12.15 if kind == "near" else -13.5
    return master(fade(y, .00035, .016), target + rng.uniform(-.22, .22))


def rms_db(x: np.ndarray) -> float:
    return 10.0 * math.log10(max(float(np.mean(np.square(x, dtype=float))), 1.e-24))


def speech_print(samples: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Time-normalized envelope and spectral motion in the common radio band.

    Centering each log-power band separately cancels EQ and constant gain.
    Suppressing the common envelope keeps two similarly paced but unrelated
    lines from matching. Use complete 48 kHz decodes, including stereo ads.
    """
    x = samples if samples.ndim == 1 else samples.mean(axis=1)
    width = 960
    x = np.pad(x, (0, (-len(x)) % width)).reshape(-1, width)
    edges = [6, 9, 13, 18, 24, 31, 40, 51, 63, 76]
    powers = []
    window = np.hanning(width)
    for start in range(0, len(x), 256):
        mag = np.abs(np.fft.rfft(x[start:start+256] * window))[:, :edges[-1]]
        powers.append(np.add.reduceat(mag * mag, edges[:-1], axis=1))
    energy = np.concatenate(powers)
    total = energy.sum(axis=1)
    floor = max(float(total.max()) * 1.e-5, 1.e-15)
    active = np.flatnonzero(total > floor * 4)
    if len(active) > 2:
        energy = energy[active[0]:active[-1]+1]
    # Area resampling to a fixed time base avoids aliasing long lines.
    steps = np.linspace(0, len(energy), 65)
    sums = np.vstack((np.zeros(energy.shape[1]), energy.cumsum(axis=0)))
    cumulative = np.stack([np.interp(steps, np.arange(len(sums)), col) for col in sums.T])
    blocks = np.maximum(0., np.diff(cumulative) * (64 / len(energy)))
    envelope = np.log(blocks.sum(axis=0) + floor)
    bands = np.log(blocks + floor * .1)
    bands -= bands.mean(axis=0)
    bands -= bands.mean(axis=1, keepdims=True)
    envelope -= envelope.mean()

    def unit(a: np.ndarray) -> np.ndarray:
        return (a.ravel() / max(1.e-8, np.linalg.norm(a))).astype(np.float32)

    return unit(envelope), unit(bands)


def peak_envelope(x: np.ndarray, factor: int = 16) -> np.ndarray:
    """64 zero crossings per side, with one maximum over all channels and phases."""
    taps = _KAISER_16X if factor == 16 else _KAISER_4X if factor == 4 else _sinc(factor)
    return _sinc_envelope(x, factor, taps)


def _sinc_envelope(x: np.ndarray, factor: int, taps: np.ndarray) -> np.ndarray:
    # Evaluate the upfirdn phases as small matrix products. Only the outer
    # signal ends see zeros. Retain full filter support across every block.
    half = len(taps) // (2*factor)
    pad = max(96, half)
    phases = np.pad(taps, (0, factor-1)).reshape(-1, factor)[::-1].copy()
    result = np.empty(len(x))
    for i in range(0, len(x), 32768):
        end = min(i + 32768, len(x))
        start = max(0, i - pad)
        data = x[start:end+pad].reshape(-1, 1 if x.ndim == 1 else x.shape[1])
        data = np.pad(data, ((pad-i+start, pad+end-start-len(data)), (0, 0)))
        windows = np.lib.stride_tricks.sliding_window_view(data, 2*half+1, axis=0)[pad-half:]
        for j in range(0, end-i, 2048):
            n = min(2048, end-i-j)
            block = np.ascontiguousarray(windows[j:j+n]).reshape(-1, len(phases))
            result[i+j:i+j+n] = np.max(np.abs(block @ phases).reshape(n, -1), axis=1)
    return result


def _fft_envelope(x: np.ndarray, factor: int) -> np.ndarray:
    if len(x) > 262144:
        return _sinc_envelope(x, factor, _sinc(factor, 128))
    # Fourier resampling zero-pads the real spectrum and splits an even
    # length Nyquist bin. Process one channel at a time for prime lengths.
    result = np.zeros(len(x))
    for channel in x.reshape(len(x), -1).T:
        y = signal.resample(channel, len(x)*factor)
        np.maximum(result, np.abs(y).reshape(len(x), factor).max(axis=1), out=result)
    return result


def fft_true_peak(x: np.ndarray, factor: int = 32) -> float:
    return float(_fft_envelope(x, factor).max())


def short_envelope(x: np.ndarray) -> np.ndarray:
    return np.maximum(_sinc_envelope(x, 4, _SHORT[4]), _sinc_envelope(x, 16, _SHORT[16]))


def quantized(x: np.ndarray) -> np.ndarray:
    return np.rint(x * 32768.).clip(-32768, 32767) / 32768.


def _pcm_peaks(x: np.ndarray) -> np.ndarray:
    data = np.rint(x * 32768.).clip(-32768, 32767).astype("<i2")
    return _decoded_peaks(data.tobytes(), 1 if x.ndim == 1 else x.shape[1])


@lru_cache(maxsize=6)
def _decoded_peaks(raw: bytes, channels: int) -> np.ndarray:
    # The encoder immediately follows the limiter. Reuse only exact PCM16
    # buffers with identical channel layout. Readback uses independent calls.
    q = np.frombuffer(raw, "<i2").reshape(-1, channels) / 32768.
    return np.maximum(np.maximum(peak_envelope(q), _fft_envelope(q, 32)), short_envelope(q))


def limited(x: np.ndarray, target: float, *, min_rms: float = -120.) -> np.ndarray:
    """BS.1770 loudness match with channel-linked gain and 16x peak checks.

    Preserve the signal exactly apart from gain if there is enough headroom.
    Otherwise compress the loudest transients with a continuous soft knee.
    """
    if not len(x) or not np.all(np.isfinite(x)) or not math.isfinite(target):
        raise ValueError("Invalid render")
    level = lufs(x)
    if not math.isfinite(level):
        raise ValueError("Silent input")
    goal = max(target, level + min_rms - rms_db(x))
    if goal > -12. and np.max(abs(x)) * 10 ** ((goal - level) / 20) > .92:
        # Lift the body before shaving transients. A fixed gate floor prevents
        # lifting the noise floor or stretching the end of a timed effect.
        energy = x*x if x.ndim == 1 else np.mean(x*x, axis=1)
        mean = ndimage.uniform_filter1d(energy, min(2400, len(energy)))
        envelope = np.maximum(mean, .0016 * np.max(mean))
        scale = (np.max(envelope) / envelope) ** .31
        x = x * (scale if x.ndim == 1 else scale[:, None])
        level = lufs(x)
    gain = 10 ** ((goal - level) / 20)
    ceiling = .845
    for _ in range(32):
        y = x * gain
        peak = float(np.max(abs(y)))
        if peak > ceiling:
            # Same gain reduction for left and right preserves stereo position.
            mag = abs(y) if y.ndim == 1 else abs(y).max(axis=1)
            over = mag > ceiling * .68
            amount = mag[over] / ceiling
            reduction = (.68 + .32 * np.tanh((amount - .68) / .32)) / amount
            y[over] *= reduction if y.ndim == 1 else reduction[:, None]
        error = max(goal - lufs(y), min_rms - rms_db(y))
        if abs(error) < .035:
            # Suppress isolated intersample overs locally. Reducing the whole
            # stride to meet one piston transient crushes its low-mid body.
            for _pass in range(12):
                peaks = _pcm_peaks(y)
                if peaks.max() <= .883:
                    return quantized(y)
                envelope = ndimage.maximum_filter1d(peaks, 57)
                scale = ndimage.uniform_filter1d(np.minimum(1., .845 / np.maximum(envelope, 1.e-8)), 41)
                y *= scale if y.ndim == 1 else scale[:, None]
                y *= 10 ** (max(goal - lufs(y), min_rms - rms_db(y)) / 20)
            break
        gain *= 10 ** (error / 20)
    raise ValueError(f"Cannot reach {target:.2f} LUFS within the true-peak limit")


def comms(x: np.ndarray, *, cockpit: bool = False) -> np.ndarray:
    """Clear narrow-band radio, with a small presence lift and a clean noise floor."""
    y = band(x, (235 if cockpit else 195, 4380), 3)
    y += .36 * signal.lfilter(*signal.iirpeak(2280, 1.5, fs=RATE), y)
    scale = np.quantile(abs(y), .997)
    if scale < 1.e-6:
        raise ValueError("Empty radio channel")
    y = np.tanh(1.23 * y / scale)
    return limited(fade(band(y, (155, 5350), 2), .001, .005), -19.)


def with_loop(wem: bytes, start: int, stop: int) -> bytes:
    """Write a Wwise PCM forward loop. WAVE smpl uses an inclusive end."""
    if wem[36:40] != b"\x06\x00\x00\x00" or wem[56:60] != b"data":
        raise ValueError("Expected the 48 kHz v154 PCM layout")
    frames = (len(wem) - 64) // int.from_bytes(wem[32:34], "little")
    if not 0 <= start < stop <= frames:
        raise ValueError("Loop outside PCM")
    chunk = struct.pack("<4s16I", b"smpl", 60, 0, 0, RATE, 0, 0, 0, 0, 1, 0,
                        0, 0, start, stop - 1, 0, 0)
    return wem[:4] + struct.pack("<I", len(wem) - 8 + len(chunk)) + wem[8:56] + chunk + wem[56:]


def sustain(x: np.ndarray, target: float, points: tuple[int, int] | None = None) -> bytes:
    """Match firing cadence, then blend onto the same waveform for hold and release."""
    y = x.copy()
    if points is None:
        # Keep the onset and release intact. Pick a low-slope crossing and
        # align the exit to the firing rhythm across both channels together.
        edge = min(round(.36*RATE), len(y)//7)
        shape = y.reshape(len(y), -1)
        slopes = np.max(np.abs(np.diff(shape[edge:edge+960], axis=0)), axis=1)
        first = edge + 1 + int(np.argmin(slopes))
        width = min(edge//2, 5760)
        lo = max(first + min(72000, len(y)-2*edge-960), len(y)-edge-12000)
        hi = len(y)-edge
        match = shape[first-width:first+width]
        tail = shape[lo-width:hi+width]
        corr = sum(signal.correlate(b, a, mode="valid", method="fft")
                   for a, b in zip(match.T, tail.T, strict=True))
        power = np.r_[0., np.sum(tail*tail, axis=1).cumsum()]
        power = power[len(match):] - power[:-len(match)]
        stop = lo + int(np.argmax(corr / np.sqrt(np.maximum(power, 1.e-12))))
    else:
        first, stop = points
    width = min(7200, first, len(y)-stop, (stop-first)//3)
    if width < 256 or not 0 < first < stop < len(y):
        raise ValueError("Insufficient sustain handles")
    # Keep a flat section for the linked limiter's lookahead. Normalizing
    # for correlation prevents a +3 dB hump on periodic oscillator beds.
    # Ease one sample interval to a stop over a short, smooth time warp.
    # This also handles fixed authored points on a steep waveform.
    steps = np.arange(-16, 16) + .5
    offsets = steps - np.sign(steps)*.5*np.cos((abs(steps)-.5)*np.pi/30)**2
    segment = y[first-16:first+16].reshape(32, -1)
    for channel in segment.T:
        channel[:] = np.interp(offsets, steps, channel)
    head = y[first-width:first+width]
    tail = y[stop-width:stop+width]
    rho = np.clip(np.sum(head*tail) / max(1.e-12, np.linalg.norm(head)*np.linalg.norm(tail)), 0., 1.)
    u = np.clip((1.-abs(np.arange(-width, width)/width))*3., 0., 1.)
    angle = (u*u*(3.-2.*u)) * (np.pi/2)
    if y.ndim == 2:
        angle = angle[:, None]
    a, b = np.cos(angle), np.sin(angle)
    tail[:] = (a*tail + b*head) / np.sqrt(1.+2.*rho*a*b)
    # Level only unusually thin sections of a held effect, without
    # bringing up the release tail or changing the original firing rate.
    energy = np.mean(y.reshape(len(y), -1)**2, axis=1)
    power = ndimage.uniform_filter1d(energy, 4800)
    floor = np.median(power[first:stop]) * .42
    gain = np.sqrt(np.clip(floor / np.maximum(power, 1.e-12), 1., 4.))
    gain[:first-width] = gain[stop+width:] = 1.
    gain = ndimage.uniform_filter1d(gain, 1200)
    gain[first-1] = gain[stop-1] = gain[stop] = gain[first]
    y *= gain if y.ndim == 1 else gain[:, None]
    y = limited(y, target, min_rms=-21.6)
    return with_loop(encode(y), first, stop)


def tremor(t: np.ndarray, hz: float, sweep: float, fall: float) -> np.ndarray:
    return np.sin(2 * np.pi * (hz * t + sweep * (-np.expm1(-fall * t)) / fall))


def at_level(x: np.ndarray, rms: float) -> np.ndarray:
    return x * (rms / max(float(np.sqrt(np.mean(x * x))), 1.e-7))


def stereo_like(mono: np.ndarray, x: np.ndarray, delay: int = 19) -> np.ndarray:
    if x.ndim == 1:
        return mono
    return np.stack((mono, .73 * mono + .27 * np.roll(mono, delay)), axis=1)


def beam_loop(role: str, channels: int, seed: int) -> bytes:
    """Periodic oscillator bank and modulated arc noise between attack and key-off."""
    rng = np.random.default_rng(seed)
    # Integer cycle counts and circularly filtered noise give sample-continuous
    # boundaries even when an RTPC fades up halfway through a long hold.
    seconds = 4
    size, pre, post = seconds * RATE, round(.32 * RATE), round(.4 * RATE)
    u = np.arange(size) * (2 * np.pi / size)
    base = {"beam": 99, "heat": 149, "warning": 356, "drive": 73, "charge": 177}[role]
    f = round(rng.uniform(.96, 1.04) * base * seconds)
    vibrato = 1.1 * np.sin(9*u) + .63 * np.sin(37*u) + .36 * np.sin(79*u)
    phase = f*u + vibrato
    body = .66*np.sin(phase) + .43*np.sin(phase*3 + .33*np.sin(7*u))
    body += .36*np.sin((f*2+5)*u + .73*vibrato) + .19*np.sin(6*phase)
    ring = np.sin(round(f*5.37)*u + 3.5*np.sin(19*u))
    body += .31*ring + .12*np.sin(11*phase + 1.7*ring)
    if role == "warning":
        gate = np.maximum(0., np.sin(14*u)) ** .48
        body = .58*body + gate*(np.sin(3*phase) + .51*np.sin(4*phase))
    crackle = rng.normal(size=size + 4096)
    crackle[:4096] = crackle[-4096:]
    corona = at_level(band(crackle, (740, 5350))[4096:], .16)
    tone = np.tanh(1.44*body) * (1. + .11*np.sin(27*u) + .067*np.sin(83*u))
    y = tone + corona * (.73 + .34*np.sin(8*u))
    if channels == 2:
        y = np.stack((y, .91*tone + .09*np.roll(tone, 43) + np.roll(corona, 79)), axis=1)
    y = np.concatenate((y[-pre:], y, y[:post]))
    t = np.arange(pre) / RATE
    strike = tremor(t, 210, 2730, 26) * np.exp(-t * 18)
    strike += .44*band(rng.normal(size=pre), (580, 8800))*np.exp(-t * 26)
    y[:pre] += stereo_like(strike, y)
    t = np.arange(post) / RATE
    hiss = band(rng.normal(size=post), (450, 5100)) * np.sin(np.pi*t / .4)
    y[-post:] += stereo_like(hiss, y)
    target = {"beam": -11.6, "heat": -14.2, "warning": -14.6, "drive": -13., "charge": -12.8}[role]
    return sustain(fade(y, .002, .38), target, (pre, pre+size))


def laser_one_shot(x: np.ndarray, role: str, seed: int) -> bytes:
    """Layer the charge, arcing plasma, vent and heat-sink contacts separately."""
    rng = np.random.default_rng(seed)
    n = len(x)
    t = np.arange(n) / RATE
    original = at_level(x, .18)
    high = band(rng.normal(size=n), (1300, 7400))
    pitch = rng.uniform(.86, 1.16)
    if role == "ignite":
        y = .48*tremor(t, 149*pitch, 2850, 31)*np.exp(-t*10)
        y += .47*tremor(t, 79, 270, 44)*np.exp(-t*5) + high*np.exp(-t*36)
        target = -10.8
    elif role in ("release", "vent"):
        y = .37*tremor(t, 87*pitch, 1170, 14)*np.exp(-t*5)
        y += high * (1.-np.exp(-t*63)) * np.exp(-t*3.4)
        y += .23*tremor(t, 154, 91, 80)*np.exp(-t*12)
        target = -13.2
    elif role == "charge":
        y = .33 * np.sin(2*np.pi*pitch*(110*t + 46*t*t))
        y += .18 * np.sin(2*np.pi*(381*t + 91*t*t) + .57*np.sin(79*t))
        y *= (.62 + .33*np.sin(43*t)) * np.linspace(.7, 1.05, n)
        y += .22 * high * (t / max(t[-1], .01))
        target = -12.
    elif role == "impact":
        y = high * np.exp(-t*27) + .46*tremor(t, 247*pitch, 1790, 58)*np.exp(-t*16)
        target = -13.6
    else:
        # Retain material-dependent mechanical detail and the original onset.
        y = .19*tremor(t, 290*pitch, 85, 44)*np.exp(-t*25) + .12*high*np.exp(-t*21)
        target = -16.4
    z = fade(original + stereo_like(y, original), .00055, min(.024, .12*n/RATE))
    return encode(limited(z, target + rng.uniform(-.45, .45), min_rms=-20.9))


def piston(t: np.ndarray, rng: np.random.Generator) -> np.ndarray:
    body = tremor(t, rng.uniform(85, 119), rng.uniform(92, 148), 55) * np.exp(-t*12)
    metal = sum(np.sin(2*np.pi*f*t)*np.exp(-t*decay)
                for f, decay in ((229, 13), (473, 28), (1193, 39), (2312, 34)))
    hiss = band(rng.normal(size=len(t)), (920, 7400))
    release = np.maximum(0., t - rng.uniform(.072, .146))
    valve = hiss * (1.-np.exp(-release*250)) * np.exp(-release*9.)
    return .65*body + .12*metal + .57*valve


def walker(x: np.ndarray, role: str, target: float, seed: int,
           anchor: np.ndarray | None = None) -> bytes:
    """Build up a distinct layer while keeping the source's stereo image and timing."""
    rng = np.random.default_rng(seed)
    t = np.arange(len(x)) / RATE
    pitch = rng.uniform(.9, 1.12)
    y = at_level(x, .21)
    if role in ("near", "far", "burst", "echo", "cycling", "barrel", "flak", "tail"):
        if anchor is not None:
            z = band(pitched(anchor, rng.uniform(-158, 118)), (64, 9700))
            if y.ndim == 1 and z.ndim == 2:
                z = z.mean(axis=1)
            if z.ndim == 1 and y.ndim == 2:
                z = stereo_like(z, y)
            layer(y, at_level(z, .21), 0, .92)
        hit = tremor(t, 89*pitch, 1480*pitch, 68) * np.exp(-t*21)
        hit += .84*tremor(t, 66, 82, 37)*np.exp(-t*16)
        if role in ("echo", "tail", "far"):
            hit = band(hit, (72, 3400), 2)
        y += .23 * stereo_like(hit, y)
    elif role in ("stride", "terrain", "hydraulics"):
        y += stereo_like(piston(t, rng), y) * (.26 if role == "terrain" else .61)
        # An offset lock against the opposite piston gives a two-part stomp.
        knock = tremor(t, 132*pitch, 680, 61)*np.exp(-t*37)
        layer(y, stereo_like(knock, y), round(RATE*rng.uniform(.141, .23)), .24)
    elif role == "missile":
        rush = band(rng.normal(size=len(t)), (115, 5300))
        jet = .34*tremor(t, 89, 477, 16)*np.exp(-t*3.6)
        jet += 1.05*rush*(1.-np.exp(-t*100))*np.exp(-t*2.9)
        jet += .48*tremor(t, 520, 1780, 26)*np.exp(-t*14)
        y += stereo_like(jet, y)
    elif role in ("engine", "traverse", "drive", "rocket-bed"):
        # These are long continuous random/sequence sources. A full-duration
        # crossfade keeps the join smooth even for the nine exhaust takes.
        mod = np.sin(2*np.pi*t*rng.uniform(.39, .92))
        fundamental = {"engine": 56, "traverse": 236, "drive": 92, "rocket-bed": 71}[role]
        phase = 2*np.pi*fundamental*pitch*t + 2.4*mod
        hum = .21*np.sin(phase) + .1*np.sin(3*phase) + .08*np.sin(phase*1.017)
        hum += .06*band(rng.normal(size=len(t)), (420, 2940))
        y += stereo_like(hum, y)
        k = min(round(.09*RATE), len(x)//5)
        overlap = np.linspace(0., 1., k)
        if y.ndim == 2:
            overlap = overlap[:, None]
        y[:k] = overlap*y[:k] + (1.-overlap)*y[-k:]
        return encode(limited(y[:-k], target, min_rms=-21.6))
    elif role in ("boot", "shutdown", "servo", "hatch"):
        ramp = np.minimum(t, .89)
        if role == "shutdown":
            ramp = .89-ramp
        motor = .19*np.sin(2*np.pi*pitch*(115*t+147*ramp**2))*np.exp(-1.8*t)
        motor += .52*piston(t, rng)
        if role == "boot":
            for start, hz in ((.168, 915), (.254, 1372), (.367, 1825)):
                pulse = np.sin(2*np.pi*hz*t)*np.exp(-t*30)
                layer(motor, pulse, round(start*RATE), .17)
        y += stereo_like(motor, y)
    elif role in ("collapse", "critical"):
        low = band(rng.normal(size=len(t)), (38, 187))
        blast = .32*tremor(t, 39, 190, 34)*np.exp(-t*5.7)
        blast += at_level(low, .39) * np.exp(-t*2.5)
        for at in rng.uniform(.086, .95, size=4):
            layer(blast, piston(t, rng), int(at*RATE), .28)
        if role == "critical":
            # Let the impact lead. Two falling alternating tones stay present
            # above the metallic debris, then leave room for the recorded tail.
            blast *= .74
            for start, hz in ((.105, 682), (.456, 482), (.859, 682), (1.21, 482)):
                u = t[:int(.252*RATE)]
                phase = 2*np.pi*(.96 + .04*pitch)*(hz*u - 49*u*u)
                alarm = np.sin(phase) + .31*np.sin(2*phase) + .24*np.sin(3*phase)
                alarm *= .91 + .09*np.sin(2*np.pi*29*u)
                layer(blast, fade(alarm, .009, .039), int(start*RATE), .29)
        y += stereo_like(blast, y)
    elif role == "incinerator":
        corona = band(rng.normal(size=len(t)), (72, 1900))
        y += stereo_like(corona + .13*np.sin(2*np.pi*86*t + 4*np.sin(8*t)), y)
    else:
        raise ValueError(f"Unknown walker layer {role}")
    return encode(limited(fade(y, .00035, min(.014, t[-1]*.13)), target, min_rms=-21.6))


def droid_cue(seed: int, seconds: float, channels: int, kind: int) -> bytes:
    """Nonverbal alternates. No words from the suppressed lines enter the render."""
    rng = np.random.default_rng(seed)
    seconds = min(seconds, rng.uniform(.28, .89))
    t = np.arange(max(5280, round(RATE*seconds))) / RATE
    air = band(rng.normal(size=len(t)), (880, 5890))
    y = .18 * air * np.exp(-t*9)
    if kind == 0:
        for onset in (0., rng.uniform(.055, .16)):
            tick = tremor(t, rng.uniform(577, 1524), 618, 95)*np.exp(-t*88)
            layer(y, tick + .5*air*np.exp(-t*76), int(onset*RATE), .52)
    elif kind == 1:
        speed = rng.uniform(.77, 1.36)
        y += .65*piston(t*speed, rng)
        # Offset the valve return and vary the piston travel independently.
        delay = round(RATE * rng.uniform(.065, .43) * seconds)
        layer(y, piston(t*rng.uniform(.79, 1.53), rng), delay, rng.uniform(.18, .53))
    elif kind == 2:
        hz = rng.uniform(171, 359)
        ph = 2*np.pi*hz*(t + rng.uniform(-.34, .78)*t*t)
        width = seconds * rng.uniform(.36, .94)
        tone = .52*np.sin(ph) + .21*np.sin(rng.choice([2, 3, 4])*ph)
        pulse = np.sin(np.pi*np.minimum(1., t/width))**2
        layer(y, tone*pulse, round((seconds-width)*RATE*rng.random()), 1.)
    elif kind == 3:
        for start in (0., rng.uniform(.083, .22), rng.uniform(.23, .37)):
            f = rng.uniform(380, 1180)
            blip = np.sin(2*np.pi*f*t + 1.62*np.sin(2*np.pi*97*t)) * np.exp(-t*22)
            layer(y, blip, round(start*RATE), .45)
    elif kind == 4:
        glide = tremor(t, rng.uniform(230, 412), rng.uniform(440, 820), rng.uniform(7., 13.))
        pulse = np.sin(np.pi*np.minimum(1., t/(seconds*rng.uniform(.25, .73))))**2
        layer(y, (.31*glide + .13*glide**3)*pulse, round(len(y)*rng.uniform(0., .21)), 1.)
        layer(y, air*np.exp(-t*38), round(len(y)*rng.uniform(.42, .9)), .37)
    else:
        for start in np.cumsum(rng.uniform(.018, .078, size=4)):
            lock = np.sin(2*np.pi*rng.uniform(320, 686)*t)*np.exp(-t*44)
            layer(y, lock+.85*air*np.exp(-t*75), round(start*RATE), rng.uniform(.22, .57))
    y = fade(y, .0007, .021)
    y = y if channels == 1 else stereo_like(y, np.empty((0, 2)))
    y *= 10**(rng.uniform(-17.8, -14.2)/20) / max(true_peak(y), fft_true_peak(y))
    q = quantized(y)
    if not .1259 <= _pcm_peaks(q).max() <= .1995:
        raise ValueError("Droid cue outside the mastered range")
    return encode(q)


def repair_layer(x: np.ndarray, seed: int, *, energy: bool, mechanical: bool) -> bytes:
    """Rebuild muted parallel layers without bringing back a competing ballistic report."""
    rng = np.random.default_rng(seed)
    n = len(x)
    t = np.arange(n) / RATE
    hit = rng.uniform(.8, 1.15)
    noise = band(rng.normal(size=n), (590 if energy else 129, 6200))
    if mechanical:
        layer_sound = .57 * piston(t, rng) + .16 * noise * np.exp(-t*3.)
    else:
        z = tremor(t, hit*(291 if energy else 128), hit*2340, 37 if energy else 49)
        layer_sound = .56*z * np.exp(-t*(12 if energy else 17))
        layer_sound += .41*tremor(t, 82*hit, 177, 44) * np.exp(-t*17)
        layer_sound += .69*noise*np.exp(-t*19)
    # Key the low-level resonance to the real recorded tail. Keep micro-timing,
    # handedness and surface sound of the original mechanism.
    if rms_db(x) > -75:
        low = band(x, (95, 2870 if mechanical else 710), 2)
        base = at_level(low, .093) + at_level(x, .045)
    else:
        base = stereo_like(.16*noise*np.exp(-t*2.), x)
    y = base + stereo_like(layer_sound, x)
    # Don't normalize a long reverb tail as a second near-field shot.
    y = fade(y, .0004, min(.032, len(y)/RATE*.14))
    target = -17.9 + min(0., 10*math.log10(n/19200))
    return encode(limited(y, target, min_rms=-21.55))


def droid_machine(x: np.ndarray, seed: int, *, continuous: bool) -> bytes:
    """Vary mechanical duplicates without losing a warning or weapon transient."""
    rng = np.random.default_rng(seed)
    # Modulate the interior of the take, returning to zero at both ends.
    t = np.arange(len(x)) / RATE
    depth = rng.uniform(.0021, .0064)
    shift = depth*np.sin(2*np.pi*t*rng.uniform(1.72, 3.88))*np.sin(np.pi*t/t[-1])**2
    warp = t + shift
    y = np.interp(warp, t, x) if x.ndim == 1 else np.stack(
        [np.interp(warp, t, channel) for channel in x.T], axis=1)
    edge = band(rng.normal(size=len(t)), (820, 4970))
    y += stereo_like(.065*edge*np.sin(np.pi*t/t[-1]), x)
    if not continuous:
        y = fade(y, .0004, .015)
    return encode(limited(y, max(-19., min(-10., lufs(x) - .2))))


def transceiver(frames: int, seed: int) -> np.ndarray:
    """Nonverbal speaker-open, busy-channel and key-off sounds."""
    rng = np.random.default_rng(seed)
    t = np.arange(frames) / RATE
    hiss = band(rng.normal(size=frames), (420, 4240))
    y = .15*hiss + .3*hiss*np.exp(-t*34)
    y += .19*tremor(t, rng.uniform(990, 1610), 330, 112)*np.exp(-t*57)
    y += .16*np.sin(2*np.pi*1811*t)*np.exp(-t[::-1]*81)
    return limited(fade(y, .0006, .003), -19.)


def bridge_bed(frames: int, seed: int) -> np.ndarray:
    """A quiet stereo ship interior under the timed PA and pilot exchanges."""
    rng = np.random.default_rng(seed)
    t = np.arange(frames) / RATE
    phase = 2*np.pi*rng.uniform(46, 65)*t + .45*np.sin(1.6*t)
    rumble = .015*np.sin(phase) + .006*np.sin(phase*2.04)
    rumble += .004*np.sin(phase*4.55 + 8*np.sin(.48*t))
    y = np.empty((frames, 2))
    for ch in range(2):
        noise = band(rng.normal(size=frames), (61, 954), 2)
        y[:, ch] = rumble + .061*noise*(.82 + .26*np.sin(.75*t+ch))
    # Distant passing drives and a sparse console chirp. Voices stay centered.
    for pos in np.arange(2., t[-1], rng.uniform(7., 11.)):
        start = round(pos*RATE)
        u = np.arange(min(3*RATE, frames-start))/RATE
        motor = tremor(u, 87, rng.uniform(166, 274), 1.4)
        sweep = .022 * motor * np.sin(np.pi*u/3)**2
        pan = np.column_stack((u/3, 1-u/3))
        layer(y, sweep[:, None]*pan, start, 1.)
        ping = .01*np.sin(2*np.pi*987*u) * np.exp(-u*22.)
        layer(y[:, seed%2], ping, start, 1.)
    return fade(y, .11, .22)
