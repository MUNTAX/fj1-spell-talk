/*
 * FJ1 Spell Talk - an unofficial talking spelling game for FJ1
 * Copyright (C) 2026 mutchy
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY;
 * see the file LICENSE. The LPC decoder is derived from BrerDawg/ti_lpc (GPL v2 or later);
 * see THIRD_PARTY_NOTICES.md.
 */
/*
 * LPCデコーダーの単体テスト。実際の音声データは使わず、テスト内で LPC フレームを組み立てる。
 * フレームの形式(TMS5100): エネルギー4bit(0=無音, 15=終了)、リピート1bit、ピッチ5bit、
 * K1..K10 を 5,5,4,4,4,4,4,3,3,3 bit(無声フレームは K1..K4 だけ)。各項目はMSBから、
 * ストリームの先頭は各バイトの下位ビットから詰める。
 */
#include "lpc.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uint8_t data[256];
  size_t bit;
} Writer;

static void put(Writer *w, unsigned value, int bits)
{
  for (int i = bits - 1; i >= 0; --i, ++w->bit)
    if ((value >> i) & 1u) w->data[w->bit >> 3] |= (uint8_t)(1u << (w->bit & 7));
}

static size_t bytes(const Writer *w) { return (w->bit + 7) / 8; }

static void frame(Writer *w, unsigned energy, unsigned pitch, int voiced_k)
{
  static const int kbits[10] = {5, 5, 4, 4, 4, 4, 4, 3, 3, 3};
  static const unsigned kval[10] = {12, 20, 8, 7, 8, 7, 6, 4, 4, 3};
  put(w, energy, 4);
  if (energy == 0 || energy == 15) return;
  put(w, 0, 1);                                    /* repeat */
  put(w, pitch, 5);
  for (int k = 0; k < (pitch ? 10 : 4); ++k) put(w, kval[k] & ((1u << kbits[k]) - 1), kbits[k]);
  (void)voiced_k;
}

static size_t decode(const uint8_t *d, size_t n, float *pcm, size_t max)
{
  return lpc_decode(LPC_TMS5100, d, n, pcm, max);
}

static double rms(const float *p, size_t from, size_t to)
{
  double s = 0;
  for (size_t i = from; i < to; ++i) s += (double)p[i] * p[i];
  return sqrt(s / (to > from ? to - from : 1));
}

int main(void)
{
  static float pcm[8000 * 20];
  const size_t max = sizeof(pcm) / sizeof(pcm[0]);

  /* 16進文字列の解析 */
  uint8_t b[16];
  assert(lpc_parse_hex("label: 0x45,0xAB, 0x36", b, sizeof(b)) == 3);
  assert(b[0] == 0x45 && b[1] == 0xAB && b[2] == 0x36);
  assert(lpc_parse_hex("45,ab,3", b, sizeof(b)) == 3 && b[2] == 3);
  assert(lpc_parse_hex("zz", b, sizeof(b)) == 0);
  assert(lpc_parse_hex("1,2,3,4,5", b, 3) == 0);

  /* 有声4フレーム + 無音2フレーム + 終了 */
  Writer w;
  memset(&w, 0, sizeof(w));
  for (int i = 0; i < 4; ++i) frame(&w, 9, 20, 1);
  frame(&w, 0, 0, 0);
  frame(&w, 0, 0, 0);
  frame(&w, 15, 0, 0);
  for (int mode = 0; mode <= 1; ++mode) {
    lpc_set_interpolation(mode);
    const size_t n = decode(w.data, bytes(&w), pcm, max);
    printf("interp=%d: %zu bytes -> %zu samples\n", mode, bytes(&w), n);
    assert(n == (6 + 2) * 200);                    /* 25ms(200サンプル)×(フレーム数+終了時の減衰2フレーム) */
    for (size_t i = 0; i < n; ++i) assert(isfinite(pcm[i]));
    assert(rms(pcm, 200, 800) > 0.01);             /* 有声部分は鳴る */
    assert(rms(pcm, 1000, 1200) < 0.05);           /* 2つ目の無音フレームは(ほぼ)無音 */
  }
  lpc_set_interpolation(1);

  /* 無声フレーム(ピッチ0)はノイズで鳴る */
  {
    Writer u;
    memset(&u, 0, sizeof(u));
    for (int i = 0; i < 4; ++i) frame(&u, 8, 0, 0);
    frame(&u, 15, 0, 0);
    const size_t n = decode(u.data, bytes(&u), pcm, max);
    assert(n == (4 + 2) * 200);
    assert(rms(pcm, 200, 800) > 0.005);
  }

  /* 終了フレームで止まる: 2つのデータをそのまま連結しても、最初の終了までしか鳴らない。
   * (複数の音を続けたいときは、デコード後に連結する。README参照) */
  {
    Writer a, c;
    memset(&a, 0, sizeof(a));
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < 3; ++i) frame(&a, 9, 20, 1);
    frame(&a, 15, 0, 0);
    for (int i = 0; i < 5; ++i) frame(&c, 9, 25, 1);
    frame(&c, 15, 0, 0);
    uint8_t joined[512];
    memcpy(joined, a.data, bytes(&a));
    memcpy(joined + bytes(&a), c.data, bytes(&c));
    const size_t n = decode(joined, bytes(&a) + bytes(&c), pcm, max);
    assert(n == (3 + 2) * 200);                    /* 後ろの5フレームは鳴らない */
  }

  /* 決定性 */
  {
    static float x[8000], y[8000];
    const size_t nx = decode(w.data, bytes(&w), x, 8000);
    const size_t ny = decode(w.data, bytes(&w), y, 8000);
    assert(nx == ny && memcmp(x, y, nx * sizeof(float)) == 0);
  }

  /* 壊れた／短いデータでも落ちず、有限の長さで終わる */
  {
    uint8_t junk[40];
    for (int seed = 0; seed < 50; ++seed) {
      for (size_t i = 0; i < sizeof(junk); ++i) junk[i] = (uint8_t)(rand() ^ seed);
      const size_t n = decode(junk, sizeof(junk), pcm, max);
      for (size_t s = 0; s < n; ++s) assert(isfinite(pcm[s]));
    }
    assert(decode(junk, 0, pcm, 100) == 0);
  }

  /* 48kHz化: 1kHzと3kHzの正弦波が忠実に通る */
  {
    enum { N = 800 };
    static float in[N], out[N * LPC_UPSAMPLE];
    for (int i = 0; i < N; ++i) in[i] = (float)sin(2 * M_PI * 1000.0 * i / 8000.0);
    size_t m = lpc_upsample6(in, N, out, sizeof(out) / sizeof(out[0]));
    assert(m == (size_t)N * LPC_UPSAMPLE);
    double err = 0;
    for (size_t i = 600; i < m - 600; ++i) err = fmax(err, fabs(out[i] - sin(2 * M_PI * 1000.0 * i / 48000.0)));
    printf("upsample max error: %.5f\n", err);
    assert(err < 0.01);
    for (int i = 0; i < N; ++i) in[i] = (float)sin(2 * M_PI * 3000.0 * i / 8000.0);
    m = lpc_upsample6(in, N, out, sizeof(out) / sizeof(out[0]));
    err = 0;
    for (size_t i = 600; i < m - 600; ++i) err = fmax(err, fabs(out[i] - sin(2 * M_PI * 3000.0 * i / 48000.0)));
    printf("upsample 3kHz max error: %.5f\n", err);
    assert(err < 0.05);
  }

  puts("LPC decoder tests passed");
  return 0;
}
