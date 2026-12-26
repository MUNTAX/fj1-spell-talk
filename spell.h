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
/* spell.h - スペル判定の純粋な補助関数（画面や音声に依存しない） */
#ifndef SPELL_H
#define SPELL_H

#include <ctype.h>
#include <stddef.h>

/* ラベルを答え合わせ用に正規化: 英大文字化し、A-Z ' - 以外（空白など）は捨てる */
static inline void spell_normalize(const char *label, char *out, size_t size)
{
  size_t n = 0;
  for (; *label && n + 1 < size; ++label) {
    const int c = toupper((unsigned char)*label);
    if ((c >= 'A' && c <= 'Z') || c == '\'' || c == '-') out[n++] = (char)c;
  }
  out[n] = '\0';
}

/* 先頭から一致している文字数 */
static inline size_t spell_common_prefix(const char *a, const char *b)
{
  size_t n = 0;
  while (a[n] && a[n] == b[n]) ++n;
  return n;
}

#endif
