#!/usr/bin/env python3
"""wav2lpc.py のテスト: C版デコーダーとの一致、往復変換、合成音声、CLI"""
import ctypes
import os
import re
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, HERE)
import wav2lpc as w  # noqa: E402

tables = w.load_tables(os.path.join(ROOT, "lpc_tables.h"))
tab = tables["tms5100"]

tmp = tempfile.mkdtemp()
so = os.path.join(tmp, "liblpc.so")
subprocess.check_call(["gcc", "-shared", "-fPIC", "-O2", "-I" + ROOT, "-o", so,
                       os.path.join(ROOT, "lpc.c"), "-lm"])
lib = ctypes.CDLL(so)
lib.lpc_decode.restype = ctypes.c_size_t
lib.lpc_decode.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_size_t,
                           ctypes.POINTER(ctypes.c_float), ctypes.c_size_t]
lib.lpc_set_interpolation.argtypes = [ctypes.c_int]


def c_decode(data, chip=0, interp=1):
    lib.lpc_set_interpolation(interp)
    buf = (ctypes.c_float * 80000)()
    n = lib.lpc_decode(chip, bytes(data), len(data), buf, 80000)
    return np.frombuffer(buf, dtype=np.float32, count=n).astype(np.float64)


class A:  # CLIの既定値
    preemph = 0.0; pitch_mode = "keep"; target_f0 = 110.0; pitch_range = 1.0; vthresh = 0.5
    align = 0.7; repeat_tol = 1; trim = 0.02; headroom = 0.8; silence_energy = 0.7; boost = True


def vowel(f0, formants, secs=0.5, sr=8000):
    n = int(secs * sr)
    ex = np.zeros(n)
    ex[::int(sr / f0)] = 1.0
    y = ex
    for fc, bw in formants:
        r = np.exp(-np.pi * bw / sr)
        th = 2 * np.pi * fc / sr
        b1, b2 = 2 * r * np.cos(th), -r * r
        z = np.zeros(n)
        for i in range(n):
            z[i] = y[i] + (b1 * z[i - 1] if i > 0 else 0) + (b2 * z[i - 2] if i > 1 else 0)
        y = z
    env = np.minimum(1, np.minimum(np.arange(n), n - np.arange(n)) / 400)
    return y * env / np.max(np.abs(y))

