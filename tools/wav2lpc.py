#!/usr/bin/env python3
"""
wav2lpc.py - WAV音声を TMS5100系のLPCデータへ変換する

出力は words.txt の1行形式:   LABEL: 0x45,0xAB,...
アプリ(fj1-spell-talk)の lpc.c と同じテーブル(lpc_tables.h)・ビット順で書くので、
変換結果はそのままアプリで再生できる。

使い方:
  python3 wav2lpc.py --label A A.wav                 # 1ファイル
  python3 wav2lpc.py --dir letters/ --out words.txt  # フォルダ内の *.wav を一括(ファイル名=ラベル)
  python3 wav2lpc.py --dir letters/ --listen out/    # 変換後の音(8kHz WAV)も書き出して試聴

主な調整:
  --chip tms5100|tms5110|tms5200|tms5220   既定tms5100（アプリの標準）
  --preemph 0.7     高域強調。大きいほど「ピーキー」で明瞭、小さいほど太い音
  --pitch-mode auto|keep|flat   auto=声の高さを --target-f0 に寄せる(既定) / keep=そのまま / flat=棒読み
  --target-f0 110   autoとflatの基準周波数(Hz)。TMS5100は約52〜195Hzしか出せない
  --vthresh 0.5     有声判定のしきい値。小さいと有声が増える

Copyright / License: GPL v2 or later（BrerDawg/ti_lpc 由来のテーブルを使用。THIRD_PARTY_NOTICES.md参照）
"""
import argparse
import os
import re
import struct
import sys

import numpy as np

FS = 8000
FRAME = 200                      # 25ms
KBITS = [5, 5, 4, 4, 4, 4, 4, 3, 3, 3]
KCOUNT = [32, 32, 16, 16, 16, 16, 16, 8, 8, 8]
INTERP_SHIFT = [3, 3, 3, 2, 2, 1, 1, 0]
ORDER = 10


# ------------------------------------------------------------------ テーブル

class Table:
    pass


def load_tables(path):
    text = open(path, encoding="utf-8").read()
    tables = {}
    for m in re.finditer(r"lpc_table_(\w+) = \{(.*?)\n\};", text, re.S):
        name, body = m.group(1), m.group(2)
        groups = [[int(v) for v in g.split(",") if v.strip()]
                  for g in re.findall(r"\{([^{}]*)\}", body)]
        if len(groups) < 13:
            raise ValueError("lpc_tables.h の形式が想定と違う: " + name)
        t = Table()
        t.name = name
        t.chirp = [c - 256 if c > 127 else c for c in groups[0]]
        t.energy = groups[1][:16]
        t.pitch_bits = 5 if name in ("tms5100", "tms5110") else 6
        t.pitch = groups[2][: 1 << t.pitch_bits]
        t.k = [groups[3 + i][: KCOUNT[i]] for i in range(10)]
        tables[name] = t
    return tables


# ------------------------------------------------------------------ デコーダー(lpc.cのPython版)

class Bits:
    def __init__(self, data):
        self.data = data
        self.n = len(data) * 8
        self.pos = 0
        self.over = False

    def get(self, n):
        v = 0
        for _ in range(n):
            p = self.pos
            bit = (self.data[p >> 3] >> (p & 7)) & 1 if p < self.n else 0
            v = (v << 1) | bit
            self.pos += 1
        if self.pos > self.n:
            self.over = True
        return v


class Synth:
    def __init__(self, tab):
        self.t = tab
        self.x = [0.0] * 10
        self.u = [0.0] * 11
        self.rng = 1
        self.pc = 0

    def gen(self, n, energy, period, k, out):
        t, x, u = self.t, self.x, self.u
        kk = [v / 512.0 for v in k]
        for _ in range(n):
            if period:
                if self.pc < 41:
                    s = (t.chirp[self.pc] / 256.0) * (energy / 256.0)
                else:
                    s = 0.0
                self.pc = 0 if self.pc >= period - 1 else self.pc + 1
            else:
                self.rng = (self.rng >> 1) ^ (0xB800 if self.rng & 1 else 0)
                s = (energy if self.rng & 1 else -energy) / 2048.0
            u[10] = s
            u[9] = u[10] - kk[9] * x[9]
            for j in range(8, -1, -1):
                u[j] = u[j + 1] - kk[j] * x[j]
            if u[0] > 1.0:
                u[0] = 1.0
            if u[0] < -1.0:
                u[0] = -1.0
            for j in range(9, 0, -1):
                x[j] = x[j - 1] + kk[j - 1] * u[j - 1]
            x[0] = u[0]
            out.append(u[0] * 1.5)


