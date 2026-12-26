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

## 実行ファイルに含まれるもの
ソースのリポジトリには含めていない。ビルド時に FJ1 開発キットから取り込まれる。

| 名前 | ライセンス | 備考 |
|---|---|---|
| LVGL | MIT | 下に全文 |
| Montserrat フォント(LVGL内蔵) | SIL OFL 1.1 | `licenses/Montserrat-OFL.txt` |
| libfj1(FJ1 の制御サービスとの通信) | MIT | 下に全文 |
| libasound(ALSA)、GNU C ライブラリなど | LGPL 2.1 ほか | 実機側のものを実行時に使う |

対応するソースコード: <https://github.com/MUNTAX/fj1-spell-talk>(アプリ)、<https://fj1.musignal.co.jp/>(開発キット)

## 音声データ
**アプリにもリポジトリにも含めていない。** 利用者が自分で入手・変換する(MANUAL.md を参照)。
音声は TI 社の玩具の録音で、第三者の権利が残っている。変換した `words.txt` と `melodies/` は、
再配布しないこと。GPL はこのアプリの**コード**にだけ及ぶ。

## LVGL のライセンス

```text
MIT licence
Copyright (c) 2021 LVGL Kft

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## FJ1 ユーザーアプリ開発キット（libfj1）のライセンス

```text
MIT License

Copyright (c) 2026 Musignal Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
