/* 設定や記録の保存先。アプリのフォルダには書かない（書くと署名の検証に失敗し、次から起動できなくなる）。
 *   アプリが <USB>/userapp/<フォルダ>/ にあるとき：<USB>/fj1-data/<name>/
 *   そこに書けないとき                         ：$HOME/fj1-data/<name>/
 * どちらも使えなければ /tmp/fj1-data/<name>/（電源を切ると消える） */
#ifndef SAVE_DIR_H
#define SAVE_DIR_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SAVE_DIR_ROOT "fj1-data"

/* base/fj1-data/name を作り、書き込めれば 0 */
static inline int save_dir_try(const char *base, const char *name, char *out, size_t size)
{
  int n = snprintf(out, size, "%s/" SAVE_DIR_ROOT, base);
  if (n < 0 || (size_t)n >= size) return -1;
  mkdir(out, 0755);
  n = snprintf(out, size, "%s/" SAVE_DIR_ROOT "/%s", base, name);
  if (n < 0 || (size_t)n >= size) return -1;
  mkdir(out, 0755);
  return access(out, W_OK | X_OK);
}

/* app_path（アプリのフォルダか実行ファイル）から保存先を決めて作る。0＝成功 */
static inline int save_dir_from(const char *app_path, const char *name, char *out, size_t size)
{
  char base[4096];
  if (app_path && app_path[0] == '/' && strlen(app_path) < sizeof(base)) {
    strcpy(base, app_path);
    char *cut = strstr(base, "/userapp/");
    if (cut && cut != base) {
      *cut = '\0';
      if (save_dir_try(base, name, out, size) == 0) return 0;
    }
  }
  const char *home = getenv("HOME");
  if (home && home[0] == '/' && home[1] && save_dir_try(home, name, out, size) == 0) return 0;
  return save_dir_try("/tmp", name, out, size);
}

static inline int save_dir_open(const char *name, char *out, size_t size)
{
  const char *source = getenv("FJ1_APP_SOURCE_DIR");
  if (source && strstr(source, "/userapp/")) return save_dir_from(source, name, out, size);
  char exe[4096];
  const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
  exe[n > 0 ? n : 0] = '\0';
  return save_dir_from(exe, name, out, size);
}

#endif