def decode(data, tab, interp=True, max_frames=4000):
    br = Bits(bytes(data))
    tgt = {"e": 0, "p": 0, "k": [0] * 10}
    syn = Synth(tab)
    out = []
    ending = -1
    first = True
    for _ in range(max_frames):
        cur = {"e": tgt["e"], "p": tgt["p"], "k": list(tgt["k"])}
        if ending < 0:
            ei = br.get(4)
            if br.over or ei == 15:
                ending = 2
                tgt = {"e": 0, "p": 0, "k": [0] * 10}
            elif ei == 0:
                tgt["e"] = 0
            else:
                tgt["e"] = tab.energy[ei]
                rep = br.get(1)
                tgt["p"] = tab.pitch[br.get(tab.pitch_bits)]
                if not rep:
                    for i in range(10):
                        if i >= 4 and tgt["p"] == 0:
                            tgt["k"][i] = 0
                        else:
                            tgt["k"][i] = tab.k[i][br.get(KBITS[i])]
                if br.over:
                    ending = 2
                    tgt = {"e": 0, "p": 0, "k": [0] * 10}
        if first:
            cur = {"e": tgt["e"], "p": tgt["p"], "k": list(tgt["k"])}
            first = False
        inhibit = (cur["e"] == 0 and tgt["e"] != 0) or (cur["p"] == 0 and tgt["p"] != 0)
        if not interp or inhibit:
            cur = {"e": tgt["e"], "p": tgt["p"], "k": list(tgt["k"])}
            syn.gen(FRAME, cur["e"], cur["p"], cur["k"], out)
        else:
            for sh in INTERP_SHIFT:
                cur["e"] += (tgt["e"] - cur["e"]) >> sh
                cur["p"] += (tgt["p"] - cur["p"]) >> sh
                for j in range(10):
                    cur["k"][j] += (tgt["k"][j] - cur["k"][j]) >> sh
                syn.gen(25, cur["e"], cur["p"], cur["k"], out)
        if ending > 0:
            ending -= 1
            if ending == 0:
                break
    return np.array(out, dtype=np.float64)


# ------------------------------------------------------------------ WAV入出力

