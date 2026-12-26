/* wavload.h - WAV(PCM 8/16/24/32ビット)を、48kHz・モノラル・音量をそろえたPCMにして読む
 * FJ1 Spell Talk の一部。Copyright (C) 2026 mutchy。GPL v2 or later */
#ifndef WAVLOAD_H
#define WAVLOAD_H

#include <stddef.h>
#include <stdint.h>

#define WAVLOAD_RATE 48000
#define WAVLOAD_MAX_SECONDS 20

/* 読めたら malloc した PCM を返し(呼び出し側で free する)、*len に長さを入れる。読めなければ NULL */
int16_t *wavload_file(const char *path, size_t *len);

#endif
