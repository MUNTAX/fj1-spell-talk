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
 * lpc.h - TMS5100系 LPC音声デコーダー（TMS5100系の方式）C言語版
 *
 * BrerDawg/ti_lpc (ti_lpc_cmd.cpp, GPL v2 or later) のデコード処理を、
 * 依存のないC11で書き直したもの。チップのテーブルも同プロジェクト由来。
 * 本ファイルもGPL v2 or laterとして扱う（THIRD_PARTY_NOTICES.md参照）。
 */
#ifndef LPC_H
#define LPC_H

#include <stddef.h>
#include <stdint.h>

typedef enum { LPC_TMS5100, LPC_TMS5110, LPC_TMS5200, LPC_TMS5220 } LpcChip;

#define LPC_SRATE 8000      /* デコード出力のサンプルレート */
#define LPC_UPSAMPLE 6      /* 8kHz -> 48kHz */

/* 補間モード: 1=実チップ相当（既定）、0=フレーム内一定 */
void lpc_set_interpolation(int enabled);

/* LPCデータ(len bytes)を8kHzのfloat(-1.5..1.5程度)にデコードする。
 * 戻り値: 書き込んだサンプル数、エラーは0。 */
size_t lpc_decode(LpcChip chip, const uint8_t *data, size_t len,
                  float *out, size_t out_max);

/* 8kHz -> 48kHzへ窓付きsincでアップサンプルする。戻り値は出力サンプル数。 */
size_t lpc_upsample6(const float *in, size_t n, float *out, size_t out_max);

/* "label: 0x45,0xAB,..." / "45,AB" 形式の16進文字列をバイト列にする。
 * 戻り値: バイト数、不正な場合は0。 */
size_t lpc_parse_hex(const char *text, uint8_t *out, size_t out_max);

#endif
