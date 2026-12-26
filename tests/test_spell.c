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
#include "spell.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
  char out[32];
  spell_normalize("your score", out, sizeof(out));
  assert(strcmp(out, "YOURSCORE") == 0);
  spell_normalize("Don't-go 1", out, sizeof(out));
  assert(strcmp(out, "DON'T-GO") == 0);
  spell_normalize("abcdefgh", out, 4);              /* 小さいバッファでも切り詰めて終端する */
  assert(strcmp(out, "ABC") == 0);
  assert(spell_common_prefix("ISLE", "ISLAND") == 3);
  assert(spell_common_prefix("", "A") == 0);
  assert(spell_common_prefix("ISLE", "ISLE") == 4);
  assert(spell_common_prefix("X", "ISLE") == 0);
  puts("Spell helper tests passed");
  return 0;
}
