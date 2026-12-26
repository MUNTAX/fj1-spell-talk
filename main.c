#define _POSIX_C_SOURCE 200809L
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
#include "app_display.h"
#include "fj1_client.h"
#include "lpc.h"
#include "save_dir.h"
#include "spell.h"
#include "touch_input.h"
#include "user_words.h"
#include "version.h"
#include "wavload.h"
#include <alsa/asoundlib.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "melodies.h"

/*
 * FJ1 Spell Talk - FJ1用のしゃべるスペルクイズ(非公式アプリ)
 * LPCデコーダー(lpc.c)は BrerDawg/ti_lpc (GPL v2 or later) をCに書き直したもの。
 * このアプリは GPL v2 or later。音声データは同梱しない(README参照)。
 * 語彙・音声は words.txt から読み込む(words.sample.txt参照)。
 * USBの fj1-data/fj1-spell-talk/ に置いた words.txt と melodies/ を優先し、無ければビルド時に埋め込んだものを使う。
 */
#define WORD_CHIP LPC_TMS5100                      /* words.txt に @chip の指定がないときの既定のチップ */

#define SAMPLE_RATE 48000
#define BLOCK_FRAMES 256
#define MAX_WORD_SECONDS 12
#define MAX_CLIPS 400
#define MODE_BANNER_MS 1000                      /* モード名を表示してから出題するまでの時間 */
#define SPEECH_AMPLITUDE 8000.0   /* 音量75%時にピーク約12000 */
#define FX_AMPLITUDE 3200.0
#define DEFAULT_VOLUME 75
#define HEADPHONE_MAX_VOLUME 69
#define FIRST_PAD_TARGET 7        /* BUTTON_STATE: 7..10=左Pad1..4, 11..14=右Pad1..4 */
#define PAD_COUNT 8
#define MAX_ENTRY 16
#define MAX_TRIES 2               /* この回数まちがえると正解を表示して次へ */
#define QUEUE_MAX 48
#define TAP_GAP_MS 150            /* この時間以上タッチ通知が途切れたら新しいタップとみなす */

typedef struct {
  const char *name;
  const char *card_name;
  snd_pcm_format_t format;
} AudioOutput;

static const AudioOutput outputs[] = {
  {"Speaker", "sndtas5805m.3-002c", SND_PCM_FORMAT_S32_LE},
  {"Line Out", "sndspi32766.0", SND_PCM_FORMAT_S16_LE},
  {"HP 1", "sndtlv320aic3x-codec.3-0018", SND_PCM_FORMAT_S16_LE},
  {"HP 2", "sndtlv320aic3x-codec.3-0019", SND_PCM_FORMAT_S16_LE}
};
#define OUTPUT_COUNT ((int)(sizeof(outputs) / sizeof(outputs[0])))

/* ------------------------------------------------------------------ 語彙 */

/* 48kHz・モノ・ピーク正規化済みの音声クリップ（起動時に作る。以後は読み取り専用） */
typedef struct {
  char label[32];
  char aliases[80];                   /* 同音の別綴り。'|'区切り・正規化済み (例 "AISLE|ILE") */
  int16_t *pcm;
  size_t len;
} Clip;

static Clip clips[MAX_CLIPS];
static int clip_count;
static int letter_clip[26];         /* A-Zの読み上げクリップ。無ければ-1 */
static int word_list[MAX_CLIPS];    /* 出題する単語のクリップ番号 */
static int word_count;
static float *scratch_lpc;
static float *scratch_up;

static void clean_label(char *s)
{
  char *start = s;
  while (isspace((unsigned char)*start)) ++start;
  size_t n = strlen(start);
  while (n > 0 && isspace((unsigned char)start[n - 1])) start[--n] = '\0';
  memmove(s, start, n + 1);
  for (char *p = s; *p; ++p) *p = (char)toupper((unsigned char)*p);
}

static int register_clip(const char *label, int16_t *pcm, size_t m);

static int add_clip(const char *label, const char *hex, LpcChip chip)
{
  if (clip_count >= MAX_CLIPS) return -1;
  uint8_t data[4096];
  const size_t len = lpc_parse_hex(hex, data, sizeof(data));
  const size_t n = len ? lpc_decode(chip, data, len, scratch_lpc, LPC_SRATE * MAX_WORD_SECONDS) : 0;
  if (n == 0) {
    fprintf(stderr, "vocabulary '%s': decode failed\n", label);
    return -1;
  }
  const size_t m = lpc_upsample6(scratch_lpc, n, scratch_up, SAMPLE_RATE * MAX_WORD_SECONDS);
  float peak = 0.0f;
  for (size_t s = 0; s < m; ++s)
    if (fabsf(scratch_up[s]) > peak) peak = fabsf(scratch_up[s]);
  if (peak < 1e-4f) return -1;
  int16_t *pcm = malloc(m * sizeof(int16_t));
  if (!pcm) return -1;
  for (size_t s = 0; s < m; ++s) pcm[s] = (int16_t)(scratch_up[s] / peak * 32000.0f);
  return register_clip(label, pcm, m);
}

/* 作ったPCM(mallocしたもの。所有権を渡す)をクリップとして登録する */
static int register_clip(const char *label, int16_t *pcm, size_t m)
{
  if (clip_count >= MAX_CLIPS) {
    free(pcm);
    return -1;
  }
  const int index = clip_count++;
  Clip *clip = &clips[index];
  char full[96];
  snprintf(full, sizeof(full), "%s", label);
  clip->aliases[0] = '\0';
  char *bar = strchr(full, '|');            /* "ISLE|AISLE": 先頭が本来の綴り、残りは別解 */
  if (bar) {
    *bar++ = '\0';
    for (char *tok = strtok(bar, "|"); tok; tok = strtok(NULL, "|")) {
      char one[32];
      snprintf(one, sizeof(one), "%s", tok);
      clean_label(one);
      spell_normalize(one, one, sizeof(one));
      if (!one[0] || strlen(clip->aliases) + strlen(one) + 2 >= sizeof(clip->aliases)) continue;
      if (clip->aliases[0]) strcat(clip->aliases, "|");
      strcat(clip->aliases, one);
    }
  }
  snprintf(clip->label, sizeof(clip->label), "%.31s", full);
  clean_label(clip->label);
  clip->pcm = pcm;
  clip->len = m;
  if (clip->label[0] == '!')
    ;                                              /* システム音声(!CORRECT など)は出題に入れない */
  else if (strlen(clip->label) == 1 && isalpha((unsigned char)clip->label[0]))
    letter_clip[clip->label[0] - 'A'] = index;
  else
    word_list[word_count++] = index;
  return index;
}

/* 登録済みクリップをラベルで探す(1文字ならその文字の読み上げ)。無ければ -1 */
static int find_clip_by_label(const char *name)
{
  char want[32];
  snprintf(want, sizeof(want), "%.31s", name);
  clean_label(want);
  if (strlen(want) == 1 && isalpha((unsigned char)want[0])) return letter_clip[want[0] - 'A'];
  for (int i = 0; i < clip_count; ++i)
    if (strcmp(clips[i].label, want) == 0) return i;
  return -1;
}

/* "FJ ONE: =F,J,ONE" : 登録済みのクリップをデコード後の音で連結して1つのクリップにする(間は50ms) */
static int add_concat_clip(const char *label, const char *spec)
{
  char list[256];
  snprintf(list, sizeof(list), "%s", spec);
  int parts[16], count = 0;
  size_t total = 0;
  const size_t gap = SAMPLE_RATE / 20;
  for (char *tok = strtok(list, ","); tok && count < 16; tok = strtok(NULL, ",")) {
    const int c = find_clip_by_label(tok);
    if (c < 0) {
      fprintf(stderr, "vocabulary '%s': part '%s' not found (define it earlier in words.txt)\n", label, tok);
      return -1;
    }
    parts[count++] = c;
    total += clips[c].len + gap;
  }
  if (count == 0 || total > (size_t)SAMPLE_RATE * MAX_WORD_SECONDS) return -1;
  int16_t *pcm = calloc(total, sizeof(int16_t));
  if (!pcm) return -1;
  size_t pos = 0;
  for (int i = 0; i < count; ++i) {
    memcpy(pcm + pos, clips[parts[i]].pcm, clips[parts[i]].len * sizeof(int16_t));
    pos += clips[parts[i]].len + gap;
  }
  return register_clip(label, pcm, pos - gap);
}

/* ---- SECRETモード用の出題(音楽略称): 通常の出題には入らない ----
   words.txt の "@category secret" 以降の "ABC: =A,B,C" 行が対象。部品は登録済みのクリップ。 */
#define SECRET_MAX 512
typedef struct {
  char label[32];
  int parts[8];
  int nparts;
} SecretEntry;

static SecretEntry secrets[SECRET_MAX];
static int secret_count;
static int secret_slot[2] = {-1, -1};              /* 出題中の音声を入れる作業用クリップ(交互に使う) */
static int secret_toggle;

