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
 * lpc.c - TMS5100系 LPC音声デコーダー（TMS5100系の方式）
 *
 * Based on ti_lpc_cmd.cpp from BrerDawg/ti_lpc
 *   Copyright (C) 2019-2026 BrerDawg, et. al.  (GPL v2 or later)
 * 元プロジェクトは「ハードウェアの正確な再現ではないが十分近い」としている。
 * このCへの書き直しも同じ条件（GPL v2 or later）で扱う。
 */
#include "lpc.h"
#include "lpc_tables.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FRAME_SAMPLES 200          /* 25ms @ 8kHz */
#define INTERP_STEP 25             /* 1フレームに8回の補間 */
#define MAX_FRAMES 4000

static int interpolation_enabled = 1;

void lpc_set_interpolation(int enabled) { interpolation_enabled = enabled != 0; }

static const LpcTable *table_for(LpcChip chip)
{
  switch (chip) {
    case LPC_TMS5110: return &lpc_table_tms5110;
    case LPC_TMS5200: return &lpc_table_tms5200;
    case LPC_TMS5220: return &lpc_table_tms5220;
    default: return &lpc_table_tms5100;
  }
}

/* ROMはビット順が逆のシリアルデータ。バイト内のビットを反転して読む */
static uint8_t rev8(uint8_t a)
{
  a = (uint8_t)((a >> 4) | (a << 4));
  a = (uint8_t)(((a & 0xcc) >> 2) | ((a & 0x33) << 2));
  a = (uint8_t)(((a & 0xaa) >> 1) | ((a & 0x55) << 1));
  return a;
}

typedef struct {
  const uint8_t *data;
  size_t len, pos;
  unsigned bit;
  int overrun;
} BitReader;

static unsigned get_bits(BitReader *b, unsigned n)
{
  uint16_t word = (uint16_t)(b->pos < b->len ? rev8(b->data[b->pos]) << 8 : 0);
  if (b->bit + n > 8 && b->pos + 1 < b->len) word |= rev8(b->data[b->pos + 1]);
  word = (uint16_t)(word << b->bit);
  const unsigned value = (unsigned)(word >> (16 - n));
  b->bit += n;
  if (b->bit >= 8) {
    b->bit -= 8;
    b->pos++;
  }
  if (b->pos > b->len || (b->pos == b->len && b->bit > 0)) b->overrun = 1;
  return value;
}

typedef struct {
  int energy, period;
  int k[10];
} Params;

static const int interp_shift[8] = {3, 3, 3, 2, 2, 1, 1, 0};

size_t lpc_decode(LpcChip chip, const uint8_t *data, size_t len,
                  float *out, size_t out_max)
{
  if (!data || !out || len == 0 || out_max < FRAME_SAMPLES) return 0;
  const LpcTable *t = table_for(chip);
  BitReader br = {data, len, 0, 0, 0};
  Params tgt, cur;
  memset(&tgt, 0, sizeof(tgt));
  memset(&cur, 0, sizeof(cur));
  float x[10], u[11];
  memset(x, 0, sizeof(x));
  memset(u, 0, sizeof(u));
  uint16_t rng = 1;
  int period_cnt = 0;
  int ending = -1;
  int first = 1;
  size_t count = 0;

  for (int frame = 0; frame < MAX_FRAMES; ++frame) {
    Params prev = tgt;                 /* 前フレームの目標値＝このフレームの開始値 */
    cur = prev;

    if (ending < 0) {
      const unsigned energy_idx = get_bits(&br, 4);
      if (br.overrun || energy_idx == 0xf) {
        ending = 2;                    /* 停止フレーム: 0へ減衰させて終了 */
        memset(&tgt, 0, sizeof(tgt));
      } else if (energy_idx == 0) {
        tgt.energy = 0;                /* 無音フレーム */
      } else {
        tgt.energy = t->energy[energy_idx];
        const unsigned repeat = get_bits(&br, 1);
        tgt.period = t->pitch[get_bits(&br, (unsigned)t->pitch_bits)];
        if (!repeat) {
          static const unsigned bits[10] = {5, 5, 4, 4, 4, 4, 4, 3, 3, 3};
          for (int i = 0; i < 10; ++i) {
            if (i >= 4 && tgt.period == 0) {
              tgt.k[i] = 0;            /* 無声音はK5以降を使わない */
            } else {
              tgt.k[i] = t->k[i][get_bits(&br, bits[i])];
            }
          }
        }
        if (br.overrun) {              /* データ不足で途中切れ: ここで終了 */
          ending = 2;
          memset(&tgt, 0, sizeof(tgt));
        }
      }
    }

    if (first) {
      cur = tgt;
      first = 0;
    }

    /* 無音→有音、無声→有声の遷移では補間しない（実チップの動作） */
    int inhibit = (cur.energy == 0 && tgt.energy != 0) ||
                  (cur.period == 0 && tgt.period != 0);
    if (!interpolation_enabled) {
      cur = tgt;                       /* 補間なし: フレーム内は新しい目標値で一定 */
    } else if (inhibit) {
      cur = tgt;
    }

    for (int i = 0; i < FRAME_SAMPLES; ++i) {
      if (count >= out_max) return count;

      if (interpolation_enabled && !inhibit && i % INTERP_STEP == 0) {
        const int shift = interp_shift[i / INTERP_STEP];
        cur.energy += (tgt.energy - cur.energy) >> shift;
        cur.period += (tgt.period - cur.period) >> shift;
        for (int j = 0; j < 10; ++j) cur.k[j] += (tgt.k[j] - cur.k[j]) >> shift;
      }

      float stimulus;
      if (cur.period) {
        if (period_cnt < 41)
          stimulus = ((float)(int8_t)t->chirp[period_cnt] / 256.0f) * ((float)cur.energy / 256.0f);
        else
          stimulus = 0.0f;
        if (period_cnt >= cur.period - 1) period_cnt = 0;
        else period_cnt++;
      } else {
        rng = (uint16_t)((rng >> 1) ^ ((rng & 1) ? 0xB800 : 0));
        stimulus = ((rng & 1) ? (float)cur.energy : -(float)cur.energy) / 2048.0f;
      }

      /* ラティスフィルター（声道モデル） */
      u[10] = stimulus;
      u[9] = u[10] - ((float)cur.k[9] / 512.0f) * x[9];
      for (int j = 8; j >= 0; --j) u[j] = u[j + 1] - ((float)cur.k[j] / 512.0f) * x[j];
      /* u[0] = u[1] - k0*x0 に相当（上のループ終端） */
      if (u[0] > 1.0f) u[0] = 1.0f;
      if (u[0] < -1.0f) u[0] = -1.0f;
      for (int j = 9; j >= 1; --j) x[j] = x[j - 1] + ((float)cur.k[j - 1] / 512.0f) * u[j - 1];
      x[0] = u[0];

      out[count++] = u[0] * 1.5f;
    }

    if (ending > 0 && --ending == 0) break;
  }
  return count;
}

