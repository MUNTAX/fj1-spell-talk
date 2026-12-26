#!/usr/bin/env python3
"""make_words.py のテスト: 合成した音声だけで、SampleSwap と同じ構成のフォルダを作って一括変換する"""
import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import wav2lpc as w  # noqa: E402


def vowel(f0, formants, secs=0.45, sr=8000):
    n = int(secs * sr)
    y = np.zeros(n)
    y[::int(sr / f0)] = 1.0
    for fc, bw in formants:
        r = np.exp(-np.pi * bw / sr)
        th = 2 * np.pi * fc / sr
        b1, b2 = 2 * r * np.cos(th), -r * r
        z = np.zeros(n)
        for i in range(n):
            z[i] = y[i] + (b1 * z[i - 1] if i > 0 else 0) + (b2 * z[i - 2] if i > 1 else 0)
        y = z
    env = np.minimum(1, np.minimum(np.arange(n), n - np.arange(n)) / 400)
    return 0.5 * y * env / np.max(np.abs(y))


def make(path, seed):
    f0 = 100 + (seed * 7) % 60
    f = [(300 + (seed * 53) % 500, 90), (1100 + (seed * 91) % 900, 110), (2500, 160)]
    w.write_wav(path, w.resample(vowel(f0, f), 8000, 44100), 44100)


tmp = tempfile.mkdtemp()
src = os.path.join(tmp, "Speak and Spell")
layout = {
    "ALPHABET": ["speak-and-spell-%s.wav" % c for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"],
    "WORDS": ["speak-and-spell-%s.wav" % n for n in
              ("ABOVE", "FOR", "FOUR", "TO", "TWO", "ONE", "COULDN_T", "ONE_AS_IN_ONE_WORD")],
    "OPERATING SYSTEM": ["speak-and-spell-%s.wav" % n for n in
                         ("CORRECT", "WRONG_TRY_AGAIN", "STARTUP_MELODY_1", "STARTUP_MELODY_2")],
}
seed = 0
for d, names in layout.items():
    os.makedirs(os.path.join(src, d))
    for n in names:
        seed += 1
        make(os.path.join(src, d, n), seed)

secret = os.path.join(tmp, "secret.txt")
open(secret, "w").write("# sample\nDAW edm, BPM\nFJONE=F,J,ONE   NOPE=N,O,P,E,QQ\nxyz=X,Y,ZZZ\n")
work = os.path.join(tmp, "work")
os.makedirs(work)
r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "make_words.py"), "--src", src,
                    "--secret-list", secret, "--listen", "listen"], cwd=work, capture_output=True, text=True)
print(r.stdout[-600:])
assert r.returncode == 0, r.stderr
text = open(os.path.join(work, "words.txt")).read()
lines = [l for l in text.splitlines() if l and not l.startswith("#")]
labels = [l.split(":")[0] for l in lines if not l.startswith("@")]

# 文字26 + 単語(FOURとTWOと長い読み上げは除外)
assert all(c in labels for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ")
for want in ("ABOVE", "FOR|FOUR", "TO|TWO|TOO", "ONE", "COULDN'T"):
    assert want in labels, (want, labels)
assert "FOUR" not in labels and "TWO" not in labels
assert not [l for l in labels if "AS IN" in l]
# システム音声は ! 付き、メロディーはLPCにせずWAVのまま
assert "!CORRECT" in labels and "!WRONG TRY AGAIN" in labels
assert not [l for l in labels if "MELODY" in l]
assert sorted(os.listdir(os.path.join(work, "melodies"))) == [
    "speak-and-spell-STARTUP_MELODY_1.wav", "speak-and-spell-STARTUP_MELODY_2.wav"]
# 略称: 小文字も受け付け、部品が足りないものは除く
assert "@category secret" in lines
i = lines.index("@category secret")
sec = lines[i + 1:lines.index("@category normal", i)]
assert sec == ["DAW:=D,A,W", "EDM:=E,D,M", "BPM:=B,P,M", "FJONE:=F,J,ONE"], sec
assert "NOPE" in r.stdout and "XYZ" in r.stdout
# 聞き比べのWAV
assert os.path.exists(os.path.join(work, "listen", "letters", "A.wav"))
# データ行はすべて16進で、アプリのパーサー形式
for l in lines:
    if l.startswith("@") or ":=" in l or l.startswith("!") and False:
        continue
    hx = l.split(":", 1)[1].strip()
    vals = [int(t, 16) for t in hx.split(",")]
    assert 5 < len(vals) < 600
# 文字が欠けていれば警告
os.remove(os.path.join(src, "ALPHABET", "speak-and-spell-Q.wav"))
r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "make_words.py"), "--src", src, "--out", "w2.txt"],
                   cwd=work, capture_output=True, text=True)
assert r.returncode == 0 and "警告: 次の文字がありません: Q" in r.stdout
# フォルダが違うときは分かりやすく失敗
r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "make_words.py"), "--src", tmp], cwd=work,
                   capture_output=True, text=True)
assert r.returncode != 0 and "ALPHABET" in r.stderr
print("make_words tests passed")