static int add_secret_entry(const char *label, const char *spec)
{
  if (secret_count >= SECRET_MAX) return -1;
  SecretEntry *e = &secrets[secret_count];
  memset(e, 0, sizeof(*e));
  snprintf(e->label, sizeof(e->label), "%.31s", label);
  clean_label(e->label);
  if (!e->label[0]) return -1;
  for (int i = 0; i < secret_count; ++i)
    if (strcmp(secrets[i].label, e->label) == 0) return -1;      /* 重複は無視 */
  char list[256];
  snprintf(list, sizeof(list), "%s", spec);
  for (char *tok = strtok(list, ","); tok && e->nparts < 8; tok = strtok(NULL, ",")) {
    const int c = find_clip_by_label(tok);
    if (c < 0) {
      fprintf(stderr, "secret '%s': part '%s' not found\n", e->label, tok);
      return -1;
    }
    e->parts[e->nparts++] = c;
  }
  if (e->nparts == 0) return -1;
  ++secret_count;
  return secret_count - 1;
}

/* secrets[index] の音声を作業用クリップに組み立て、そのクリップ番号を返す。失敗は -1 */
static int build_secret_clip(int index)
{
  const SecretEntry *e = &secrets[index];
  const size_t gap = SAMPLE_RATE * 8 / 100;
  size_t total = 0;
  for (int i = 0; i < e->nparts; ++i) total += clips[e->parts[i]].len + (i ? gap : 0);
  int16_t *pcm = total ? calloc(total, sizeof(int16_t)) : NULL;
  if (!pcm) return -1;
  size_t pos = 0;
  for (int i = 0; i < e->nparts; ++i) {
    if (i) pos += gap;
    memcpy(pcm + pos, clips[e->parts[i]].pcm, clips[e->parts[i]].len * sizeof(int16_t));
    pos += clips[e->parts[i]].len;
  }
  secret_toggle ^= 1;
  const int slot = secret_slot[secret_toggle];
  if (slot < 0) {
    free(pcm);
    return -1;
  }
  Clip *c = &clips[slot];
  int16_t *old = c->pcm;
  c->len = 0;                                      /* 再生スレッドが途中の状態を読まないよう、長さを先に0にする */
  c->pcm = pcm;
  snprintf(c->label, sizeof(c->label), "%s", e->label);
  c->len = total;
  free(old);
  return slot;
}

/* システム音声: ラベルが "!NAME" のクリップ。無ければ -1 */
static int sys_find(const char *name)
{
  char want[40];
  snprintf(want, sizeof(want), "!%.38s", name);
  for (int i = 0; i < clip_count; ++i)
    if (strcmp(clips[i].label, want) == 0) return i;
  return -1;
}

/* 候補のうち存在するものからランダムに1つ選ぶ */
static int sys_pick(const char *const *names, int n)
{
  int found[16], count = 0;
  for (int i = 0; i < n && count < 16; ++i) {
    const int c = sys_find(names[i]);
    if (c >= 0) found[count++] = c;
  }
  return count ? found[rand() % count] : -1;
}

static uint32_t clip_ms(int clip)
{
  return clip < 0 ? 0 : (uint32_t)(clips[clip].len * 1000 / SAMPLE_RATE);
}

static int voice_entries;                          /* 読めた音声データの数。0なら待ち受けの画面で知らせる */
static int gap_clip = -1;                         /* 無音(語と語の間) */

/* words.txt: 1行1語。 "LABEL: 0x45,0xAB,..."  / "@chip tms5220" で以降のチップを切替 / #はコメント。
 * ラベルがA〜Z1文字ならその文字の読み上げ、それ以外は出題する単語になる。 */
static int load_vocab_stream(FILE *f)
{
  if (!f) return 0;
  char *line = malloc(32768);
  if (!line) {
    fclose(f);
    return 0;
  }
  LpcChip chip = WORD_CHIP;
  bool secret_section = false;                     /* "@category secret" の間は略称の出題リストに入れる */
  int added = 0;
  while (fgets(line, 32768, f)) {
    char *p = line;
    while (isspace((unsigned char)*p)) ++p;
    if (*p == '\0' || *p == '#') continue;
    if (strncmp(p, "@category", 9) == 0) {
      secret_section = strstr(p, "secret") != NULL;
      continue;
    }
    if (strncmp(p, "@chip", 5) == 0) {
      if (strstr(p, "5100")) chip = LPC_TMS5100;
      else if (strstr(p, "5110")) chip = LPC_TMS5110;
      else if (strstr(p, "5200")) chip = LPC_TMS5200;
      else if (strstr(p, "5220")) chip = LPC_TMS5220;
      continue;
    }
    char *colon = strchr(p, ':');
    if (!colon) continue;
    *colon = '\0';
    char label[32];
    snprintf(label, sizeof(label), "%s", p);
    char *body = colon + 1;
    while (isspace((unsigned char)*body)) ++body;
    if (*body == '=' && secret_section) {          /* SECRETモードの出題 */
      if (add_secret_entry(label, body + 1) >= 0) ++added;
    } else if (*body == '=') {                     /* "=F,J,ONE" 既存クリップの連結 */
      if (add_concat_clip(label, body + 1) >= 0) ++added;
    } else if (add_clip(label, body, chip) >= 0) {
      ++added;
    }
  }
  free(line);
  fclose(f);
  return added;
}

static int load_vocab_file(const char *path)
{
  const int n = load_vocab_stream(fopen(path, "r"));
  if (n > 0) printf("vocabulary file: %s (%d entries)\n", path, n);
  return n;
}

/* 利用者が音声データを置くフォルダ(<USB>/fj1-data/fj1-spell-talk)。使えなければ空 */
static char voice_dir[512];

/* 1. USBの fj1-data に置いた words.txt  2. ビルド時に埋め込んだもの(user_words.h)  3. 実行ファイルの近く */
static int load_user_words(void)
{
  if (voice_dir[0]) {
    char external[640];
    snprintf(external, sizeof(external), "%s/words.txt", voice_dir);
    const int n = load_vocab_file(external);
    if (n > 0) return n;
  }
  if (sizeof(user_words_text) > 1) {
    const int n = load_vocab_stream(fmemopen((void *)user_words_text, sizeof(user_words_text) - 1, "r"));
    printf("vocabulary: embedded words.txt (%d entries)\n", n);
    return n;
  }
  char exe[512] = "";
  const ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
  if (len > 0) {
    exe[len] = '\0';
    char *slash = strrchr(exe, '/');
    if (slash) *slash = '\0';
  }
  char path[640];
  const char *dirs[] = {".", exe, NULL};
  for (int i = 0; dirs[i]; ++i) {
    if (!dirs[i][0]) continue;
    snprintf(path, sizeof(path), "%s/words.txt", dirs[i]);
    const int n = load_vocab_file(path);
    if (n > 0) return n;
    snprintf(path, sizeof(path), "%s/../words.txt", dirs[i]);
    const int m = load_vocab_file(path);
    if (m > 0) return m;
  }
  printf("vocabulary: words.txt not found\n");
  return 0;
}

static void add_melody(int16_t *pcm, size_t len, int number)
{
  Clip *m = &clips[clip_count++];
  snprintf(m->label, sizeof(m->label), "!MELODY WAV %d", number);
  m->aliases[0] = '\0';
  m->pcm = pcm;
  m->len = len;
}

static int is_wav(const struct dirent *e)
{
  const size_t n = strlen(e->d_name);
  return e->d_name[0] != '.' && n > 4 && strcasecmp(e->d_name + n - 4, ".wav") == 0;
}

/* USBの fj1-data に置いた melodies/ のWAVを、名前の順に8つまで読む。読めた数を返す */
static int load_melody_files(void)
{
  if (!voice_dir[0]) return 0;
  char dir[600];
  snprintf(dir, sizeof(dir), "%s/melodies", voice_dir);
  struct dirent **list = NULL;
  const int n = scandir(dir, &list, is_wav, alphasort);
  int loaded = 0;
  for (int i = 0; i < n; ++i) {
    if (loaded < 8 && clip_count < MAX_CLIPS) {
      char path[900];
      size_t len = 0;
      snprintf(path, sizeof(path), "%s/%s", dir, list[i]->d_name);
      int16_t *pcm = wavload_file(path, &len);
      if (pcm) add_melody(pcm, len, ++loaded);
      else fprintf(stderr, "melody: cannot read %s\n", path);
    }
    free(list[i]);
  }
  free(list);
  if (loaded) printf("melodies: %d files from %s\n", loaded, dir);
  return loaded;
}

