# FJ1 Spell Talk

FJ1 の画面タッチとコントローラーで遊ぶ、しゃべるスペルクイズです。
昔の音声学習玩具にヒントを得た、**非公式**のユーザーアプリです。

> **English summary** — An unofficial talking spelling game for the FJ1 standalone DJ device
> (touch keyboard, spelling quiz, letter quiz, fill-in-the-blank quiz, acronym quiz).
> Speech is played from TMS5100-style LPC data decoded by a C rewrite of
> [BrerDawg/ti_lpc](https://github.com/BrerDawg/ti_lpc), so the **source is GPL v2 or later**.
> **No voice data is included.** You fetch the recordings yourself from SampleSwap and convert them
> with the supplied script (steps below). Without them the app starts, but cannot ask questions.
> Not affiliated with Texas Instruments or the provider of FJ1.

## 非公式であることと、名前について

- TI 社、FJ1 の提供元(Musignal Inc.)とは関係ありません。
- 「Speak & Spell」は Texas Instruments 社の商標です。このアプリは、その名前も、画像も、音声データも同梱していません。
- 画面は、FJ1 の横長の画面に合わせて作ったものです。

## 音声データは含まれていません(重要)

コード(GPL v2 以降)だけを公開しています。**音声と単語の定義は含みません。**
全機能で遊ぶには、あとの「[音声データを用意する](#音声データを用意する)」で、自分で入手して変換します。

用意しなかった場合の動作(待ち受けのときは「NO VOICE DATA」と表示します):

| 持っているもの | できること |
|---|---|
| 何もない | 起動・画面・音量・出力先の切り替え・パッド・ノブは動く。キーはピコピコ音だけ。SPELL と MYSTERY は「NO WORDS」、LETTER は「NO LETTERS」、SECRET は「NO SECRET」、SAY IT は「NO WORD」と表示して、出題はしない。起動・終了のメロディーも鳴らない |
| 文字 A〜Z だけ | キーを押すとその文字を発音する。LETTER モードで遊べる |
| 文字＋単語 | SPELL、MYSTERY、SAY IT で遊べる(正解・不正解はピコピコ音) |
| 文字＋略称リスト | SECRET で遊べる |
| 文字＋単語＋システム音声＋メロディー | すべて(正解のほめる声、やり直しの声、起動・終了のメロディー) |

簡易的に遊べるモード(音なしで単語を文字で出す、など)は、用意していません。

### 面倒な手順が必要な理由

1. 音声は、昔の玩具の実際の音声を録音したものです。録音した人や、元の製造者の権利が残っています。
   録音を配っているサイト(SampleSwap)自身も、権利がクリアであるとは保証していません。
2. LPC に変換したデータは、元の録音を別の形式で表しただけで、権利の上では元の録音と同じ扱いになります。
3. そのため、私にも、このリポジトリを公開する人にも、変換済みのデータを配る権限がありません。
4. GPL が自由にするのは**コード**だけです。音声データには及びません。

そこで、コードと変換の手順だけを公開し、データは各自が自分の責任で用意する形にしています。
入手と利用が、サイトの利用条件や、お住まいの国の法律に合っているかは、あなた自身で確認してください。
変換したデータ(`words.txt`、`melodies/`)と、それを埋め込んでビルドした実行ファイルは、**再配布しないでください**。

## 遊び方

### 画面

```
[ 表示窓 ]                                   [OUT: Speaker] [Exit]
OFF GO REPLAY REPEAT CLUE MYSTERY SECRET LETTER SAY IT SPELL | 音量スライダー
A B C D E F G H I J                                          | ERASE
K L M N O P Q R S T                                          | ENTER
U V W X Y Z ' - # ^                                          |
```

| キー | 動作 |
|---|---|
| A〜Z | 文字を入力。その文字を読み上げる |
| `'` `-` | 記号の入力(効果音のみ) |
| SPELL / `^` | スペルクイズを始める(「SPELL」と表示して、少しあとにお題を発音) |
| GO | 出題中は次の問題へ。停止中はスペルクイズを始める |
| REPEAT | お題をもう一度言う |
| REPLAY | 入力した文字を1文字ずつ読み返す |
| CLUE | 次の正しい1文字を足す |
| ERASE | 1文字消す |
| ENTER | 答え合わせ(SAY IT では単語を発音) |
| SAY IT | 入力した単語を発音するモード |
| MYSTERY | 一部の文字が抜けた単語を出題するモード |
| SECRET | 略称(DAW など)を、1文字ずつ読み上げて出題するモード |
| LETTER | 読み上げた文字と同じキーを押すモード |
| `#` | 点数(正解数 OF 出題数)を表示 |
| OFF / Exit | 終了する(メロディーがあれば鳴らす) |
| OUT | 出力先を切り替える(Speaker → Line Out → Headphone 1 → Headphone 2) |
| 音量スライダー | 音量(ヘッドフォンは上限69%) |

### スペルクイズ(SPELL)
1. お題の単語が発音されます。綴りを入力して ENTER を押します。
2. 正解なら、ほめる声が鳴って次の問題へ進みます。
3. 1回目の間違いは「WRONG TRY AGAIN」とお題をもう一度言います。
4. 2回続けて間違えると、正しい綴りを読み上げて表示し、もう一度単語を発音して次へ進みます。
5. 同じ発音の別の綴り(例: `ISLE` と `AISLE`)は、`words.txt` に書いておけば、どちらも正解にできます。

### 穴埋めクイズ(MYSTERY)
`CO_O_` のように一部が `_` になった綴りが出ます。抜けた文字だけを左から順に入力し、すべて埋めて ENTER を押します。
CLUE は次の抜けた文字を入れます。流れは SPELL と同じです(別解は使えません)。

### 入力した単語を発音(SAY IT)
綴りを入力して ENTER を押すと、その単語を発音します。`words.txt` にない単語は「NO WORD」と表示します。

### 文字クイズ(LETTER)
読み上げた文字と同じキーを押します。2回間違えると正解を見せて次へ進みます。GO で次の文字、REPEAT でもう一度発音します。

### 略称クイズ(SECRET)
略称(例: DAW、EDM)を、1文字ずつ読み上げます。聞こえた文字を入力して ENTER で答え合わせです。
何を出題するかは、自分で作ったリストで決まります(音楽関係である必要はありません)。
リストの作り方は、あとの「[SECRET モードの出題リストを作る](#secret-モードの出題リストを作る)」を見てください。
読み方が違う略称でも、文字を1つずつ読み上げます。

### FJ1 のコントローラー

| 操作 | 動作 |
|---|---|
| 左パッド 1〜4 | GO / REPEAT / ERASE / ENTER |
| 右パッド 1〜4 | 割り当てなし(メロディーがあれば鳴る) |
| 音量ノブ | 回すと1ノッチ2%ずつ音量が変わる |

## ビルドと配置

必要なもの: FJ1 のユーザーアプリ開発キット(0.1.4 以降)、本体のソフトウェア 0.9.5 以降の FJ1、USBメモリ。
開発キットは [Musignal のサイト](https://fj1.musignal.co.jp/) から入手します。このリポジトリには含まれていません。

1. 開発キットの `apps/` に、このフォルダを `apps/fj1-spell-talk/` という名前で置きます。
2. 署名用の鍵を作ります(はじめての1回だけ。もう持っている人は、その鍵を使います)。
   本体 0.9.5 からは、**署名のないアプリは起動できません**。自分だけで使う場合も必要です。
   ```sh
   (umask 077; openssl genpkey -algorithm Ed25519 -out "$HOME/fj1-signing-key.pem")
   ```
   この鍵は秘密の鍵です。USBメモリや Git に入れず、人にも渡さないでください。
3. 開発キットのいちばん上のフォルダで、署名つきでビルドします。`<自分の名前>` は、自分だけの名前に変えます。
   ```sh
   SIGNING_KEY="$HOME/fj1-signing-key.pem" docker/fj1-sdk make -j4 -C apps/fj1-spell-talk install APP_ID=io.github.<自分の名前>.fj1-spell-talk
   ```
4. できた `dist/userapp/fj1-spell-talk/` を、USBメモリの `userapp/` にフォルダごとコピーします。
   前の版が入っているときは、上書きせずに、前のフォルダを消してからコピーします。
5. FJ1 のランチャーから起動します。はじめてのときは「未信頼」の確認が出るので、自分の鍵の指紋か確かめて起動します。

ビルドしたあとで `dist/userapp/fj1-spell-talk/` の中のファイルを変えると「検証失敗」になり、起動できません。

音声データは、ビルドのあとで USBメモリに置けます(下の手順)。`words.txt` と `melodies/` をこのフォルダ(`Makefile` と同じ場所)に置いてからビルドすると、
実行ファイルに埋め込むこともできます。両方あるときは、USBメモリのほうを使います。埋め込んだ実行ファイルは、再配布しないでください。

## 音声データを用意する

### 1. 音源を入手する

音源は SampleSwap の次の場所にあります。

<https://sampleswap.org/filebrowser-new.php?d=VOCALS+and+SPOKEN+WORD%2FSpeak+and+Spell%2F>

1. サイトの利用条件と、同じフォルダの `READ ME.html`(権利に関する案内)を**自分で読み**、問題がないことを確認します。
   ダウンロードには、無料の登録が必要なことがあります。
2. 次の3つのフォルダのWAVを、ダウンロードします。
   - `ALPHABET` — A〜Z(26ファイル)
   - `WORDS` — 単語(約165ファイル)
   - `OPERATING SYSTEM` — 「CORRECT」などの声と、起動メロディー(約23ファイル)
   - `NUMBERS` と `CIRCUITBENT` は使いません。
3. 次のように、`Speak and Spell` という名前のフォルダにまとめます(フォルダ名もファイル名もそのまま)。

```
Speak and Spell/
├─ ALPHABET/            speak-and-spell-A.wav … speak-and-spell-Z.wav
├─ WORDS/               speak-and-spell-ABOVE.wav …
└─ OPERATING SYSTEM/    speak-and-spell-CORRECT.wav … speak-and-spell-STARTUP_MELODY_1.wav …
```

### 2. 変換する

Python 3 と numpy が必要です(Ubuntu: `sudo apt install python3-numpy`)。
ダウンロードしたこのリポジトリのフォルダ(`README.md` と同じ場所)で実行します。

```sh
python3 tools/make_words.py --src "/mnt/c/Users/<あなた>/Downloads/Speak and Spell" --listen listen
```

- WSL では、Windows の `C:\Users\<あなた>\...` が `/mnt/c/Users/<あなた>/...` になります。
- 1〜2分ほどかかります。終わると、次のような表示が出ます。
  `文字 26 / 単語 約155 / システム音声 約19 / メロディー 4 / 略称 0`
- `words.txt` と `melodies/` ができます。
- 同じ発音の語は自動でまとめます(`FOR|FOUR`、`TO|TWO|TOO`)。長い読み上げ(`…AS IN…`)は使いません。

### 3. 聞いて確認する

`listen/` に、変換後の音(`A.wav`)と、元の音(`A_orig.wav`)が組になって出ます。聞き比べて、聞き取れるか確認します。
LPC なので、「ビー」というロボットのような声になるのは正常です。調整のしかたは `tools/README.md` にあります。

### 4. USBメモリに置く

アプリを入れた USBメモリの、`fj1-data/fj1-spell-talk/` に置きます(フォルダは、アプリを一度起動すると自動でできます)。
アプリのフォルダ(`userapp` の中)には入れないでください。中身が変わると「検証失敗」になり、起動できなくなります。

```
USBメモリ/
├─ userapp/                 アプリ
└─ fj1-data/
   └─ fj1-spell-talk/
      ├─ words.txt
      └─ melodies/          STARTUP_MELODY の WAV
```

FJ1 に挿してアプリを起動すると読み込みます。表示窓の「NO VOICE DATA」が「PRESS SPELL」に変われば成功です。
ビルドし直す必要はありません。

## SECRET モードの出題リストを作る

SECRET モードは、**略称を1文字ずつ読み上げて出題する**モードです。出題する略称は、自分で作るリストで決まります。
音楽関係である必要はありません(同梱のサンプルは、音楽関係の略称です)。リストは同梱していません
(書き方のサンプルとして、抜粋11語の `secret_list.sample.txt` だけを同梱しています)。
リストを作らなければ、SECRET は「NO SECRET」と表示します。

**新しい音声データは要りません。** `DAW=D,A,W` と書くと、すでに変換済みの `D`、`A`、`W` の音声を順につなぎます。
そのため、A〜Z の文字だけで書ける略称が対象です(数字のキーはないので、数字を含む略称は答えられません)。

1. `secret_list.sample.txt` を `secret_list.txt` という名前でコピーし、出題したい略称に書き換えます。
   - 1行に1つ、`略称=部品,部品,部品` の形で書きます。`=` の前後に空白を入れません。
   - `#` から行末はコメントです。大文字小文字は区別しません。
   - 部品には、A〜Z の文字か、`words.txt` にある単語のラベルを使えます(下の `FJONE` の例)。
   - 略称をそのまま `DAW` とだけ書いても、`DAW=D,A,W` と同じ意味になります(文字を1つずつに分ける短縮形)。
   ```
   # DTM・音響機材
   DAW=D,A,W
   VST=V,S,T
   BPM=B,P,M
   LFO=L,F,O
   # ジャンル
   EDM=E,D,M
   IDM=I,D,M
   # 読み方を明示する例(部品に単語のラベルを使う)
   FJONE=F,J,ONE
   ```
2. 変換のときに、`--secret-list` を付けます。
   ```sh
   python3 tools/make_words.py --src "<...>/Speak and Spell" --secret-list secret_list.txt
   ```
3. 略称は、1文字ずつ A〜Z の読み上げをつなぐので、新しい音声データは要りません。
   部品が見つからない略称は、警告を出して除かれます。

## words.txt の書式

`make_words.py` が書くので、普通は編集する必要はありません。手で足すときは `words.sample.txt` を見てください。
`words.sample.txt` は、合成したダミー音(本物の音声ではない)で `A:` `B:` `ABOVE:` `FOR|FOUR:` `!CORRECT:` と、SECRET の `ABA:=A,B,A` を入れたものです。
これを `words.txt` という名前にして USBメモリに置くと、次のようになります。

- A キー、B キーを押すと、その文字の代わりにダミー音が鳴る。ほかのキーはピコピコ音のまま
- SPELL で、ダミー音の `ABOVE` か `FOR` が出題される(答えは ABOVE、FOR / FOUR)
- 正解すると、`CORRECT` の代わりにダミー音が鳴る
- SECRET で、ダミー音の A、B、A が鳴る(答えは ABA)。LETTER は A か B が出題される

本物の音声は、上の手順で `make_words.py` が同じ形式の `words.txt` を作ります(1行が数百バイトになります)。

## ファイル構成

| ファイル | 内容 |
|---|---|
| `main.c` | アプリ本体(画面、ゲーム、音声エンジン、パッドとノブ) |
| `lpc.c` `lpc.h` | LPC デコーダー(ti_lpc の C 書き直し)と 8k→48kHz のアップサンプラー |
| `lpc_tables.h` | TMS5100 / 5110 / 5200 / 5220 の係数表 |
| `spell.h` | スペル判定の補助関数 |
| `wavload.c` `wavload.h` | メロディーの WAV の読み込み |
| `save_dir.h` | 音声データを置くフォルダ(`fj1-data`)を決める |
| `MANUAL.md` | ストアから入れた人向けの説明書(アプリと一緒に入る) |
| `Makefile` `manifest.yaml` `icon.png` | ビルドと、FJ1 アプリの定義 |
| `tools/make_words.py` | 音源のフォルダから `words.txt` と `melodies/` を作る |
| `tools/wav2lpc.py` | WAV から LPC への変換 |
| `tools/test_*.py` `tests/` | テスト(音声データを使わない) |
| `words.sample.txt` `secret_list.sample.txt` | 書式のサンプル |
| `LICENSE` `THIRD_PARTY_NOTICES.md` | GPL v2 の全文と、第三者の表示 |

## テスト

音声データも FJ1 の開発キットも要りません。gcc と Python 3 と numpy があれば実行できます。

```sh
make CC=gcc AR=ar BUILD_DIR=build/host test      # デコーダーとスペル判定
python3 -I tools/test_wav2lpc.py                  # 変換ツール
python3 -I tools/test_make_words.py               # 一括変換(合成した音で試験)
```

## ライセンス

- GNU General Public License v2 or later(`LICENSE`)。Copyright (C) 2026 mutchy。
- LPC デコーダーは [BrerDawg/ti_lpc](https://github.com/BrerDawg/ti_lpc)(GPL v2 or later)を C に書き直したものです。
- 実行ファイルに入る LVGL などの扱いは `THIRD_PARTY_NOTICES.md` を見てください。
- 音声データは、このライセンスの対象ではありません(上の「面倒な手順が必要な理由」)。
