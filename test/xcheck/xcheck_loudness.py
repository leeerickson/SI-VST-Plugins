#!/usr/bin/env python3
"""Independent check of SI Leveler's loudness against pyloudnorm (ITU-R BS.1770-4).

1. The meter: steady test signals at three sample rates, read by SI Leveler's meter and by
   pyloudnorm. They must agree within 0.1 LU, including signals that test the K-weighting curve
   (40 Hz, 1 kHz, 10 kHz) and uncorrelated stereo.
2. The leveler: songs at very different levels go through SI Leveler; pyloudnorm measures the
   output, which must land within 0.7 LU of the target.

Run: python3 test/xcheck/xcheck_loudness.py <path to kmeter_cli>
Needs numpy and pyloudnorm (pip install numpy pyloudnorm).
"""
import os, subprocess, sys, tempfile
import numpy as np
import pyloudnorm as pyln

cli = sys.argv[1] if len(sys.argv) > 1 else "./bin-xcheck-kmeter"
fails = 0

def check(ok, what, v):
    global fails
    print(f"[{'PASS' if ok else 'FAIL'}] {what:<64} {v:8.3f}")
    if not ok:
        fails += 1

def write(x, path):
    np.asarray(x, dtype=np.float32).reshape(-1).tofile(path)

def ours(x, fs):
    with tempfile.NamedTemporaryFile(suffix=".f32", delete=False) as f:
        p = f.name
    write(x, p)
    out = subprocess.run([cli, "meter", p, str(fs)], capture_output=True, text=True, check=True).stdout
    os.unlink(p)
    return float(out)

def theirs(x, fs):
    return pyln.Meter(fs).integrated_loudness(np.asarray(x, dtype=np.float64))

rng = np.random.default_rng(1)

def pink(n):
    w = rng.standard_normal(n)
    f = np.fft.rfft(w)
    k = np.arange(len(f)); k[0] = 1
    return np.fft.irfft(f / np.sqrt(k), n)

def tone(fs, n, f, amp):
    t = np.arange(n) / fs
    return amp * np.sin(2 * np.pi * f * t)

for fs in (44100, 48000, 96000):
    n = int(fs * 4)
    sigs = {
        "pink noise, stereo": np.stack([pink(n), pink(n)], 1),
        "1 kHz sine, both channels": np.stack([tone(fs, n, 1000, 0.3)] * 2, 1),
        "40 Hz sine (K-weighting low end)": np.stack([tone(fs, n, 40, 0.5)] * 2, 1),
        "10 kHz sine (K-weighting high shelf)": np.stack([tone(fs, n, 10000, 0.2)] * 2, 1),
        "uncorrelated noise L/R": np.stack([rng.standard_normal(n) * 0.05, rng.standard_normal(n) * 0.1], 1),
    }
    for name, x in sigs.items():
        x = x / np.max(np.abs(x)) * 0.5
        a, b = ours(x, fs), theirs(x, fs)
        check(abs(a - b) < 0.1, f"meter vs pyloudnorm, {name}, {fs} Hz (LU)", a - b)

# the leveler, end to end
fs = 48000
def song(level_db, sec=40):
    n = fs * sec
    t = np.arange(n) / fs
    x = np.zeros(n)
    for f in (110, 220, 330, 440, 660):
        x += np.sin(2 * np.pi * f * t + f) / (f / 110)
    x += 0.3 * pink(n) / np.std(pink(n))
    env = 0.6 + 0.4 * np.sin(2 * np.pi * t / 7.0) ** 2          # verses and choruses
    x *= env
    x = np.stack([x, np.roll(x, 37)], 1)
    x *= 10 ** ((level_db - theirs(x, fs)) / 20)
    return x

for lvl in (-30.0, -20.0, -9.0):
    for target in (-14.0, -18.0):
        x = song(lvl)
        with tempfile.TemporaryDirectory() as d:
            pi, po = os.path.join(d, "in.f32"), os.path.join(d, "out.f32")
            write(x, pi)
            subprocess.run([cli, "level", pi, po, str(fs), str(target)], check=True)
            y = np.fromfile(po, dtype=np.float32).reshape(-1, 2)
        settled = y[fs * 15:]                                       # after it has settled
        got = theirs(settled, fs)
        if target - lvl > 12:
            check(abs(got - (lvl + 12)) < 1.0, f"leveler: {lvl:.0f} LUFS song, max boost holds at +12 (LUFS)", got)
        else:
            check(abs(got - target) < 0.7, f"leveler: {lvl:.0f} LUFS song to {target:.0f} LUFS (pyloudnorm reads)", got)

print(f"\n{'ALL TESTS PASSED' if not fails else 'SOME TESTS FAILED'} ({fails} failures)")
sys.exit(1 if fails else 0)
