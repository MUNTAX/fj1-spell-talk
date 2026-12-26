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
/* PCで words.txt の1語を聞くツール: ./lpc2wav words.txt LABEL out.wav [interp 0|1] [gain]
 * words.txt の "LABEL: 0x..,0x.." 行だけを読む("=" の連結行や @category は扱わない)。 */
#include "lpc.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void le32(FILE *f, unsigned v) { fputc(v, f); fputc(v >> 8, f); fputc(v >> 16, f); fputc(v >> 24, f); }
static void le16(FILE *f, unsigned v) { fputc(v, f); fputc(v >> 8, f); }

int main(int argc, char **argv)
{
  if (argc < 4) { fprintf(stderr, "usage: %s words.txt LABEL out.wav [interp 0|1] [gain]\n", argv[0]); return 2; }
  if (argc > 4) lpc_set_interpolation(atoi(argv[4]));
  const float gain = argc > 5 ? (float)atof(argv[5]) : 0.5f;
  FILE *in = fopen(argv[1], "r");
  if (!in) { perror(argv[1]); return 1; }
  static uint8_t data[4096];
  static float lpc[8000 * 20], up[8000 * 20 * LPC_UPSAMPLE];
  LpcChip chip = LPC_TMS5100;
  char line[8192];
  size_t len = 0;
  while (fgets(line, sizeof(line), in)) {
    if (strncmp(line, "@chip", 5) == 0) {
      chip = strstr(line, "5220") ? LPC_TMS5220 : strstr(line, "5200") ? LPC_TMS5200 : strstr(line, "5110") ? LPC_TMS5110 : LPC_TMS5100;
      continue;
    }
    char *colon = strchr(line, ':');
    if (line[0] == '#' || line[0] == '@' || !colon) continue;
    *colon = '\0';
    char *label = line;
    while (isspace((unsigned char)*label)) ++label;
    for (char *p = label + strlen(label); p > label && isspace((unsigned char)p[-1]); ) *--p = '\0';
    for (char *p = label; *p; ++p) *p = (char)toupper((unsigned char)*p);
    if (strcmp(label, argv[2]) == 0) {
      len = lpc_parse_hex(colon + 1, data, sizeof(data));
      break;
    }
  }
  fclose(in);
  if (len == 0) { fprintf(stderr, "label '%s' not found (or not hex data)\n", argv[2]); return 1; }
  const size_t n = lpc_decode(chip, data, len, lpc, sizeof(lpc) / sizeof(lpc[0]));
  const size_t m = lpc_upsample6(lpc, n, up, sizeof(up) / sizeof(up[0]));
  FILE *f = fopen(argv[3], "wb");
  if (!f) { perror(argv[3]); return 1; }
  fwrite("RIFF", 1, 4, f); le32(f, 36 + (unsigned)m * 2); fwrite("WAVEfmt ", 1, 8, f);
  le32(f, 16); le16(f, 1); le16(f, 1); le32(f, 48000); le32(f, 96000); le16(f, 2); le16(f, 16);
  fwrite("data", 1, 4, f); le32(f, (unsigned)m * 2);
  for (size_t i = 0; i < m; ++i) {
    float v = up[i] * gain * 32767.0f;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    le16(f, (unsigned)(int16_t)v & 0xffff);
  }
  fclose(f);
  printf("%s: %zu samples (%.2fs) -> %s\n", argv[2], m, (double)m / 48000, argv[3]);
  return 0;
}