static void load_vocabulary(void)
{
  for (int i = 0; i < 26; ++i) letter_clip[i] = -1;
  scratch_lpc = malloc(sizeof(float) * LPC_SRATE * MAX_WORD_SECONDS);
  scratch_up = malloc(sizeof(float) * SAMPLE_RATE * MAX_WORD_SECONDS);
  if (!scratch_lpc || !scratch_up) {
    fprintf(stderr, "out of memory\n");
    free(scratch_lpc);
    free(scratch_up);
    scratch_lpc = scratch_up = NULL;
    return;
  }
  const int extra = load_user_words();
  voice_entries = extra;
  for (int i = 0; i < 2 && clip_count < MAX_CLIPS; ++i) {   /* SECRET用の作業クリップ */
    int16_t *blank = calloc(2, sizeof(int16_t));
    if (blank) secret_slot[i] = register_clip("!SECRET SLOT", blank, 1);
  }
  const int melody_files = load_melody_files();
  for (int i = 0; !melody_files && i < MELODY_COUNT && clip_count < MAX_CLIPS; ++i) {   /* 無ければ、ビルド時に埋め込んだメロディー */
    const size_t len = melody_info[i].length;
    int16_t *pcm = len ? malloc(len * sizeof(int16_t)) : NULL;
    if (!pcm) continue;
    memcpy(pcm, melody_data + melody_info[i].offset, len * sizeof(int16_t));
    add_melody(pcm, len, i + 1);
  }
  if (clip_count < MAX_CLIPS) {                    /* 無音クリップ 0.3秒 */
    const size_t gap_len = SAMPLE_RATE * 3 / 10;
    int16_t *silence = calloc(gap_len, sizeof(int16_t));
    if (silence) {
      Clip *g = &clips[clip_count];
      snprintf(g->label, sizeof(g->label), "!GAP");
      g->aliases[0] = '\0';
      g->pcm = silence;
      g->len = gap_len;
      gap_clip = clip_count++;
    }
  }
  free(scratch_lpc);
  free(scratch_up);
  scratch_lpc = scratch_up = NULL;
  int letters = 0;
  for (int i = 0; i < 26; ++i) letters += letter_clip[i] >= 0;
  printf("vocabulary: %d words, %d letters, %d secret (words.txt: %d entries)\n", word_count, letters, secret_count, extra);
}

/* ------------------------------------------------------------------ 音声エンジン */

/* メインスレッド→音声スレッド */
static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static int queue_items[QUEUE_MAX];
static int queue_count;
static bool queue_flush;
static atomic_int fx_request;       /* 効果音の番号。-1は要求なし */
static atomic_int requested_output;
static atomic_int volume_percent;
static atomic_bool reopen_request;
static atomic_bool audio_quit;

static pthread_mutex_t status_mutex = PTHREAD_MUTEX_INITIALIZER;
static char audio_status[240] = "starting";
static bool audio_status_dirty = true;

/* 音声クリップを再生待ちに入れる。flush=trueなら今の再生と待ちを打ち切って即再生 */
static void speech_enqueue(int clip, bool flush)
{
  const bool valid = clip >= 0 && clip < clip_count;
  if (!valid && !flush) return;                    /* clip<0 と flush=true の組み合わせは「再生を止める」 */
  pthread_mutex_lock(&queue_mutex);
  if (flush) {
    queue_flush = true;
    queue_count = 0;
  }
  if (valid && queue_count < QUEUE_MAX) queue_items[queue_count++] = clip;
  pthread_mutex_unlock(&queue_mutex);
}

/* クリップを順に再生する(先頭で今の再生を打ち切る)。合計の長さ[ms]を返す。-1は読み飛ばす */
static uint32_t say_sequence(const int *list, int n)
{
  uint32_t ms = 0;
  bool first = true;
  for (int i = 0; i < n; ++i) {
    if (list[i] < 0) continue;
    speech_enqueue(list[i], first);
    first = false;
    ms += clip_ms(list[i]);
  }
  return ms;
}

/* スタートアップメロディー(!STARTUP MELODY 1..4)からランダムに1つ鳴らす。長さ[ms]を返す(無ければ0) */
static uint32_t play_melody(void)
{
  static const char *const wav_names[] = {"MELODY WAV 1", "MELODY WAV 2", "MELODY WAV 3", "MELODY WAV 4",
                                          "MELODY WAV 5", "MELODY WAV 6", "MELODY WAV 7", "MELODY WAV 8"};
  static const char *const lpc_names[] = {"STARTUP MELODY 1", "STARTUP MELODY 2", "STARTUP MELODY 3", "STARTUP MELODY 4"};
  int clip = sys_pick(wav_names, 8);               /* WAVのメロディーを優先。無ければLPC版 */
  if (clip < 0) clip = sys_pick(lpc_names, 4);
  if (clip < 0) return 0;
  speech_enqueue(clip, true);
  return clip_ms(clip);
}

/* 効果音（矩形波のピコピコ音）。freq=0は休符、ms=0で終端 */
typedef struct {
  int freq;
  int ms;
} FxNote;
enum { FX_KEY, FX_BLIP, FX_OK, FX_BAD, FX_COUNT };
static const FxNote fx_key[] = {{1900, 22}, {0, 0}};
static const FxNote fx_blip[] = {{1500, 55}, {0, 0}};
static const FxNote fx_ok[] = {{784, 90}, {988, 90}, {1319, 170}, {0, 0}};
static const FxNote fx_bad[] = {{140, 320}, {0, 0}};
static const FxNote *const fx_tables[FX_COUNT] = {fx_key, fx_blip, fx_ok, fx_bad};

static void fx(int id)
{
  atomic_store(&fx_request, id);
}

/* 0..100 -> 0（無音）または -40dB..+18dB */
static float volume_gain(int percent)
{
  if (percent <= 0) return 0.0f;
  if (percent > 100) percent = 100;
  return (float)pow(10.0, (-40.0 + 0.58 * percent) / 20.0);
}

static void set_audio_status(const char *text)
{
  pthread_mutex_lock(&status_mutex);
  snprintf(audio_status, sizeof(audio_status), "%s", text);
  audio_status_dirty = true;
  pthread_mutex_unlock(&status_mutex);
}

static int find_card(const AudioOutput *output, char *error, size_t error_size)
{
  int card = -1;
  int result;
  while ((result = snd_card_next(&card)) >= 0 && card >= 0) {
    char device[32];
    snprintf(device, sizeof(device), "hw:%d", card);
    snd_ctl_t *ctl;
    result = snd_ctl_open(&ctl, device, 0);
    if (result < 0) {
      snprintf(error, error_size, "%s control: %s", device, snd_strerror(result));
      return result;
    }
    snd_ctl_card_info_t *info;
    snd_ctl_card_info_alloca(&info);
    result = snd_ctl_card_info(ctl, info);
    const bool match = result >= 0 &&
                      strcmp(snd_ctl_card_info_get_name(info), output->card_name) == 0;
    snd_ctl_close(ctl);
    if (result < 0) {
      snprintf(error, error_size, "%s card info: %s", device, snd_strerror(result));
      return result;
    }
    if (match) return card;
  }
  if (result < 0)
    snprintf(error, error_size, "ALSA cards: %s", snd_strerror(result));
  else
    snprintf(error, error_size, "Card not found: %s", output->card_name);
  return result < 0 ? result : -ENODEV;
}

static int set_mixer(snd_mixer_t *mixer, const char *name, bool is_switch,
                     long value)
{
  snd_mixer_selem_id_t *id;
  snd_mixer_selem_id_alloca(&id);
  snd_mixer_selem_id_set_index(id, 0);
  snd_mixer_selem_id_set_name(id, name);
  snd_mixer_elem_t *elem = snd_mixer_find_selem(mixer, id);
  if (!elem) return -ENOENT;
  if (is_switch) return snd_mixer_selem_set_playback_switch_all(elem, (int)value);
  if (strcmp(name, "Master") == 0)
    return snd_mixer_selem_set_playback_volume_all(elem, value);
  return snd_mixer_selem_set_playback_dB_all(elem, value, 0);
}

static int prepare_mixer(const AudioOutput *output, int card,
                         char *error, size_t error_size)
{
  char device[32];
  snprintf(device, sizeof(device), "hw:%d", card);
  snd_mixer_t *mixer;
  int result = snd_mixer_open(&mixer, 0);
  if (result < 0) {
    snprintf(error, error_size, "Mixer open: %s", snd_strerror(result));
    return result;
  }
  const char *step = device;
  if ((result = snd_mixer_attach(mixer, device)) < 0 ||
      (result = snd_mixer_selem_register(mixer, NULL, NULL)) < 0 ||
      (result = snd_mixer_load(mixer)) < 0) goto finish;
  if (output->format == SND_PCM_FORMAT_S32_LE) {
    /* TAS5805M: 86は通常のスピーカーゲイン（範囲0..158） */
    step = "Master";
    result = set_mixer(mixer, step, false, 86);
  } else if (strcmp(output->card_name, "sndspi32766.0") == 0) {
    step = "Playback";
    result = set_mixer(mixer, step, false, -1200);
  } else {
    step = "PCM";
    if ((result = set_mixer(mixer, step, false, -1200)) < 0) goto finish;
    step = "HP DAC";
    if ((result = set_mixer(mixer, step, false, 0)) < 0) goto finish;
    step = "HP";
    result = set_mixer(mixer, step, true, 1);
  }
finish:
  if (result < 0)
    snprintf(error, error_size, "Mixer %s: %s", step, snd_strerror(result));
  snd_mixer_close(mixer);
  return result;
}