def peak_freqs(sig, nfft=1024):
    spec = np.abs(np.fft.rfft(sig[len(sig) // 3: len(sig) // 3 + 1024] * np.hanning(1024), nfft))
    return spec

# 実際の音声データは使わず、合成した母音をエンコードして試験用のLPCデータを作る
words = []
for label, f0, fm in (("AH", 120.0, [(750, 90), (1150, 110), (2600, 160)]),
                      ("EE", 140.0, [(300, 70), (2300, 120), (3000, 180)]),
                      ("OO", 110.0, [(350, 70), (800, 90), (2500, 160)]),
                      ("IH", 130.0, [(420, 80), (1900, 110), (2650, 170)]),
                      ("AE", 150.0, [(650, 90), (1700, 110), (2500, 160)])):
    enc, _, _ = w.encode(vowel(f0, fm), tab, A)
    words.append((label, bytes(enc)))
assert len(words) == 5

# 1) Python版デコーダーとC版デコーダーが一致する
for label, data in words:
    for interp in (1, 0):
        a, b = w.decode(data, tab, bool(interp)), c_decode(data, 0, interp)
        assert len(a) == len(b), (label, len(a), len(b))
        err = np.max(np.abs(a - b))
        assert err < 2e-3, (label, interp, err)
print("1) Python/C decoder match: OK")

# 2) 往復: 合成母音のLPCデータをデコード→再エンコード→再デコード。別の音との距離より十分近い
res = []
for label, data in words:
    src = c_decode(data)
    enc, xt, st = w.encode(src, tab, A)
    dec = w.decode(enc, tab)
    near = w.log_spectral_distance(xt / np.max(np.abs(xt)), dec / np.max(np.abs(dec)))
    others = [c_decode(d) for l, d in words if l != label]
    far = np.mean([w.log_spectral_distance(xt / np.max(np.abs(xt)), o / np.max(np.abs(o))) for o in others])
    res.append((label, near, far, len(data), len(enc)))
    print("   %-11s 往復LSD %.1f dB / 別単語との距離 %.1f dB / %d→%d bytes" % (label, near, far, len(data), len(enc)))
    assert near < far - 1.5, label
    assert near < 9.0, label
    assert 0.6 < len(enc) / len(data) < 1.8, label
print("2) round trip: OK")

# 3) 合成した母音(基本周波数200Hz→autoで110Hz付近へ)でピッチ・フォルマントが保たれる
for f0 in (110.0, 200.0):
    v = vowel(f0, [(700, 90), (1200, 110), (2600, 160)])
    class B(A):
        pitch_mode = "auto"; preemph = 0.5
    enc, xt, st = w.encode(v, tab, B)
    dec = w.decode(enc, tab)
    # デコード音のピッチ(自己相関)
    seg = dec[len(dec) // 3: len(dec) // 3 + 800]
    seg = seg - seg.mean()
    ac = np.correlate(seg, seg, "full")[len(seg) - 1:]
    lag = 30 + int(np.argmax(ac[30:170]))
    f_dec = 8000 / lag
    print("   vowel f0=%.0f → decoded f0≈%.0f Hz, median period %.0f, %d bytes" % (f0, f_dec, st["median_period"], st["bytes"]))
    assert 90 < f_dec < 135, f_dec
    # スペクトル包絡: 700Hz付近のピークが 4kHz付近より十分強い
    sp = peak_freqs(dec)
    fr = np.fft.rfftfreq(1024, 1 / 8000)
    low = sp[(fr > 500) & (fr < 1000)].max()
    hi = sp[(fr > 3500)].max()
    assert low > 4 * hi, (low, hi)
print("3) synthetic vowel: OK")

# 4) 無声音(ノイズ)は無声フレームとして符号化される
rng = np.random.RandomState(1)
noise = rng.randn(4000)
noise = np.convolve(noise, np.ones(3) / 3, "same")
noise *= np.minimum(1, np.minimum(np.arange(4000), 4000 - np.arange(4000)) / 300)
enc, xt, st = w.encode(noise, tab, A)
assert st["voiced"] <= 2, st
print("4) noise → unvoiced (voiced=%d/%d): OK" % (st["voiced"], st["frames"]))

# 5) CLI: WAV入出力と出力形式。アプリのパーサー(lpc_parse_hex)で読める
v = vowel(130.0, [(500, 80), (1500, 100), (2500, 150)])
wavdir = os.path.join(tmp, "letters"); os.makedirs(wavdir)
for name in ("A", "B", "your_score"):
    w.write_wav(os.path.join(wavdir, name + ".wav"), v * 0.5, 16000 if name == "B" else 8000) if False else None
# 16kHz/44.1kHz/8kHzの3種を作る
def tone_wav(path, sr):
    sig = vowel(130.0, [(500, 80), (1500, 100), (2500, 150)], sr=8000)
    up = w.resample(sig, 8000, sr)
    w.write_wav(path, up * 0.5, sr)
tone_wav(os.path.join(wavdir, "A.wav"), 8000)
tone_wav(os.path.join(wavdir, "B.wav"), 44100)
tone_wav(os.path.join(wavdir, "your_score.wav"), 48000)
out_txt = os.path.join(tmp, "words.txt")
listen = os.path.join(tmp, "listen")
subprocess.check_call([sys.executable, "-I", os.path.join(HERE, "wav2lpc.py"), "--dir", wavdir,
                       "--out", out_txt, "--listen", listen], stderr=subprocess.DEVNULL)
lines = [l for l in open(out_txt).read().splitlines() if l and not l.startswith("#")]
assert lines[0] == "@chip tms5100"
labels = [l.split(":")[0] for l in lines[1:]]
assert labels == ["A", "B", "YOUR SCORE"], labels
assert os.path.exists(os.path.join(listen, "A.wav")) and os.path.exists(os.path.join(listen, "YOUR_SCORE_orig.wav"))
for l in lines[1:]:
    hx = l.split(":", 1)[1]
    data = bytes(int(t, 16) for t in hx.split(","))
    assert 10 < len(data) < 400
    n = len(c_decode(data))
    assert 0.3 * 8000 < n < 1.2 * 8000
print("5) CLI / resample (8k,44.1k,48k) / output format: OK")

# 6) 入力の異常: 無音は失敗として報告され、他は続行
silent = os.path.join(wavdir, "Z.wav")
w.write_wav(silent, np.zeros(8000), 8000)
r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "wav2lpc.py"), "--dir", wavdir, "--out", out_txt],
                   capture_output=True, text=True)
assert r.returncode == 0 and "失敗" in r.stderr and "Z" in r.stderr
assert "A:" in open(out_txt).read()
print("6) silent input reported, others continue: OK")
print("wav2lpc tests passed")
