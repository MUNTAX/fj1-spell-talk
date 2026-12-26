CC := aarch64-linux-gnu-gcc
AR := aarch64-linux-gnu-ar
.DEFAULT_GOAL := all
CFLAGS ?= -O2 -Wall -Wextra -Werror -std=c11
CPPFLAGS += -I$(BUILD_DIR)
BUILD_DIR ?= build
LIB_DIR := ../../lib
APP_NAME := fj1-spell-talk
# 開発キットがなくても、PCでのテスト（make test）は動く
-include $(LIB_DIR)/library.mk

SRCS := main.c lpc.c wavload.c
HDRS := lpc.h lpc_tables.h spell.h wavload.h save_dir.h

.PHONY: all test wav clean FORCE
all: $(BUILD_DIR)/fj1-spell-talk

FORCE:

$(BUILD_DIR)/version.h: FORCE
	python3 $(LIB_DIR)/manifest.py manifest.yaml --header $@

define EMBED_MELODIES_PY
import glob, math, os, struct, sys, wave

def load(path):
    w = wave.open(path, "rb")
    ch, sw, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
    raw = w.readframes(n)
    w.close()
    vals = []
    for i in range(n):
        acc = 0.0
        for c in range(ch):
            o = (i * ch + c) * sw
            if sw == 1:
                v = (raw[o] - 128) / 128.0
            else:
                v = int.from_bytes(raw[o:o + sw], "little", signed=True) / float(1 << (8 * sw - 1))
            acc += v
        vals.append(acc / ch)
    return vals, rate

def resample(x, src, dst, taps=16):
    if src == dst:
        return list(x)
    fc = min(1.0, float(dst) / src)
    count = int(len(x) * dst / float(src))
    out = []
    for i in range(count):
        pos = i * src / float(dst)
        base = int(math.floor(pos))
        acc = 0.0
        for k in range(base - taps + 1, base + taps + 1):
            if k < 0 or k >= len(x):
                continue
            d = pos - k
            t = fc * d
            s = 1.0 if t == 0 else math.sin(math.pi * t) / (math.pi * t)
            win = 0.5 + 0.5 * math.cos(math.pi * d / taps)
            acc += x[k] * fc * s * win
        out.append(acc)
    return out

src_dir, dst = sys.argv[1], sys.argv[2]
files = sorted(glob.glob(os.path.join(src_dir, "*.wav")))[:8]
data, info = [], []
for f in files:
    x, rate = load(f)
    y = resample(x, rate, 48000)
    peak = max([abs(v) for v in y] or [0.0])
    gain = 0.9 / peak if peak > 1e-6 else 0.0
    pcm = [max(-32767, min(32767, int(round(v * gain * 32767)))) for v in y]
    info.append((len(data), len(pcm)))
    data.extend(pcm)
os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
with open(dst, "w") as o:
    o.write("/* generated from the melodies folder (48kHz mono) */\n")
    o.write("static const int16_t melody_data[] = {" + ",".join(str(v) for v in data) + ("," if data else "") + "0};\n")
    o.write("static const struct { size_t offset; size_t length; } melody_info[] = {" + ",".join("{%d,%d}" % t for t in info) + ("," if info else "") + "{0,0}};\n")
    o.write("#define MELODY_COUNT %d\n" % len(info))
endef
export EMBED_MELODIES_PY

# melodies/*.wav を 48kHz モノラルPCMにしてバイナリへ埋め込む(無ければ空)
$(BUILD_DIR)/melodies.h: $(wildcard melodies/*.wav) FORCE
	mkdir -p $(BUILD_DIR)
	python3 -c "$$EMBED_MELODIES_PY" melodies $@

# words.txt があればバイナリに埋め込む(無ければ空)
$(BUILD_DIR)/user_words.h: $(wildcard words.txt) FORCE
	mkdir -p $(BUILD_DIR)
	python3 -c "import os;d=open('words.txt','rb').read() if os.path.exists('words.txt') else b'';d=d.decode('utf-8','ignore').encode('ascii','ignore');o=open('$@','w');o.write('static const char user_words_text[] = {\n'+''.join(str(b)+',' for b in d)+'0};\n')"

$(BUILD_DIR)/fj1-spell-talk: $(BUILD_DIR)/user_words.h $(BUILD_DIR)/melodies.h $(SRCS) $(HDRS) $(wildcard $(LIB_DIR)/alsa/*.h) $(BUILD_DIR)/version.h $(BUILD_DIR)/libfj1.a $(BUILD_DIR)/liblvgl.a
	$(CC) $(CPPFLAGS) $(LIB_CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS) $(BUILD_DIR)/libfj1.a $(BUILD_DIR)/liblvgl.a -lasound -lm -pthread $(LDLIBS)

# デコーダーの単体テスト（画面・音声デバイス不要。CC=gcc で実行する）
$(BUILD_DIR)/test_lpc: tests/test_lpc.c lpc.c $(HDRS)
	@mkdir -p $(@D)
	$(CC) -D_DEFAULT_SOURCE -I. $(CFLAGS) -o $@ tests/test_lpc.c lpc.c -lm

$(BUILD_DIR)/test_spell: tests/test_spell.c spell.h
	@mkdir -p $(@D)
	$(CC) -I. $(CFLAGS) -o $@ tests/test_spell.c

$(BUILD_DIR)/test_wavload: tests/test_wavload.c wavload.c wavload.h
	@mkdir -p $(@D)
	$(CC) -D_DEFAULT_SOURCE -I. $(CFLAGS) -o $@ tests/test_wavload.c wavload.c -lm

test: $(BUILD_DIR)/test_lpc $(BUILD_DIR)/test_spell $(BUILD_DIR)/test_wavload
	./$(BUILD_DIR)/test_lpc
	./$(BUILD_DIR)/test_spell
	./$(BUILD_DIR)/test_wavload

# PCで words.txt の1語をWAVにして聞くツール: make CC=gcc AR=ar BUILD_DIR=build/host wav
$(BUILD_DIR)/lpc2wav: tests/lpc2wav.c lpc.c $(HDRS)
	@mkdir -p $(@D)
	$(CC) -D_DEFAULT_SOURCE -I. $(CFLAGS) -o $@ tests/lpc2wav.c lpc.c -lm

wav: $(BUILD_DIR)/lpc2wav

# 説明書とライセンスも一緒に入れる
.PHONY: install-docs
install: install-docs
install-docs:
	install -d "$(INSTALL_DIR)/$(APP_NAME)/licenses"
	install -m 644 MANUAL.md LICENSE THIRD_PARTY_NOTICES.md "$(INSTALL_DIR)/$(APP_NAME)/"
	install -m 644 licenses/*.txt "$(INSTALL_DIR)/$(APP_NAME)/licenses/"

clean:
	rm -rf $(BUILD_DIR)
