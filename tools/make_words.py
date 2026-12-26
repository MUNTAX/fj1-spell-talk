#!/usr/bin/env python3
"""
make_words.py - SampleSwap の Speak and Spell フォルダから、アプリ用の音声データ一式を作る

    python3 tools/make_words.py --src "<...>/Speak and Spell"
    python3 tools/make_words.py --src "<...>/Speak and Spell" --secret-list secret_list.txt

入力(--src の下に次のフォルダが必要。NUMBERS と CIRCUITBENT は使わない):
    ALPHABET/           speak-and-spell-A.wav ... Z.wav            -> 文字キーの読み上げ
    WORDS/              speak-and-spell-ABOVE.wav ...              -> 出題する単語
    OPERATING SYSTEM/   speak-and-spell-CORRECT.wav ...            -> システム音声(出題に入らない)
                        speak-and-spell-STARTUP_MELODY_1.wav ...   -> 起動・終了のメロディー(WAVのまま使う)

出力(カレントディレクトリ。--out / --melodies で変更):
    words.txt           アプリが起動時に(ビルド時に埋め込んで)読む音声データ
    melodies/           メロディーのWAV(ビルド時に48kHzへ変換して埋め込む)
    listen/             --listen を付けたときだけ。変換前後の聞き比べ用WAV

--secret-list を付けると、略称リストから SECRET モードの出題も words.txt に書く。
    書式(空白・カンマ・改行区切り。# から行末はコメント):
        DAW EDM BPM          3文字などの略称。1文字ずつ、A〜Z の読み上げをつなぐ
        FJONE=F,J,ONE        読み方を明示する(部品は A〜Z の文字か、登録済みの語のラベル)

必要なもの: Python 3 と numpy(wav2lpc.py が使う)。
Copyright / License: GPL v2 or later(FJ1 Spell Talk の一部)
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
WAV2LPC = os.path.join(HERE, "wav2lpc.py")

# 同じ発音の別の綴り: 先頭が表示する正解、あとは別解としても正解にする。
# (FOUR と TWO は、FOR と TO と同じ発音なので、単語として変換せずに別解にする)
ALIASES = {
    "FOR": ["FOUR"],
    "TO": ["TWO", "TOO"],
}
SKIP_WORDS = r"_AS_IN_|^FOUR$|^TWO$"       # 長い読み上げ(…AS IN…)と、別解に回す語
SKIP_SYSTEM = r"MELODY"                     # メロディーはLPCにせず、WAVのまま使う


def folder(src, name):
    path = os.path.join(src, name)
    if not os.path.isdir(path):
        sys.exit("フォルダが見つかりません: %s\n  --src には、ALPHABET・WORDS・OPERATING SYSTEM が入ったフォルダを指定してください。" % path)
    return path


def convert(directory, extra, listen):
    """wav2lpc.py でフォルダを変換し、データ行(ラベル: 16進)だけを返す"""
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "out.txt")
        cmd = [sys.executable, "-I", WAV2LPC, "--dir", directory, "--out", out] + extra
        if listen:
            cmd += ["--listen", listen]
        r = subprocess.run(cmd)
        if r.returncode != 0 or not os.path.exists(out):
            sys.exit("変換に失敗しました: " + directory)
        with open(out, encoding="utf-8") as f:
            return [l.rstrip("\n") for l in f if l.strip() and not l.startswith(("#", "@"))]


def apply_aliases(lines):
    out = []
    for line in lines:
        label, rest = line.split(":", 1)
        if label.strip() in ALIASES:
            label = "|".join([label.strip()] + ALIASES[label.strip()])
        out.append("%s:%s" % (label, rest))
    return out


def secret_lines(path, known):
    """略称リストから '@category secret' の区画を作る。known は登録済みのラベルの集合"""
    entries = []
    for raw in open(path, encoding="utf-8"):
        raw = raw.split("#", 1)[0]
        for tok in raw.split():
            if "=" in tok:                       # LABEL=A,B,C はそのまま1項目
                entries.append(tok)
            else:                                # 略称はカンマ区切りでも書ける
                entries.extend(t for t in tok.split(",") if t)
    out, seen, bad = [], set(), []
    for tok in entries:
        if "=" in tok:
            label, parts = tok.split("=", 1)
            parts = [p for p in parts.split(",") if p]
        else:
            label, parts = tok, list(tok)
        label = label.upper()
        if not label or label in seen:
            continue
        missing = [p for p in parts if p.upper() not in known]
        if missing or not parts:
            bad.append("%s(%s)" % (label, ",".join(missing) or "?"))
            continue
        seen.add(label)
        out.append("%s:=%s" % (label, ",".join(p.upper() for p in parts)))
    return out, bad


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", required=True, help="SampleSwap の 'Speak and Spell' フォルダ")
    ap.add_argument("--out", default="words.txt", help="出力する音声データ(既定: words.txt)")
    ap.add_argument("--melodies", default="melodies", help="メロディーWAVの出力先(既定: melodies)")
    ap.add_argument("--listen", default="", help="聞き比べ用WAVの出力先(省略可)")
    ap.add_argument("--secret-list", default="", help="SECRET モードの略称リスト(省略可)")
    a = ap.parse_args()

    try:
        import numpy  # noqa: F401
    except ImportError:
        sys.exit("numpy が必要です(Ubuntu: sudo apt install python3-numpy)")

    alphabet = folder(a.src, "ALPHABET")
    words_dir = folder(a.src, "WORDS")
    system = folder(a.src, "OPERATING SYSTEM")

    def listen_dir(name):
        return os.path.join(a.listen, name) if a.listen else ""

    print("== 文字 (ALPHABET)")
    letters = convert(alphabet, [], listen_dir("letters"))
    found = {l.split(":")[0].strip() for l in letters}
    missing = [c for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ" if c not in found]
    if missing:
        print("警告: 次の文字がありません: " + " ".join(missing))

    print("== 単語 (WORDS)")
    words = apply_aliases(convert(words_dir, ["--skip", SKIP_WORDS], listen_dir("words")))

    print("== システム音声 (OPERATING SYSTEM)")
    system_voices = convert(system, ["--label-prefix", "!", "--skip", SKIP_SYSTEM], listen_dir("system"))

    melodies = sorted(f for f in os.listdir(system) if re.search(r"MELODY", f, re.I) and f.lower().endswith(".wav"))
    if melodies:
        os.makedirs(a.melodies, exist_ok=True)
        for f in melodies:
            shutil.copyfile(os.path.join(system, f), os.path.join(a.melodies, f))

    known = {l.split(":")[0].strip().upper().split("|")[0] for l in letters + words}
    secret, bad = [], []
    if a.secret_list:
        secret, bad = secret_lines(a.secret_list, known)

    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# FJ1 Spell Talk の音声データ(make_words.py が生成)。再配布しないこと。\n")
        f.write("@chip tms5100\n@category normal\n")
        f.write("# letters\n" + "\n".join(letters) + "\n")
        f.write("# words\n" + "\n".join(words) + "\n")
        f.write("# system voices ('!' で始まるラベルは出題に入らない)\n" + "\n".join(system_voices) + "\n")
        if secret:
            f.write("# SECRET mode (略称。部品は上の文字・単語を使う)\n@category secret\n")
            f.write("\n".join(secret) + "\n@category normal\n")

    print("\n完了: %s" % a.out)
    print("  文字 %d / 単語 %d / システム音声 %d / メロディー %d / 略称 %d" %
          (len(letters), len(words), len(system_voices), len(melodies), len(secret)))
    if bad:
        print("  警告: 次の略称は部品が見つからず除きました: " + ", ".join(bad))
    print("次の手順: words.txt と melodies/ をアプリのフォルダ(Makefile と同じ場所)に置いて、再ビルドしてください。")


if __name__ == "__main__":
    main()
