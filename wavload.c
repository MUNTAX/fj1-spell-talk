/* wavload.c - WAV を 48kHz・モノラルの PCM にして読む。利用者が置いたファイルなので、壊れていても落ちないようにする
 * FJ1 Spell Talk の一部。Copyright (C) 2026 mutchy。GPL v2 or later */
#include "wavload.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAPS 16
#define STEPS 256
#define MAX_BYTES (64L * 1024 * 1024)

static uint32_t le(const uint8_t *p, int bytes)
{
  uint32_t v = 0;
  for (int i = 0; i < bytes; ++i) v |= (uint32_t)p[i] << (8 * i);
  return v;
}

static float sample_at(const uint8_t *p, int bytes)
{
  if (bytes == 1) return ((float)p[0] - 128.0f) / 128.0f;
  const int32_t v = (int32_t)(le(p, bytes) << (32 - 8 * bytes));      /* 上に詰めて符号を合わせる */
  return (float)v / 2147483648.0f;
}

/* 窓つきsincで48kHzへ。rate == 48000 ならそのまま */
static float *resample(const float *x, size_t n, uint32_t rate, size_t *out_len)
{
  const size_t count = (size_t)((double)n * WAVLOAD_RATE / rate);
  float *out = count ? malloc(count * sizeof(float)) : NULL;
  if (!out) return NULL;
  if (rate == WAVLOAD_RATE) {
    memcpy(out, x, count * sizeof(float));
    *out_len = count;
    return out;
  }
  /* 窓つきsincを、距離 0〜TAPS の表にしておく(毎回計算すると、起動が遅くなる) */
  static float kernel[TAPS * STEPS + 2];
  const double pi = 3.14159265358979323846;
  const double fc = rate > WAVLOAD_RATE ? (double)WAVLOAD_RATE / rate : 1.0;
  for (int i = 0; i <= TAPS * STEPS; ++i) {
    const double d = (double)i / STEPS, t = pi * fc * d;
    kernel[i] = (float)(fc * (i ? sin(t) / t : 1.0) * (0.5 + 0.5 * cos(pi * d / TAPS)));
  }
  for (size_t i = 0; i < count; ++i) {
    const double pos = (double)i * rate / WAVLOAD_RATE;
    const long base = (long)pos;
    const float frac = (float)(pos - (double)base);
    float acc = 0.0f;
    for (int k = 1 - TAPS; k <= TAPS; ++k) {
      const long at = base + k;
      if (at < 0 || at >= (long)n) continue;
      const float d = fabsf(frac - (float)k) * STEPS;
      const int j = (int)d;
      if (j >= TAPS * STEPS) continue;
      acc += x[at] * (kernel[j] + (kernel[j + 1] - kernel[j]) * (d - (float)j));
    }
    out[i] = acc;
  }
  *out_len = count;
  return out;
}

static int16_t *convert(const uint8_t *buf, size_t size, size_t *len)
{
  if (size < 12 || memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) return NULL;
  uint32_t format = 0, channels = 0, rate = 0, bits = 0;
  const uint8_t *data = NULL;
  size_t data_size = 0;
  for (size_t pos = 12; pos + 8 <= size;) {
    const uint8_t *chunk = buf + pos;
    const size_t left = size - pos - 8;
    size_t n = le(chunk + 4, 4);
    if (n > left) n = left;                         /* 長さの欄が壊れていても、ファイルの終わりまで */
    if (memcmp(chunk, "fmt ", 4) == 0 && n >= 16) {
      format = le(chunk + 8, 2);
      channels = le(chunk + 10, 2);
      rate = le(chunk + 12, 4);
      bits = le(chunk + 22, 2);
      if (format == 0xFFFE && n >= 26) format = le(chunk + 32, 2);
    } else if (memcmp(chunk, "data", 4) == 0) {
      data = chunk + 8;
      data_size = n;
      break;
    }
    pos += 8 + n + (n & 1);
  }
  if (!data || format != 1 || channels < 1 || channels > 8 || rate < 4000 || rate > 192000 ||
      (bits != 8 && bits != 16 && bits != 24 && bits != 32))
    return NULL;
  const int bytes = (int)bits / 8;
  size_t n = data_size / ((size_t)bytes * channels);
  if (n > (size_t)rate * WAVLOAD_MAX_SECONDS) n = (size_t)rate * WAVLOAD_MAX_SECONDS;
  float *mono = n ? malloc(n * sizeof(float)) : NULL;
  if (!mono) return NULL;
  for (size_t i = 0; i < n; ++i) {
    float acc = 0.0f;
    for (uint32_t c = 0; c < channels; ++c) acc += sample_at(data + (i * channels + c) * (size_t)bytes, bytes);
    mono[i] = acc / (float)channels;
  }
  size_t count = 0;
  float *wide = resample(mono, n, rate, &count);
  free(mono);
  if (!wide) return NULL;
  float peak = 0.0f;
  for (size_t i = 0; i < count; ++i)
    if (fabsf(wide[i]) > peak) peak = fabsf(wide[i]);
  int16_t *pcm = peak > 1e-6f ? malloc(count * sizeof(int16_t)) : NULL;
  if (pcm) {
    for (size_t i = 0; i < count; ++i) pcm[i] = (int16_t)lrintf(wide[i] / peak * 0.9f * 32767.0f);
    *len = count;
  }
  free(wide);
  return pcm;
}

int16_t *wavload_file(const char *path, size_t *len)
{
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  int16_t *pcm = NULL;
  long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  if (size > 0 && size <= MAX_BYTES && fseek(f, 0, SEEK_SET) == 0) {
    uint8_t *buf = malloc((size_t)size);
    if (buf) {
      const size_t got = fread(buf, 1, (size_t)size, f);
      pcm = convert(buf, got, len);
      free(buf);
    }
  }
  fclose(f);
  return pcm;
}
