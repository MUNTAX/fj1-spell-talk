# Third-party notices / 第三者の著作物

FJ1 Spell Talk is an **unofficial** app. It is not affiliated with, endorsed by, or sponsored by
Texas Instruments or by the provider of FJ1 (Musignal Inc.).
"Speak & Spell" is a trademark of Texas Instruments Incorporated; "FJ1" and its development kit belong
to their respective owners. These names appear only to describe what this app is inspired by and runs on.

FJ1 Spell Talk は非公式のアプリです。Texas Instruments 社、FJ1 の提供元(Musignal Inc.)とは関係ありません。
製品名・商標は各社のものです。

## ti_lpc (BrerDawg)
- https://github.com/BrerDawg/ti_lpc
- Copyright (C) 2019-2026 BrerDawg, et. al. — GNU GPL v2 or later
- `lpc.c` / `lpc.h` は `ti_lpc_cmd.cpp`(デコード処理)を、依存のないCに書き直したもの。
- `lpc_tables.h` は同プロジェクトのチップ定義(TMS5100 / 5110 / 5200 / 5220)から生成した係数表。
  元の表は MAME の `tms5110r.hxx` 由来と同プロジェクトに記されている。
- そのため、このアプリのソース全体を GPL v2 or later とする(`LICENSE`)。
  ソースを他の人に渡すときは、この表示と `LICENSE` を保ち、同じ条件で渡すこと。

## 実行ファイルに含まれるもの(ビルドして配布する場合)
このリポジトリには含めていない。ビルド時に FJ1 開発キットから取り込まれる。

| 名前 | ライセンス | 備考 |
|---|---|---|
| LVGL | MIT | ライセンス文の同梱が必要(開発キットの `lib/lvgl/LICENCE.txt`) |
| Montserrat フォント(LVGL内蔵) | SIL OFL 1.1 | 画面の文字 |
| libfj1(FJ1 の制御サービスとの通信) | MIT(Copyright (c) 2026 Musignal Inc.) | ライセンス文の同梱が必要(開発キットの `LICENSE`) |
| libasound(ALSA) | LGPL | 実機側のものを実行時に使う |

ソースだけを公開する場合、上の表のものは含まれない。実行ファイルを配る場合は、GPL に従い、
対応するソースの入手方法を示す必要がある。

## 音声データ
**このリポジトリには含めていない。** 利用者が自分で入手・変換する(README を参照)。
音声は TI 社の玩具の録音で、第三者の権利が残っている。変換した `words.txt` と `melodies/` は、
再配布しないこと。GPL はこのアプリの**コード**にだけ及ぶ。