def read_wav(path):
    b = open(path, "rb").read()
    if b[:4] != b"RIFF" or b[8:12] != b"WAVE":
        raise ValueError("WAVファイルではありません: " + path)
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack("<I", b[pos + 4:pos + 8])[0]
        body = b[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", body[:16])
            if fmt[0] == 0xFFFE and len(body) >= 26:
                fmt = (struct.unpack("<H", body[24:26])[0],) + fmt[1:]
        elif cid == b"data":
            data = body
        pos += 8 + size + (size & 1)
    if fmt is None or data is None:
        raise ValueError("fmt/data チャンクがありません: " + path)
    tag, ch, sr, _, _, bits = fmt
    if tag == 1 and bits == 8:
        x = (np.frombuffer(data, np.uint8).astype(np.float64) - 128) / 128
    elif tag == 1 and bits == 16:
        x = np.frombuffer(data[: len(data) // 2 * 2], "<i2").astype(np.float64) / 32768
    elif tag == 1 and bits == 24:
        n = len(data) // 3
        a = np.frombuffer(data[: n * 3], np.uint8).reshape(n, 3).astype(np.int32)
        v = a[:, 0] | (a[:, 1] << 8) | (a[:, 2] << 16)
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v.astype(np.float64) / (1 << 23)
    elif tag == 1 and bits == 32:
        x = np.frombuffer(data[: len(data) // 4 * 4], "<i4").astype(np.float64) / 2 ** 31
    elif tag == 3 and bits == 32:
        x = np.frombuffer(data[: len(data) // 4 * 4], "<f4").astype(np.float64)
    elif tag == 3 and bits == 64:
        x = np.frombuffer(data[: len(data) // 8 * 8], "<f8").astype(np.float64)
    else:
        raise ValueError("未対応のWAV形式 tag=%d bits=%d: %s" % (tag, bits, path))
    if ch > 1:
        x = x[: len(x) // ch * ch].reshape(-1, ch).mean(axis=1)
    return x, sr


def write_wav(path, x, sr=FS):
    x = np.clip(np.asarray(x), -1, 1)
    pcm = (x * 32767).astype("<i2").tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt ")
        f.write(struct.pack("<IHHIIHH", 16, 1, 1, sr, sr * 2, 2, 16))
        f.write(b"data" + struct.pack("<I", len(pcm)) + pcm)


def resample(x, sr, target=FS):
    if sr == target:
        return x.copy()
    pad = int(0.05 * sr)                      # 周期境界の回り込みを避ける
    xp = np.concatenate([np.zeros(pad), x, np.zeros(pad)])
    n_new = int(round(len(xp) * target / sr))
    spec = np.fft.rfft(xp)
    m = n_new // 2 + 1
    spec2 = np.zeros(m, dtype=complex)
    k = min(m, len(spec))
    spec2[:k] = spec[:k]
    if n_new < len(xp):                       # 間引き: ナイキストを半減
        spec2[-1] *= 0.5
    y = np.fft.irfft(spec2, n_new) * (n_new / len(xp))
    p = int(round(pad * target / sr))
    return y[p:len(y) - p] if len(y) > 2 * p else y


# ------------------------------------------------------------------ 分析

def levinson(r, order):
    a = np.zeros(order + 1)
    a[0] = 1.0
    e = r[0]
    ks = []
    for i in range(1, order + 1):
        acc = r[i] + sum(a[j] * r[i - j] for j in range(1, i))
        k = -acc / e if e > 0 else 0.0
        k = max(-0.995, min(0.995, k))
        new = a.copy()
        for j in range(1, i):
            new[j] = a[j] + k * a[i - j]
        new[i] = k
        a = new
        e *= (1 - k * k)
        ks.append(k)
    return ks


def lowpass_fir(x, cutoff=1000.0, taps=41):
    n = np.arange(taps) - (taps - 1) / 2
    h = np.sinc(2 * cutoff / FS * n) * np.hamming(taps)
    h /= h.sum()
    return np.convolve(x, h, mode="same")


def segment(sig, center, length):
    lo = center - length // 2
    seg = np.zeros(length)
    a, b = max(lo, 0), min(lo + length, len(sig))
    if b > a:
        seg[a - lo:b - lo] = sig[a:b]
    return seg


def detect_pitch(lp, center, vthresh, rms_floor):
    """正規化自己相関(NCCF)でピッチ周期(サンプル数)を求める。無声は0を返す"""
    seg = segment(lp, center, 600)
    if np.sqrt(np.mean(seg[180:420] ** 2)) < rms_floor:
        return 0, 0.0
    n = 240
    lags = np.arange(30, 171)
    best = np.zeros(len(lags))
    for i, L in enumerate(lags):
        s0 = 180 - L // 2                              # 窓を中心の前後に対称に置く
        a = seg[s0:s0 + n]
        b = seg[s0 + L:s0 + L + n]
        den = np.sqrt(np.dot(a, a) * np.dot(b, b))
        best[i] = np.dot(a, b) / den if den > 0 else 0.0
    peak = best.max()
    if peak < vthresh:
        return 0, float(peak)
    ok = [i for i in range(1, len(best) - 1)
          if best[i] >= best[i - 1] and best[i] >= best[i + 1] and best[i] >= 0.9 * peak]
    i = ok[0] if ok else int(best.argmax())
    return int(lags[i]), float(best[i])


def nearest_index(values, v, start=0):
    return min(range(start, len(values)), key=lambda i: abs(values[i] - v))


def unit_rms(tab, period, kdeq):
    """energy=1 で定常合成したときの出力RMS（エネルギーに比例するので較正に使う）"""
    s = Synth(tab)
    out = []
    s.gen(FRAME, 1, period, kdeq, out)            # 立ち上がり
    out = []
    s.gen(FRAME, 1, period, kdeq, out)
    a = np.array(out)
    return float(np.sqrt(np.mean(a * a))) + 1e-12


def encode(x, tab, a):
    x = x - np.mean(x)
    peak = np.max(np.abs(x)) or 1.0
    x = x / peak
    # 前後の無音を削る
    env = np.convolve(np.abs(x), np.ones(80) / 80, mode="same")
    idx = np.where(env > a.trim)[0]
    if len(idx) == 0:
        raise ValueError("無音のようです")
    lo, hi = max(idx[0] - 160, 0), min(idx[-1] + 160, len(x))
    x = x[lo:hi]
    pre = x.copy()
    pre[1:] -= a.preemph * x[:-1]
    lp = lowpass_fir(x)
    nfr = int(np.ceil(len(x) / FRAME))
    align = int(a.align * FRAME)
    rms_floor = 0.02

    frames = []
    for f in range(nfr):
        c = f * FRAME + align
        seg = segment(pre, c, 256) * np.hamming(256)
        r = np.array([np.dot(seg[:256 - i], seg[i:]) for i in range(ORDER + 1)])
        lagw = np.exp(-0.5 * (2 * np.pi * 60.0 / FS * np.arange(ORDER + 1)) ** 2)
        r = r * lagw
        r[0] = r[0] * 1.0001 + 1e-9
        ks = levinson(r, ORDER)
        lag, nccf = detect_pitch(lp, c, a.vthresh, rms_floor)
        # このフレーム自体の(強調後)RMS
        fseg = segment(pre, f * FRAME + FRAME // 2 + (align - FRAME // 2) // 2, FRAME)
        frames.append({"k": ks, "lag": lag, "rms": float(np.sqrt(np.mean(fseg ** 2)))})

    # 有声の孤立点を除く / ピッチの3点メディアン
    lags = [fr["lag"] for fr in frames]
    for i in range(nfr):
        if lags[i] and (i == 0 or not lags[i - 1]) and (i == nfr - 1 or not lags[i + 1]):
            frames[i]["lag"] = 0
    lags = [fr["lag"] for fr in frames]
    for i in range(1, nfr - 1):
        if lags[i] and lags[i - 1] and lags[i + 1]:
            frames[i]["lag"] = sorted((lags[i - 1], lags[i], lags[i + 1]))[1]
    voiced = [fr["lag"] for fr in frames if fr["lag"]]
    pmin = min(p for p in tab.pitch if p)
    pmax = max(tab.pitch)
    med = float(np.median(voiced)) if voiced else 0.0
    target_p = FS / a.target_f0
    for fr in frames:
        p = fr["lag"]
        if not p:
            fr["pidx"] = 0
            continue
        if a.pitch_mode == "flat":
            p = target_p
        elif a.pitch_mode == "auto" and med:
            p = target_p * (p / med) ** a.pitch_range
        p = max(pmin, min(pmax, p))
        fr["pidx"] = nearest_index(tab.pitch, p, 1)

    # K量子化 → エネルギー較正
    for fr in frames:
        n_k = 10 if fr["pidx"] else 4
        fr["kidx"] = []
        for i in range(n_k):
            fr["kidx"].append(nearest_index(tab.k[i], fr["k"][i] * 512))
        kdeq = [tab.k[i][fr["kidx"][i]] if i < n_k else 0 for i in range(10)]
        period = tab.pitch[fr["pidx"]]
        fr["need"] = fr["rms"] / unit_rms(tab, period, kdeq)
    emax = float(max(tab.energy))
    peak_need = max(fr["need"] for fr in frames)
    scale = (emax * a.headroom / peak_need) if (a.boost or peak_need > emax) and peak_need > 0 else 1.0
    pos = [(i, e) for i, e in enumerate(tab.energy[:15]) if e > 0]
    for fr in frames:
        need = fr["need"] * scale
        if need < a.silence_energy:
            fr["eidx"] = 0
        else:
            fr["eidx"] = min(pos, key=lambda ie: abs(np.log(ie[1]) - np.log(need)))[0]

    # 隣のフレームとほぼ同じKなら前のKを使い回す(repeatビット)。データが小さくなる
    prev_k = None
    for fr in frames:
        if fr["eidx"] == 0:
            continue
        voiced = fr["pidx"] != 0
        if (prev_k is not None and prev_k[0] == voiced and a.repeat_tol >= 0 and
                max(abs(p - q) for p, q in zip(prev_k[1], fr["kidx"])) <= a.repeat_tol):
            fr["kidx"] = list(prev_k[1])
            n_k = 10 if voiced else 4
            kdeq = [tab.k[i][fr["kidx"][i]] if i < n_k else 0 for i in range(10)]
            need = fr["rms"] / unit_rms(tab, tab.pitch[fr["pidx"]], kdeq) * scale
            fr["eidx"] = 0 if need < a.silence_energy else min(
                pos, key=lambda ie: abs(np.log(ie[1]) - np.log(need)))[0]
        if fr["eidx"]:
            prev_k = (voiced, list(fr["kidx"]))

    # ビット列
    bits = []

    def put(v, n):
        for b in range(n - 1, -1, -1):
            bits.append((v >> b) & 1)

    prev = None                                    # 直前の発話フレームの (voiced, kidx)
    stats = {"frames": nfr, "silent": 0, "repeat": 0, "voiced": 0}
    for fr in frames:
        if fr["eidx"] == 0:
            put(0, 4)
            stats["silent"] += 1
            continue
        put(fr["eidx"], 4)
        voiced = fr["pidx"] != 0
        rep = prev is not None and prev[0] == voiced and prev[1] == fr["kidx"]
        put(1 if rep else 0, 1)
        put(fr["pidx"], tab.pitch_bits)
        if not rep:
            for i, ki in enumerate(fr["kidx"]):
                put(ki, KBITS[i])
        else:
            stats["repeat"] += 1
        stats["voiced"] += 1 if voiced else 0
        prev = (voiced, fr["kidx"])
    put(15, 4)                                     # 停止フレーム
    out = bytearray((len(bits) + 7) // 8)
    for i, b in enumerate(bits):
        if b:
            out[i >> 3] |= 1 << (i & 7)
    stats.update(bytes=len(out), seconds=nfr * 0.025, scale=scale, median_period=med)
    return bytes(out), x, stats


# ------------------------------------------------------------------ 評価

def log_spectral_distance(ref, test, floor=0.05):
    n = min(len(ref), len(test))
    ref, test = ref[:n], test[:n]
    w = np.hanning(256)
    pk = np.max(np.abs(ref)) or 1.0
    ds = []
    for s in range(0, n - 256, 100):
        a, b = ref[s:s + 256] * w, test[s:s + 256] * w
        if np.sqrt(np.mean(a * a)) < floor * pk * 0.5:
            continue
        A = 20 * np.log10(np.abs(np.fft.rfft(a))[8:112] + 1e-6)
        B = 20 * np.log10(np.abs(np.fft.rfft(b))[8:112] + 1e-6)
        A, B = A - A.mean(), B - B.mean()               # 音量差は無視
        ds.append(np.sqrt(np.mean((A - B) ** 2)))
    return float(np.mean(ds)) if ds else float("nan")


def to_hex_line(label, data):
    return "%s: %s" % (label, ",".join("0x%02X" % b for b in data))


def convert_file(path, label, tab, a, listen=None):
    x, sr = read_wav(path)
    x8 = resample(x, sr)
    data, xt, st = encode(x8, tab, a)
    dec = decode(data, tab, interp=True)
    d = log_spectral_distance(xt / (np.max(np.abs(xt)) or 1), dec / (np.max(np.abs(dec)) or 1))
    if listen:
        os.makedirs(listen, exist_ok=True)
        write_wav(os.path.join(listen, label.replace(" ", "_") + ".wav"), dec / (np.max(np.abs(dec)) or 1) * 0.9)
        write_wav(os.path.join(listen, label.replace(" ", "_") + "_orig.wav"), xt / (np.max(np.abs(xt)) or 1) * 0.9)
    print("%-12s %3d bytes %.2fs  有声%2d/%2d  repeat%2d  LSD %.1f dB  scale %.2f" %
          (label, st["bytes"], st["seconds"], st["voiced"], st["frames"], st["repeat"], d, st["scale"]),
          file=sys.stderr)
    if st["bytes"] > 4000:
        print("  警告: データが大きすぎます(アプリの上限4096バイト)", file=sys.stderr)
    return to_hex_line(label, data)


def main(argv=None):
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="WAV -> TMS5100系 LPC(16進)変換")
    ap.add_argument("wav", nargs="*", help="入力WAV")
    ap.add_argument("--label", help="1ファイル指定時のラベル（A〜Z1文字なら文字キーの音声になる）")
    ap.add_argument("--dir", help="WAVフォルダ。ファイル名(拡張子なし)がラベルになる")
    ap.add_argument("--out", help="出力ファイル(words.txt形式)。省略時は標準出力")
    ap.add_argument("--listen", help="変換後と元の8kHz WAVを書き出すフォルダ")
    ap.add_argument("--chip", default="tms5100", choices=["tms5100", "tms5110", "tms5200", "tms5220"])
    ap.add_argument("--tables", default=os.path.join(here, "..", "lpc_tables.h"))
    ap.add_argument("--preemph", type=float, default=0.7)
    ap.add_argument("--pitch-mode", default="auto", choices=["auto", "keep", "flat"])
    ap.add_argument("--target-f0", type=float, default=110.0)
    ap.add_argument("--pitch-range", type=float, default=1.0, help="autoでの抑揚の強さ(0=平坦,1=元のまま)")
    ap.add_argument("--vthresh", type=float, default=0.5)
    ap.add_argument("--align", type=float, default=0.7, help="分析窓の中心位置(フレーム内0..1)")
    ap.add_argument("--trim", type=float, default=0.02, help="前後の無音を削るしきい値")
    ap.add_argument("--headroom", type=float, default=0.8)
    ap.add_argument("--silence-energy", type=float, default=0.7)
    ap.add_argument("--repeat-tol", type=int, default=1, help="Kの指数差がこれ以下なら前のフレームを使い回す(-1で無効)")
    ap.add_argument("--strip-prefix", default="speak-and-spell-,speak-n-spell-",
                    help="ファイル名の先頭から取り除く文字列(カンマ区切り、大小文字無視)")
    ap.add_argument("--label-prefix", default="", help="ラベルの先頭に付ける文字。システム音声は '!' を指定(出題に入らない)")
    ap.add_argument("--skip", default="", help="この正規表現にラベルが一致するファイルは変換しない 例: '_AS_IN_|MELODY'")
    ap.add_argument("--no-boost", dest="boost", action="store_false")
    a = ap.parse_args(argv)

    tables = load_tables(a.tables)
    tab = tables[a.chip]
    jobs = []
    if a.dir:
        for name in sorted(os.listdir(a.dir)):
            if name.lower().endswith(".wav"):
                base = os.path.splitext(name)[0]
                for pre in [x for x in a.strip_prefix.split(",") if x]:
                    if base.lower().startswith(pre.lower()):
                        base = base[len(pre):]
                        break
                base = re.sub(r"(?i)n_t$", "n't", base)          # COULDN_T -> COULDN'T
                label = re.sub(r"[_]+", " ", base).strip().upper()
                if a.skip and re.search(a.skip, base.upper()):
                    print("スキップ: %s" % name)
                    continue
                jobs.append((os.path.join(a.dir, name), a.label_prefix + label))
    for p in a.wav:
        jobs.append((p, (a.label or os.path.splitext(os.path.basename(p))[0]).upper()))
    if not jobs:
        ap.error("WAVファイルか --dir を指定してください")
    lines = ["# wav2lpc.py で生成 (chip=%s)" % a.chip, "@chip " + a.chip]
    for path, label in jobs:
        try:
            lines.append(convert_file(path, label, tab, a, a.listen))
        except Exception as e:                                  # 1つ失敗しても続ける
            print("失敗 %s: %s" % (path, e), file=sys.stderr)
    text = "\n".join(lines) + "\n"
    if a.out:
        open(a.out, "w", encoding="utf-8").write(text)
        print("書き出し: %s (%d件)" % (a.out, len(lines) - 2), file=sys.stderr)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
