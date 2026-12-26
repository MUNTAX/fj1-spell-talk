/* test_wavload.c - WAVの読み込みのテスト(合成した音だけを使う) */
#include "wavload.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put(uint8_t *p, uint32_t v, int n)
{
  for (int i = 0; i < n; ++i) p[i] = (uint8_t)(v >> (8 * i));
}

/* 440Hzの正弦波を作る。全体の長さを返す */
static size_t make_wav(uint8_t *b, uint32_t rate, int ch, int bits, size_t n)
{
  const int bytes = bits / 8;
  const size_t data = n * (size_t)ch * (size_t)bytes;
  memcpy(b, "RIFF\0\0\0\0WAVEfmt ", 16);
  put(b + 4, (uint32_t)(36 + data), 4);
  put(b + 16, 16, 4);
  put(b + 20, 1, 2);
  put(b + 22, (uint32_t)ch, 2);
  put(b + 24, rate, 4);
  put(b + 28, rate * (uint32_t)(ch * bytes), 4);
  put(b + 32, (uint32_t)(ch * bytes), 2);
  put(b + 34, (uint32_t)bits, 2);
  memcpy(b + 36, "data", 4);
  put(b + 40, (uint32_t)data, 4);
  for (size_t i = 0; i < n; ++i) {
    const double v = 0.5 * sin(2 * 3.14159265358979 * 440 * (double)i / rate);
    for (int c = 0; c < ch; ++c) {
      const int32_t s = bits == 8 ? (int32_t)(v * 127) + 128 : (int32_t)(v * (double)((1u << (bits - 1)) - 1));
      put(b + 44 + (i * (size_t)ch + (size_t)c) * (size_t)bytes, (uint32_t)s, bytes);
    }
  }
  return 44 + data;
}

static int16_t *load(const uint8_t *b, size_t n, size_t *len)
{
  const char *path = "test_wavload.tmp";
  FILE *f = fopen(path, "wb");
  assert(f);
  assert(fwrite(b, 1, n, f) == n);
  fclose(f);
  int16_t *pcm = wavload_file(path, len);
  remove(path);
  return pcm;
}

int main(void)
{
  uint8_t *b = malloc(4 * 1024 * 1024);
  assert(b);
  const uint32_t rates[] = {8000, 22050, 44100, 48000, 96000};
  const int depths[] = {8, 16, 24, 32};
  for (int r = 0; r < 5; ++r)
    for (int d = 0; d < 4; ++d)
      for (int ch = 1; ch <= 2; ++ch) {
        size_t len = 0;
        const size_t n = make_wav(b, rates[r], ch, depths[d], rates[r] / 4);
        int16_t *pcm = load(b, n, &len);
        assert(pcm && len >= 11990 && len <= 12000);            /* 0.25秒 */
        int peak = 0;
        double err = 0;
        for (size_t i = 0; i < len; ++i) if (abs(pcm[i]) > peak) peak = abs(pcm[i]);
        assert(peak >= 29480 && peak <= 29500);
        for (size_t i = 1000; i < len - 1000; ++i) {
          const double e = pcm[i] - 29490 * sin(2 * 3.14159265358979 * 440 * (double)i / 48000);
          if (fabs(e) > err) err = fabs(e);
        }
        assert(err < (depths[d] == 8 ? 900 : 300));
        free(pcm);
      }
  /* 途中で切れたファイル・でたらめなファイルでも落ちない */
  size_t len = 0;
  const size_t n = make_wav(b, 44100, 2, 16, 500);
  for (size_t cut = 0; cut <= n; ++cut) free(load(b, cut, &len));
  srand(1);
  for (int i = 0; i < 3000; ++i) {
    make_wav(b, 44100, 2, 16, 500);
    for (int k = 0; k < 4; ++k) b[rand() % 44] = (uint8_t)rand();
    free(load(b, n, &len));
  }
  assert(wavload_file("no-such-file.wav", &len) == NULL);
  free(b);
  puts("WAV loader tests passed");
  return 0;
}