static int open_output(const AudioOutput *output, snd_pcm_t **pcm_out,
                       char *error, size_t error_size)
{
  const int card = find_card(output, error, error_size);
  if (card < 0) return -1;
  char device[32];
  snprintf(device, sizeof(device), "hw:%d,0", card);
  snd_pcm_t *pcm = NULL;
  int result = snd_pcm_open(&pcm, device, SND_PCM_STREAM_PLAYBACK, 0);
  if (result < 0) {
    snprintf(error, error_size, "%s open: %s", device, snd_strerror(result));
    return -1;
  }
  result = snd_pcm_set_params(pcm, output->format, SND_PCM_ACCESS_RW_INTERLEAVED,
                              2, SAMPLE_RATE, 0, 40000);
  if (result < 0) {
    snprintf(error, error_size, "ALSA setup: %s", snd_strerror(result));
    snd_pcm_close(pcm);
    return -1;
  }
  if (prepare_mixer(output, card, error, error_size) < 0) {
    snd_pcm_close(pcm);
    return -1;
  }
  *pcm_out = pcm;
  return 0;
}

static void sleep_ms(long ms)
{
  const struct timespec delay = {.tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L};
  nanosleep(&delay, NULL);
}

static void *audio_thread(void *argument)
{
  (void)argument;
  snd_pcm_t *pcm = NULL;
  const AudioOutput *output = &outputs[0];
  int current = -1;                 /* 再生中のクリップ番号 */
  size_t position = 0;
  const FxNote *fx_notes = NULL;    /* 再生中の効果音 */
  int fx_note = 0;
  long fx_left = 0, fx_total = 1;
  double fx_phase = 0.0;
  float gain = volume_gain(atomic_load(&volume_percent));
  int16_t block[BLOCK_FRAMES];
  union {
    int16_t s16[BLOCK_FRAMES * 2];
    int32_t s32[BLOCK_FRAMES * 2];
  } out;

  while (!atomic_load(&audio_quit)) {
    if (atomic_exchange(&reopen_request, false)) {
      if (pcm) {
        snd_pcm_drop(pcm);
        snd_pcm_close(pcm);
        pcm = NULL;
      }
      output = &outputs[atomic_load(&requested_output)];
      char error[160];
      char message[220];
      if (open_output(output, &pcm, error, sizeof(error)) == 0) {
        snprintf(message, sizeof(message), "%s OK", output->name);
      } else {
        snprintf(message, sizeof(message), "ERROR %s", error);
        fprintf(stderr, "%s\n", message);
      }
      set_audio_status(message);
    }
    if (!pcm) {
      sleep_ms(20);
      continue;
    }

    /* 再生待ちのクリップを取り出す */
    pthread_mutex_lock(&queue_mutex);
    if (queue_flush) {
      current = -1;
      queue_flush = false;
    }
    if (current < 0 && queue_count > 0) {
      current = queue_items[0];
      position = 0;
      memmove(queue_items, queue_items + 1, (size_t)(queue_count - 1) * sizeof(int));
      queue_count--;
    }
    pthread_mutex_unlock(&queue_mutex);

    const int fx_id = atomic_exchange(&fx_request, -1);
    if (fx_id >= 0 && fx_id < FX_COUNT) {
      fx_notes = fx_tables[fx_id];
      fx_note = 0;
      fx_left = 0;
      fx_phase = 0.0;
    }

    const float target_gain = volume_gain(atomic_load_explicit(&volume_percent, memory_order_relaxed));
    const double step = ((double)target_gain - gain) / BLOCK_FRAMES;
    double g = gain;
    for (int frame = 0; frame < BLOCK_FRAMES; ++frame) {
      g += step;
      double value = 0.0;
      if (current >= 0) {
        value += (double)clips[current].pcm[position] * (SPEECH_AMPLITUDE / 32000.0) * g;
        if (++position >= clips[current].len) current = -1;
      }
      if (fx_notes) {
        if (fx_left <= 0) {                         /* 次の音符へ */
          const FxNote *note = &fx_notes[fx_note];
          if (note->ms == 0) {
            fx_notes = NULL;
          } else {
            fx_left = (long)note->ms * SAMPLE_RATE / 1000;
            fx_total = fx_left;
            fx_note++;
          }
        }
        if (fx_notes) {
          const FxNote *note = &fx_notes[fx_note - 1];
          if (note->freq > 0) {
            fx_phase += (double)note->freq / SAMPLE_RATE;
            if (fx_phase >= 1.0) fx_phase -= 1.0;
            const double envelope = 1.0 - 0.6 * (double)(fx_total - fx_left) / (double)fx_total;
            value += (fx_phase < 0.5 ? 1.0 : -1.0) * envelope * FX_AMPLITUDE * g;
          }
          fx_left--;
        }
      }
      block[frame] = (int16_t)(32000.0 * tanh(value / 32000.0));
    }
    gain = target_gain;

    const bool wide = output->format == SND_PCM_FORMAT_S32_LE;
    for (int frame = 0; frame < BLOCK_FRAMES; ++frame) {
      if (wide)
        out.s32[frame * 2] = out.s32[frame * 2 + 1] = (int32_t)block[frame] * 65536;
      else
        out.s16[frame * 2] = out.s16[frame * 2 + 1] = block[frame];
    }

    const size_t bytes_per_frame = wide ? 8 : 4;
    snd_pcm_uframes_t written = 0;
    while (written < BLOCK_FRAMES && !atomic_load(&audio_quit)) {
      const char *data = (const char *)(wide ? (const void *)out.s32 : (const void *)out.s16);
      snd_pcm_sframes_t count = snd_pcm_writei(pcm, data + written * bytes_per_frame,
                                               BLOCK_FRAMES - written);
      if (count < 0) {
        const int result = snd_pcm_recover(pcm, (int)count, 1);
        if (result < 0) {
          char message[220];
          snprintf(message, sizeof(message), "ERROR write: %s", snd_strerror(result));
          fprintf(stderr, "%s\n", message);
          set_audio_status(message);
          snd_pcm_close(pcm);
          pcm = NULL;
          break;
        }
      } else {
        written += (snd_pcm_uframes_t)count;
      }
    }
  }
  if (pcm) {
    snd_pcm_drop(pcm);
    snd_pcm_close(pcm);
  }
  return NULL;
}

/* ------------------------------------------------------------------ ゲーム状態 */

typedef enum { ST_IDLE, ST_PROMPT, ST_BUSY, ST_SAYIT, ST_LETTER } GameState;
typedef enum { EV_NONE, EV_NEXT_WORD, EV_RETRY, EV_REVEAL_START, EV_SPELL_STEP, EV_SAY_WORD, EV_LETTER_NEXT, EV_LETTER_AGAIN } GameEvent;
typedef enum { SPELL_REVEAL, SPELL_ECHO } SpellOutMode;
typedef enum {
  F_NONE, F_OFF, F_GO, F_REPLAY, F_REPEAT, F_CLUE, F_MYSTERY, F_SECRET,
  F_LETTER, F_SAYIT, F_SPELL, F_ERASE, F_ENTER, F_SCORE
} Func;
typedef enum { K_LETTER, K_CHAR, K_FUNC } KeyKind;

typedef struct {
  const char *text;
  KeyKind kind;
  int arg;               /* 文字キーは文字、機能キーはFunc */
  int x, y, w, h;
} Key;

/* 画面配置: 画面解像度から起動時に計算する（compute_layout） */
static int kb_x = 24, kb_y = 108, key_w = 124, key_h = 66, pitch_x = 132, pitch_y = 74;
static int panel_x = 1616, panel_w = 280, slider_x = 1674, slider_w = 150;
static int out_x = 1420, exit_x = 1740, display_w = 1380, plate_w = 1900, plate_h = 312;
#define TOP_H 44
#define OUT_W 300
#define EXIT_W 170
#define KB_KEY_COUNT 42

static Key keys[KB_KEY_COUNT];
static int key_count;
static lv_obj_t *display_label;
static lv_obj_t *status_label;
static lv_obj_t *out_label;
static lv_obj_t *volume_slider;
static lv_obj_t *volume_label;
static int selected_output;
static bool control_connected;
static char audio_text[240] = "starting";
static bool done;
static volatile sig_atomic_t stop_signal;
static Fj1Client client;