/* ---------------------------------------------------------------- 48kHz化 */

#define HALF_TAPS 12

static float kernel[LPC_UPSAMPLE][2 * HALF_TAPS];
static int kernel_ready;

static void make_kernel(void)
{
  for (int phase = 0; phase < LPC_UPSAMPLE; ++phase) {
    double sum = 0.0;
    for (int m = -HALF_TAPS + 1; m <= HALF_TAPS; ++m) {
      const double xx = (double)phase / LPC_UPSAMPLE - m;
      const double s = fabs(xx) < 1e-9 ? 1.0 : sin(3.14159265358979323846 * xx) / (3.14159265358979323846 * xx);
      const double wpos = (xx + HALF_TAPS) / (2.0 * HALF_TAPS);   /* 0..1 */
      const double w = 0.42 - 0.5 * cos(2.0 * 3.14159265358979323846 * wpos) +
                       0.08 * cos(4.0 * 3.14159265358979323846 * wpos);
      kernel[phase][m + HALF_TAPS - 1] = (float)(s * (w > 0.0 ? w : 0.0));
      sum += kernel[phase][m + HALF_TAPS - 1];
    }
    for (int k = 0; k < 2 * HALF_TAPS; ++k) kernel[phase][k] = (float)(kernel[phase][k] / sum);
  }
  kernel_ready = 1;
}

size_t lpc_upsample6(const float *in, size_t n, float *out, size_t out_max)
{
  if (!kernel_ready) make_kernel();
  size_t total = n * LPC_UPSAMPLE;
  if (total > out_max) total = out_max;
  for (size_t i = 0; i < total; ++i) {
    const size_t j0 = i / LPC_UPSAMPLE;
    const int phase = (int)(i % LPC_UPSAMPLE);
    float acc = 0.0f;
    for (int m = -HALF_TAPS + 1; m <= HALF_TAPS; ++m) {
      const long j = (long)j0 + m;
      if (j < 0 || (size_t)j >= n) continue;
      acc += in[j] * kernel[phase][m + HALF_TAPS - 1];
    }
    out[i] = acc;
  }
  return total;
}

/* ---------------------------------------------------------------- 16進文字列 */

size_t lpc_parse_hex(const char *text, uint8_t *out, size_t out_max)
{
  if (!text) return 0;
  const char *colon = strchr(text, ':');
  const char *p = colon ? colon + 1 : text;
  size_t n = 0;
  while (*p) {
    if (isxdigit((unsigned char)*p)) {
      char *end;
      if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
      const unsigned long v = strtoul(p, &end, 16);
      if (end == p || v > 255) return 0;
      if (n >= out_max) return 0;
      out[n++] = (uint8_t)v;
      p = end;
    } else if (*p == 'x' || *p == 'X') {
      ++p;
    } else if (*p == ',' || isspace((unsigned char)*p)) {
      ++p;
    } else {
      return 0;
    }
  }
  return n;
}