static GameState state = ST_IDLE;
static int cur_word = -1;
static char answer[32];
static char entry[24];
static int entry_len;
static int tries;
static int correct_count;
static int attempted_count;
static int bag[MAX_CLIPS];
static int bag_pos, bag_size, last_asked = -1;
static GameEvent pending_event = EV_NONE;
static uint32_t pending_due;
static bool message_active;
static uint32_t message_until;
static char spell_text[32];
static size_t spell_pos;
static SpellOutMode spell_mode;
static bool retry_speaks = true;                   /* TRY AGAIN のあとお題を言い直すか(システム音声が既に言った時は不要) */
static char letter_target;                         /* LETTERモードの出題文字 */
static int letter_tries;
static uint32_t last_touch_tick;

static void compute_layout(int width, int height)
{
  if (width < 800 || height < 300) {               /* 取得できない場合は想定値 */
    width = 1920;
    height = 480;
  }
  const int gap = 8;
  kb_x = 24;
  kb_y = 108;
  exit_x = width - 10 - EXIT_W;
  out_x = exit_x - 12 - OUT_W;
  display_w = out_x - 12 - kb_x;
  plate_w = width - 20;
  plate_h = height - 98 - 8;
  key_w = (width - 2 * kb_x - 20 - 10 * gap) / 12;   /* 文字キー10列 + 右パネル(キー2つ分) */
  pitch_x = key_w + gap;
  panel_w = 2 * key_w + gap;
  panel_x = kb_x + 10 * pitch_x - gap + 20;
  key_h = (height - 18 - kb_y - 3 * gap) / 4;
  if (key_h > 120) key_h = 120;
  if (key_h < 40) key_h = 40;
  pitch_y = key_h + gap;
  slider_x = panel_x + 58;
  slider_w = panel_w - 58 - 70;
  printf("layout: screen %dx%d, key %dx%d\n", width, height, key_w, key_h);
}

static bool time_reached(uint32_t t)
{
  return (int32_t)(lv_tick_get() - t) >= 0;
}

static void schedule(GameEvent event, uint32_t ms)
{
  pending_event = event;
  pending_due = lv_tick_get() + ms;
}

static void set_display(const char *text)
{
  lv_label_set_text(display_label, text);
}

/* ---- MYSTERYモード: 単語の一部が "_" になっていて、抜けた文字だけを順に入力する ---- */
static bool mystery_mode;
static bool blank_at[32];                          /* answer の何文字目が抜けているか */
static int blank_count;

static void make_mystery_mask(void)
{
  memset(blank_at, 0, sizeof(blank_at));
  blank_count = 0;
  int eligible[32], n = 0;
  const size_t len = strlen(answer);
  for (size_t i = 0; i < len && i < 32; ++i)
    if (answer[i] >= 'A' && answer[i] <= 'Z') eligible[n++] = (int)i;
  if (n == 0) return;
  int want = (n + 2) / 3;                          /* 3文字に1つくらい。最低1つ */
  if (want < 1) want = 1;
  if (want > MAX_ENTRY) want = MAX_ENTRY;
  while (blank_count < want) {
    const int pos = eligible[rand() % n];
    if (!blank_at[pos]) {
      blank_at[pos] = true;
      ++blank_count;
    }
  }
}

/* answer の抜けた位置に entry の文字を順に埋める。fill_blank が真なら、未入力の位置を '_' にする */
static void compose_mystery(char *out, size_t size, bool fill_blank)
{
  size_t o = 0;
  int k = 0;
  const size_t len = strlen(answer);
  for (size_t i = 0; i < len && o + 1 < size; ++i) {
    if (!blank_at[i]) out[o++] = answer[i];
    else if (k < entry_len) out[o++] = entry[k++];
    else if (fill_blank) out[o++] = '_';
  }
  out[o] = '\0';
}

static void refresh_display(void)
{
  message_active = false;
  char text[64];
  switch (state) {
    case ST_IDLE:
      snprintf(text, sizeof(text), "%s", voice_entries ? "PRESS SPELL" : "NO VOICE DATA");
      break;
    case ST_PROMPT:
      if (mystery_mode) {
        compose_mystery(text, sizeof(text), true);
        break;
      }
      snprintf(text, sizeof(text), "%s_", entry);
      break;
    case ST_SAYIT:
      snprintf(text, sizeof(text), "%s_", entry);
      break;
    case ST_LETTER:
      snprintf(text, sizeof(text), "?");
      break;
    default:
      return;
  }
  set_display(text);
}

static void show_message(const char *text, uint32_t ms)
{
  set_display(text);
  message_active = true;
  message_until = lv_tick_get() + ms;
}

static void refresh_status(void)
{
  char text[300];
  snprintf(text, sizeof(text), "Ctl:%s  %s", control_connected ? "OK" : "...", audio_text);
  lv_label_set_text(status_label, text);
}

static void set_volume(int percent)
{
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  atomic_store(&volume_percent, percent);
  lv_slider_set_value(volume_slider, percent, LV_ANIM_OFF);
  char text[16];
  snprintf(text, sizeof(text), "%d%%", percent);
  lv_label_set_text(volume_label, text);
}

static void cycle_output(void)
{
  selected_output = (selected_output + 1) % OUTPUT_COUNT;
  if (selected_output >= 2 && atomic_load(&volume_percent) > HEADPHONE_MAX_VOLUME)
    set_volume(HEADPHONE_MAX_VOLUME);              /* ヘッドフォンは耳を守るため上限を下げる */
  char text[48];
  snprintf(text, sizeof(text), "OUT: %s", outputs[selected_output].name);
  lv_label_set_text(out_label, text);
  snprintf(audio_text, sizeof(audio_text), "switching...");
  refresh_status();
  atomic_store(&requested_output, selected_output);
  atomic_store(&reopen_request, true);
}

static int next_from_bag(void)
{
  if (word_count == 0) return -1;
  if (bag_pos >= bag_size) {                       /* 一巡したら並べ直す */
    bag_size = word_count;
    for (int i = 0; i < bag_size; ++i) bag[i] = word_list[i];
    for (int i = bag_size - 1; i > 0; --i) {
      const int j = rand() % (i + 1);
      const int tmp = bag[i];
      bag[i] = bag[j];
      bag[j] = tmp;
    }
    bag_pos = 0;
    if (bag_size > 1 && bag[0] == last_asked) {    /* 直前と同じ単語を避ける */
      const int tmp = bag[0];
      bag[0] = bag[1];
      bag[1] = tmp;
    }
  }
  last_asked = bag[bag_pos];
  return bag[bag_pos++];
}

static bool secret_mode;                           /* SECRETモード(音楽略称)の出題中か */
static int sbag[SECRET_MAX];
static int sbag_pos, sbag_size, slast = -1;

static int next_secret(void)
{
  if (secret_count == 0) return -1;
  if (sbag_pos >= sbag_size) {
    sbag_size = secret_count;
    for (int i = 0; i < sbag_size; ++i) sbag[i] = i;
    for (int i = sbag_size - 1; i > 0; --i) {
      const int j = rand() % (i + 1);
      const int tmp = sbag[i];
      sbag[i] = sbag[j];
      sbag[j] = tmp;
    }
    sbag_pos = 0;
    if (sbag_size > 1 && sbag[0] == slast) {
      const int tmp = sbag[0];
      sbag[0] = sbag[1];
      sbag[1] = tmp;
    }
  }
  slast = sbag[sbag_pos];
  return sbag[sbag_pos++];
}

static void next_word(void)
{
  if (secret_mode) {
    const int index = next_secret();
    cur_word = index >= 0 ? build_secret_clip(index) : -1;
  } else {
    cur_word = next_from_bag();
  }
  pending_event = EV_NONE;
  if (cur_word < 0) {
    state = ST_IDLE;
    show_message(secret_mode ? "NO SECRET" : "NO WORDS", 1500);
    return;
  }
  spell_normalize(clips[cur_word].label, answer, sizeof(answer));
  if (mystery_mode) make_mystery_mask();
  entry[0] = '\0';
  entry_len = 0;
  tries = 0;
  state = ST_PROMPT;
  refresh_display();
  speech_enqueue(cur_word, true);                  /* お題の単語だけを言う */
}

static void start_game(void)
{
  mystery_mode = false;
  secret_mode = false;
  correct_count = 0;
  attempted_count = 0;
  state = ST_BUSY;                                 /* まず "SPELL" を表示し、少し置いてから出題する */
  set_display("SPELL");
  fx(FX_KEY);
  speech_enqueue(-1, true);                        /* 前の発音は止める */
  schedule(EV_NEXT_WORD, MODE_BANNER_MS);
}

static void start_secret(void)
{
  mystery_mode = false;
  secret_mode = true;
  correct_count = 0;
  attempted_count = 0;
  state = ST_BUSY;
  set_display("SECRET");
  fx(FX_KEY);
  speech_enqueue(-1, true);
  schedule(EV_NEXT_WORD, MODE_BANNER_MS);
}

static void start_mystery(void)
{
  secret_mode = false;
  mystery_mode = true;
  correct_count = 0;
  attempted_count = 0;
  state = ST_BUSY;
  set_display("MYSTERY");
  fx(FX_KEY);
  speech_enqueue(-1, true);
  schedule(EV_NEXT_WORD, MODE_BANNER_MS);
}

/* 文字を1つずつ表示しながら読み上げる（正解の表示と、入力内容の読み返しに使う） */
static void start_spell_out(const char *text, SpellOutMode mode)
{
  snprintf(spell_text, sizeof(spell_text), "%s", text);
  spell_pos = 0;
  spell_mode = mode;
  state = ST_BUSY;
  set_display("");
  schedule(EV_SPELL_STEP, 400);
}

static void spell_step(void)
{
  const size_t len = strlen(spell_text);
  if (spell_pos < len) {
    char shown[48];
    snprintf(shown, sizeof(shown), "%.*s", (int)(spell_pos + 1), spell_text);
    set_display(shown);
    const char ch = spell_text[spell_pos];
    const int clip = (ch >= 'A' && ch <= 'Z') ? letter_clip[ch - 'A'] : -1;
    if (clip >= 0) speech_enqueue(clip, true);
    else fx(FX_BLIP);
    spell_pos++;
    schedule(EV_SPELL_STEP, 550);
  } else if (spell_mode == SPELL_REVEAL) {
    schedule(EV_SAY_WORD, 900);                    /* 綴りを言い終えたら少し間を置いて単語を発音 */
  } else {
    state = ST_PROMPT;
    refresh_display();
  }
}

/* text が clip の本来の綴りか別解のどれかに一致するか */
static bool spelling_matches(int clip_index, const char *text)
{
  char normalized[32];
  spell_normalize(clips[clip_index].label, normalized, sizeof(normalized));
  if (strcmp(normalized, text) == 0) return true;
  char list[sizeof(clips[0].aliases)];
  snprintf(list, sizeof(list), "%s", clips[clip_index].aliases);
  for (char *tok = strtok(list, "|"); tok; tok = strtok(NULL, "|"))
    if (strcmp(tok, text) == 0) return true;
  return false;
}

static int find_word(const char *text)
{
  for (int i = 0; i < word_count; ++i)
    if (spelling_matches(word_list[i], text)) return word_list[i];
  return -1;
}

static void press_letter_answer(char ch);

static void press_char(char ch)
{
  if (state == ST_LETTER) {
    press_letter_answer(ch);
    return;
  }
  if (state != ST_PROMPT && state != ST_SAYIT) return;
  const int limit = (state == ST_PROMPT && mystery_mode) ? blank_count : MAX_ENTRY;
  if (entry_len >= limit || entry_len >= MAX_ENTRY) {
    fx(FX_BAD);
    return;
  }
  entry[entry_len++] = ch;
  entry[entry_len] = '\0';
  refresh_display();
  const int clip = (ch >= 'A' && ch <= 'Z') ? letter_clip[ch - 'A'] : -1;
  if (clip >= 0) speech_enqueue(clip, true);       /* 文字の読み上げ音声があれば喋る */
  else fx(FX_KEY);
}

static void press_enter(void)
{
  if (entry_len == 0) return;
  if (state == ST_SAYIT) {
    int clip = find_word(entry);
    if (clip < 0 && entry_len == 1 && entry[0] >= 'A' && entry[0] <= 'Z') clip = letter_clip[entry[0] - 'A'];
    if (clip >= 0) {
      speech_enqueue(clip, true);
    } else {
      fx(FX_BAD);
      show_message("NO WORD", 1500);               /* words.txt に無い単語 */
    }
    return;
  }
  if (state != ST_PROMPT) return;
  char guess[32];
  if (mystery_mode) {
    if (entry_len < blank_count) {                 /* まだ全部埋まっていない */
      fx(FX_BAD);
      return;
    }
    compose_mystery(guess, sizeof(guess), false);
  } else {
    snprintf(guess, sizeof(guess), "%s", entry);
  }
  if (spelling_matches(cur_word, guess)) {
    correct_count++;
    attempted_count++;
    state = ST_BUSY;
    set_display("CORRECT");
    static const char *const praise[] = {"CORRECT", "THAT IS CORRECT", "YOU ARE CORRECT", "THAT IS RIGHT", "YOU ARE RIGHT"};
    const int voice = sys_pick(praise, 5);
    if (voice >= 0) {
      const uint32_t ms = say_sequence(&voice, 1);
      schedule(EV_NEXT_WORD, ms + 900);
    } else {
      fx(FX_OK);
      schedule(EV_NEXT_WORD, 1800);
    }
    return;
  }
  tries++;
  state = ST_BUSY;
  entry[0] = '\0';
  entry_len = 0;
  if (tries < MAX_TRIES) {
    set_display("TRY AGAIN");
    const int wrong = sys_find("WRONG TRY AGAIN");
    if (wrong >= 0) {                              /* 「間違い、もう一度」→ お題をもう一度 */
      const int seq[3] = {wrong, gap_clip, cur_word};
      const uint32_t ms = say_sequence(seq, 3);
      retry_speaks = false;
      schedule(EV_RETRY, ms + 300);
    } else {
      fx(FX_BAD);
      retry_speaks = true;
      schedule(EV_RETRY, 1100);
    }
  } else {
    attempted_count++;
    set_display("WRONG");
    const int bad = sys_find("THAT IS INCORRECT");
    const int spelling_of = sys_find("THE CORRECT SPELLING OF");
    if (bad >= 0 || spelling_of >= 0) {            /* 「不正解です。正しい綴りは <単語> ...」 */
      const int is_clip = find_word("IS");
      const int seq[5] = {bad, bad >= 0 ? gap_clip : -1, spelling_of, cur_word, is_clip};
      const uint32_t ms = say_sequence(seq, 5);
      schedule(EV_REVEAL_START, ms + 500);
    } else {
      fx(FX_BAD);
      schedule(EV_REVEAL_START, 1100);
    }
  }
}

/* ---- LETTERモード: 読み上げた文字と同じキーを押す ---- */
static void ask_letter(void)
{
  pending_event = EV_NONE;
  int candidates[26], n = 0;
  for (int i = 0; i < 26; ++i)
    if (letter_clip[i] >= 0) candidates[n++] = i;
  if (n == 0) {
    state = ST_IDLE;
    show_message("NO LETTERS", 1500);
    return;
  }
  int index = rand() % n;
  if (n > 1 && letter_target == 'A' + candidates[index]) index = (index + 1) % n;   /* 同じ文字が続かないように */
  const int pick = candidates[index];
  letter_target = (char)('A' + pick);
  letter_tries = 0;
  state = ST_LETTER;
  refresh_display();
  speech_enqueue(letter_clip[pick], true);
}

static void press_letter_answer(char ch)
{
  if (!(ch >= 'A' && ch <= 'Z')) {
    fx(FX_KEY);
    return;
  }
  char shown[8] = {ch, '\0'};
  set_display(shown);
  state = ST_BUSY;
  if (ch == letter_target) {
    correct_count++;
    attempted_count++;
    static const char *const praise[] = {"CORRECT", "THAT IS CORRECT", "YOU ARE CORRECT", "THAT IS RIGHT", "YOU ARE RIGHT"};
    const int voice = sys_pick(praise, 5);
    if (voice >= 0) {
      schedule(EV_LETTER_NEXT, say_sequence(&voice, 1) + 900);
    } else {
      fx(FX_OK);
      schedule(EV_LETTER_NEXT, 1500);
    }
    return;
  }
  letter_tries++;
  if (letter_tries < MAX_TRIES) {
    const int wrong = sys_find("WRONG TRY AGAIN");
    if (wrong >= 0) {
      const int seq[3] = {wrong, gap_clip, letter_clip[letter_target - 'A']};
      schedule(EV_LETTER_AGAIN, say_sequence(seq, 3) + 300);
    } else {
      fx(FX_BAD);
      schedule(EV_LETTER_AGAIN, 1000);
    }
  } else {                                         /* 正解を表示して次へ */
    attempted_count++;
    char answer_text[8] = {letter_target, '\0'};
    set_display(answer_text);
    const int clip = letter_clip[letter_target - 'A'];
    fx(FX_BAD);
    speech_enqueue(clip, true);
    schedule(EV_LETTER_NEXT, clip_ms(clip) + 1500);
  }
}

static void press_function(Func func)
{
  switch (func) {
    case F_OFF:
      done = true;
      break;
    case F_GO:
      if (state == ST_IDLE || state == ST_SAYIT) start_game();
      else if (state == ST_LETTER) ask_letter();   /* LETTERモード中は次の文字へ */
      else next_word();                            /* 出題中・結果表示中は次の問題へ */
      break;
    case F_SPELL:
      start_game();
      break;
    case F_REPEAT:                                 /* お題をもう一度言う */
      if (state == ST_LETTER) speech_enqueue(letter_clip[letter_target - 'A'], true);
      else if (state == ST_PROMPT && cur_word >= 0) speech_enqueue(cur_word, true);
      else fx(FX_KEY);
      break;
    case F_REPLAY:                                 /* 入力した文字を読み返す */
      if (state == ST_PROMPT && entry_len > 0) {
        char copy[24];
        snprintf(copy, sizeof(copy), "%s", entry);
        start_spell_out(copy, SPELL_ECHO);
      } else {
        fx(FX_KEY);
      }
      break;
    case F_CLUE:                                   /* 次の正しい1文字を足す */
      if (state == ST_PROMPT && mystery_mode) {    /* 次の抜けた文字を1つ正しく埋める */
        int k = 0;
        char fixed[24] = "";
        for (size_t i = 0; i < strlen(answer) && k < MAX_ENTRY; ++i) {
          if (!blank_at[i]) continue;
          if (k < entry_len && entry[k] == answer[i]) {
            fixed[k++] = answer[i];
            continue;
          }
          fixed[k++] = answer[i];
          break;
        }
        fixed[k] = '\0';
        snprintf(entry, sizeof(entry), "%s", fixed);
        entry_len = k;
        refresh_display();
        fx(FX_BLIP);
      } else if (state == ST_PROMPT) {
        size_t keep = spell_common_prefix(entry, answer);
        if (keep < strlen(answer) && keep < MAX_ENTRY) {
          entry[keep] = answer[keep];
          entry[keep + 1] = '\0';
          entry_len = (int)keep + 1;
        } else {
          entry[keep] = '\0';
          entry_len = (int)keep;
        }
        refresh_display();
        fx(FX_BLIP);
      }
      break;
    case F_SAYIT:
      if (state != ST_BUSY) {
        mystery_mode = false;
        secret_mode = false;
        state = ST_SAYIT;
        entry[0] = '\0';
        entry_len = 0;
        show_message("SAY IT", 900);
        fx(FX_KEY);
      }
      break;
    case F_ERASE:
      if ((state == ST_PROMPT || state == ST_SAYIT) && entry_len > 0) {
        entry[--entry_len] = '\0';
        refresh_display();
        fx(FX_KEY);
      }
      break;
    case F_ENTER:
      press_enter();
      break;
    case F_SCORE:
      if (state != ST_BUSY) {
        char text[32];
        snprintf(text, sizeof(text), "%d OF %d", correct_count, attempted_count);
        show_message(text, 1500);
        fx(FX_KEY);
      }
      break;
    case F_SECRET:                                 /* 音楽略称の出題モード */
      if (state != ST_BUSY) start_secret();
      break;
    case F_LETTER:                                 /* 読み上げた文字のキーを押すモード */
      if (state != ST_BUSY) {
        correct_count = 0;
        attempted_count = 0;
        mystery_mode = false;
        secret_mode = false;
        state = ST_BUSY;                           /* "LETTER" を表示してから出題 */
        set_display("LETTER");
        fx(FX_KEY);
        speech_enqueue(-1, true);
        schedule(EV_LETTER_NEXT, MODE_BANNER_MS);
      }
      break;
    case F_MYSTERY:
      if (state != ST_BUSY) start_mystery();
      break;
    default:
      break;
  }
}

static void activate_key(const Key *key)
{
  if (key->kind == K_FUNC) press_function((Func)key->arg);
  else press_char((char)key->arg);
}

static void process_events(void)
{
  if (pending_event != EV_NONE && time_reached(pending_due)) {
    const GameEvent event = pending_event;
    pending_event = EV_NONE;
    switch (event) {
      case EV_NEXT_WORD:
        next_word();
        break;
      case EV_RETRY:
        state = ST_PROMPT;
        refresh_display();
        if (retry_speaks) speech_enqueue(cur_word, true);
        break;
      case EV_LETTER_NEXT:
        ask_letter();
        break;
      case EV_LETTER_AGAIN:
        state = ST_LETTER;
        refresh_display();
        speech_enqueue(letter_clip[letter_target - 'A'], true);
        break;
      case EV_REVEAL_START:
        start_spell_out(answer, SPELL_REVEAL);
        break;
      case EV_SPELL_STEP:
        spell_step();
        break;
      case EV_SAY_WORD:
        if (cur_word >= 0) {
          speech_enqueue(cur_word, true);
          schedule(EV_NEXT_WORD, (uint32_t)(clips[cur_word].len * 1000 / SAMPLE_RATE) + 1500);
        } else {
          schedule(EV_NEXT_WORD, 500);
        }
        break;
      default:
        break;
    }
  }
  if (message_active && time_reached(message_until)) refresh_display();
}

/* ------------------------------------------------------------------ 画面 */

static void add_key(lv_obj_t *parent, const char *text, KeyKind kind, int arg,
                    int x, int y, int w, int h, uint32_t color, uint32_t text_color,
                    const lv_font_t *font)
{
  if (key_count >= KB_KEY_COUNT) return;
  keys[key_count++] = (Key){text, kind, arg, x, y, w, h};
  lv_obj_t *button = lv_button_create(parent);
  lv_obj_set_pos(button, x, y);
  lv_obj_set_size(button, w, h);
  lv_obj_set_style_radius(button, 14, LV_PART_MAIN);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_t *label = lv_label_create(button);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(text_color), 0);
  lv_obj_center(label);
}

static lv_obj_t *create_plain_button(lv_obj_t *parent, const char *text, int x, int y,
                                     int w, int h, uint32_t color, lv_obj_t **label_out)
{
  lv_obj_t *button = lv_button_create(parent);
  lv_obj_set_pos(button, x, y);
  lv_obj_set_size(button, w, h);
  lv_obj_set_style_radius(button, 10, LV_PART_MAIN);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_t *label = lv_label_create(button);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
  lv_obj_center(label);
  if (label_out) *label_out = label;
  return button;
}

static void build_keyboard(lv_obj_t *screen)
{
  static const char *const grid[40] = {
    "OFF", "GO", "REPLAY", "REPEAT", "CLUE", "MYSTERY", "SECRET", "LETTER", "SAY IT", "SPELL",
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J",
    "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T",
    "U", "V", "W", "X", "Y", "Z", "'", "-", "#", "^"
  };
  static const Func top_row[10] = {F_OFF, F_GO, F_REPLAY, F_REPEAT, F_CLUE,
                                   F_MYSTERY, F_SECRET, F_LETTER, F_SAYIT, F_SPELL};
  const uint32_t red = 0xEF3B36, yellow = 0xFAE62D, orange = 0xF58A25, blue = 0x0F4F9A;

  /* 青いキーボード板 */
  lv_obj_t *plate = lv_obj_create(screen);
  lv_obj_set_pos(plate, 10, 98);
  lv_obj_set_size(plate, plate_w, plate_h);
  lv_obj_set_style_bg_color(plate, lv_color_hex(0x1976C8), LV_PART_MAIN);
  lv_obj_set_style_border_width(plate, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(plate, 28, LV_PART_MAIN);

  for (int index = 0; index < 40; ++index) {
    const int col = index % 10, row = index / 10;
    const int x = kb_x + col * pitch_x, y = kb_y + row * pitch_y;
    const char *text = grid[index];
    if (row == 0) {
      add_key(screen, text, K_FUNC, top_row[col], x, y, key_w, key_h, red, 0x000000, &lv_font_montserrat_18);
    } else if (index >= 36) {                      /* 記号キー */
      if (text[0] == '#') add_key(screen, text, K_FUNC, F_SCORE, x, y, key_w, key_h, red, 0x000000, &lv_font_montserrat_22);
      else if (text[0] == '^') add_key(screen, text, K_FUNC, F_GO, x, y, key_w, key_h, red, 0x000000, &lv_font_montserrat_22);
      else add_key(screen, text, K_CHAR, text[0], x, y, key_w, key_h, red, 0x000000, &lv_font_montserrat_22);
    } else {
      const char c = text[0];
      const bool vowel = c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U';
      add_key(screen, text, K_LETTER, c, x, y, key_w, key_h, vowel ? yellow : orange, 0x000000, &lv_font_montserrat_34);
    }
  }

  /* 右パネル: 音量スライダー、ERASE、ENTER */
  lv_obj_t *vol = lv_label_create(screen);
  lv_label_set_text(vol, "VOL");
  lv_obj_set_style_text_font(vol, &lv_font_montserrat_18, 0);
  lv_obj_set_style_text_color(vol, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_pos(vol, panel_x + 6, kb_y + key_h / 2 - 11);
  volume_slider = lv_slider_create(screen);
  lv_obj_set_pos(volume_slider, slider_x, kb_y + key_h / 2 - 10);
  lv_obj_set_size(volume_slider, slider_w, 20);
  lv_slider_set_range(volume_slider, 0, 100);
  lv_obj_set_style_bg_color(volume_slider, lv_color_hex(0x0F4F9A), LV_PART_MAIN);
  lv_obj_set_style_bg_color(volume_slider, lv_color_hex(0xFAE62D), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(volume_slider, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
  volume_label = lv_label_create(screen);
  lv_obj_set_style_text_font(volume_label, &lv_font_montserrat_18, 0);
  lv_obj_set_style_text_color(volume_label, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_pos(volume_label, slider_x + slider_w + 14, kb_y + key_h / 2 - 11);

  add_key(screen, "ERASE", K_FUNC, F_ERASE, panel_x, kb_y + pitch_y, panel_w, key_h, blue, 0xFFFFFF, &lv_font_montserrat_22);
  add_key(screen, "ENTER", K_FUNC, F_ENTER, panel_x, kb_y + 2 * pitch_y, panel_w, 2 * key_h + (pitch_y - key_h), blue, 0xFFFFFF, &lv_font_montserrat_34);
}

/* ------------------------------------------------------------------ パッド入力 */

/* 左Pad1..4 = GO / REPEAT / ERASE / ENTER */
static const Func pad_functions[4] = {F_GO, F_REPEAT, F_ERASE, F_ENTER};

/* ※ここだけ制御ライブラリのヘッダーのフィールド名に依存する（pad-synthで動作確認済み） */
static void handle_event(const Fj1ControlMessage *message)
{
  if (message->event == FJ1_EVENT_ROTARY) {      /* 音量ノブ(target 3/4): 1ノッチ2% */
    if (message->target == 3 || message->target == 4) {
      int target_volume = atomic_load(&volume_percent) + (int)message->value * 2;
      if (selected_output >= 2 && target_volume > HEADPHONE_MAX_VOLUME) target_volume = HEADPHONE_MAX_VOLUME;
      set_volume(target_volume);
    }
    return;
  }
  if (message->event != FJ1_EVENT_BUTTON_STATE) return;
  const int pad = (int)message->target - FIRST_PAD_TARGET;
  if (pad < 0 || pad >= PAD_COUNT) return;
  if (message->value == 1) {
    if (pad < 4) press_function(pad_functions[pad]);
    else play_melody();                            /* 機能の無いパッドはメロディー */
    fj1_client_request(&client, FJ1_COMMAND_SET_LED, FIRST_PAD_TARGET + pad, 1, 0);
  } else if (message->value == 0) {
    fj1_client_request(&client, FJ1_COMMAND_SET_LED, FIRST_PAD_TARGET + pad, 0, 0);
  }
}

static int receive_message(void *context, const Fj1ControlMessage *message)
{
  (void)context;
  if (message->kind == FJ1_MESSAGE_RESPONSE && !message->success)
    fprintf(stderr, "fj1control: %s\n", message->error);
  else if (message->kind == FJ1_MESSAGE_EVENT)
    handle_event(message);
  return 0;
}

/* ------------------------------------------------------------------ タッチ */

static void touched(void *context, int x, int y)
{
  (void)context;
  const uint32_t now = lv_tick_get();
  /* 指を置いている間は通知が続く。前の通知から間があいたときだけ「新しいタップ」とする */
  const bool new_tap = now - last_touch_tick > TAP_GAP_MS;
  last_touch_tick = now;

  if (x >= exit_x && y >= 8 && y <= 8 + TOP_H) {
    if (new_tap) done = true;
    return;
  }
  if (y >= kb_y && y <= kb_y + key_h && x >= slider_x - 30 && x <= slider_x + slider_w + 30) {
    set_volume((x - slider_x) * 100 / slider_w);   /* 押している間は連続して音量を設定 */
    return;
  }
  if (!new_tap) return;
  if (x >= out_x && x <= out_x + OUT_W && y >= 8 && y <= 8 + TOP_H) {
    cycle_output();
    return;
  }
  for (int i = 0; i < key_count; ++i) {
    const Key *key = &keys[i];
    if (x >= key->x && x < key->x + key->w && y >= key->y && y < key->y + key->h) {
      activate_key(key);
      return;
    }
  }
}

static void on_signal(int signal_number)
{
  stop_signal = signal_number;
}

#ifndef SPELL_TALK_TEST
int main(int argc, char **argv)
#else
int spell_talk_main(int argc, char **argv)
#endif
{
  printf("fj1-spell-talk %s\n", FJ1_BUILD_VERSION);
  fflush(stdout);
  if (argc == 2 && strcmp(argv[1], "--version") == 0) return 0;
  if (argc != 1) {
    fprintf(stderr, "Usage: %s [--version]\n", argv[0]);
    return 2;
  }

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  srand((unsigned)time(NULL));

  if (save_dir_open("fj1-spell-talk", voice_dir, sizeof(voice_dir)) != 0) voice_dir[0] = '\0';
  printf("voice data folder: %s\n", voice_dir[0] ? voice_dir : "(none)");
  load_vocabulary();
  atomic_store(&fx_request, -1);
  atomic_store(&volume_percent, DEFAULT_VOLUME);

  lv_init();
  if (!app_display_open("/dev/fb0")) return 1;
  compute_layout(lv_display_get_horizontal_resolution(NULL), lv_display_get_vertical_resolution(NULL));
  last_touch_tick = lv_tick_get() - 1000;
  lv_obj_t *screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0xFFD21F), LV_PART_MAIN);
  lv_obj_set_style_text_color(screen, lv_color_hex(0x000000), LV_PART_MAIN);

  /* 蛍光表示管風のディスプレイ */
  lv_obj_t *display = lv_obj_create(screen);
  lv_obj_set_pos(display, kb_x, 8);
  lv_obj_set_size(display, display_w, 84);
  lv_obj_set_style_bg_color(display, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_border_width(display, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(display, 10, LV_PART_MAIN);
  display_label = lv_label_create(display);
  lv_label_set_text(display_label, "");
  lv_obj_set_style_text_font(display_label, &lv_font_montserrat_42, 0);
  lv_obj_set_style_text_color(display_label, lv_color_hex(0x5FD8FF), 0);
  lv_obj_align(display_label, LV_ALIGN_LEFT_MID, 16, 0);

  create_plain_button(screen, "OUT: Speaker", out_x, 8, OUT_W, TOP_H, 0x454B52, &out_label);
  create_plain_button(screen, "Exit", exit_x, 8, EXIT_W, TOP_H, 0xB02A2A, NULL);
  status_label = lv_label_create(screen);
  lv_obj_set_style_text_font(status_label, &lv_font_montserrat_18, 0);
  lv_obj_set_pos(status_label, out_x, 62);

  build_keyboard(screen);
  set_volume(DEFAULT_VOLUME);
  refresh_display();
  refresh_status();
  lv_refr_now(NULL);

  fj1_client_init(&client);
  atomic_store(&requested_output, 0);
  atomic_store(&reopen_request, true);
  pthread_t audio;
  if (pthread_create(&audio, NULL, audio_thread, NULL) != 0) {
    fprintf(stderr, "audio thread failed\n");
    return 1;
  }

  play_melody();                                   /* 起動音 */

  TouchInput touch;
  if (touch_input_open(&touch, "/dev/input/event2") != 0) {
    atomic_store(&audio_quit, true);
    pthread_join(audio, NULL);
    return 1;
  }

  int exit_code = 0;
  while (!done && !stop_signal) {
    if (touch_input_poll(&touch, touched, NULL) != 0) {
      exit_code = 1;
      break;
    }

    const int result = fj1_client_poll(&client, lv_tick_get(), receive_message, NULL);
    if (result == 1) {
      control_connected = true;
      refresh_status();
    } else if (result < 0) {
      fprintf(stderr, "fj1control: %s\n", client.error);
      control_connected = false;
      refresh_status();
    }

    process_events();

    pthread_mutex_lock(&status_mutex);
    if (audio_status_dirty) {
      snprintf(audio_text, sizeof(audio_text), "%s", audio_status);
      audio_status_dirty = false;
      pthread_mutex_unlock(&status_mutex);
      refresh_status();
    } else {
      pthread_mutex_unlock(&status_mutex);
    }

    lv_timer_handler();
    sleep_ms(5);
  }

  for (int pad = 0; pad < PAD_COUNT; ++pad)
    fj1_client_request(&client, FJ1_COMMAND_SET_LED, FIRST_PAD_TARGET + pad, 0, 0);
  for (int i = 0; i < 5; ++i) {
    fj1_client_poll(&client, lv_tick_get(), receive_message, NULL);
    sleep_ms(20);
  }
  const uint32_t bye_ms = play_melody();           /* 終了音: 鳴り終わるまで待つ */
  if (bye_ms > 0) sleep_ms((int)bye_ms + 300);
  atomic_store(&audio_quit, true);
  pthread_join(audio, NULL);
  fj1_client_close(&client);
  touch_input_close(&touch);
  for (int i = 0; i < clip_count; ++i) free(clips[i].pcm);
  return exit_code;
}
