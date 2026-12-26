# FJ1 Spell Talk 説明書

FJ1 の画面タッチとコントローラーで遊ぶ、しゃべるスペルクイズです。個人が作った**非公式**のアプリです。

> **はじめにお読みください**
> このアプリには、**音声データが入っていません**。入れただけでは、キーを押しても「ピコピコ」という効果音しか鳴らず、クイズもできません。
> 遊ぶには、PC で音声データを用意して、USBメモリに置く必要があります。手順は「[音声データを用意する](#音声データを用意する)」にあります。

> **English** — No voice data is included. Until you add it, the app only beeps and cannot ask questions.
> Convert the recordings yourself with the script on [GitHub](https://github.com/MUNTAX/fj1-spell-talk) and put
> `words.txt` and `melodies/` in `fj1-data/fj1-spell-talk/` on the USB drive that holds the app.

## 入れ方

1. ダウンロードした ZIP を、**展開せずにそのまま** USBメモリの `userapp` フォルダに置きます(なければ、いちばん上に作ります)。本体のソフトウェアは 0.9.5 以降が必要です。
2. FJ1 に挿し、ユーザーアプリの一覧から FJ1 Spell Talk を起動します。はじめてのときは「未信頼」の確認が出ることがあります。作者の鍵を確かめて起動します。
3. 表示窓に「NO VOICE DATA」と出れば、アプリは正しく動いています。続けて音声データを用意します。

用意した音声データによって、できることが増えます。

| 持っているもの | できること |
|---|---|
| 何もない | 起動・画面・音量・出力先の切り替え・パッド・ノブは動く。キーはピコピコ音だけ。SPELL と MYSTERY は「NO WORDS」、LETTER は「NO LETTERS」、SECRET は「NO SECRET」、SAY IT は「NO WORD」と表示して、出題はしない。起動・終了のメロディーも鳴らない |
| 文字 A〜Z だけ | キーを押すとその文字を発音する。LETTER モードで遊べる |
| 文字＋単語 | SPELL、MYSTERY、SAY IT で遊べる(正解・不正解はピコピコ音) |
| 文字＋略称リスト | SECRET で遊べる |
| 文字＋単語＋システム音声＋メロディー | すべて(正解のほめる声、やり直しの声、起動・終了のメロディー) |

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

PC に Python 3 と numpy が必要です。

1. [GitHub のページ](https://github.com/MUNTAX/fj1-spell-talk)の「Code」→「Download ZIP」で、変換の道具を PC にダウンロードして展開します。
2. Python を [python.org](https://www.python.org/) から入れます。
3. 展開したフォルダ(`README.md` があるところ)でターミナルを開き、次のように実行します。`--src` には、手順1で作ったフォルダを指定します。

Windows(PowerShell):

```powershell
py -m pip install numpy
py tools\make_words.py --src "$HOME\Downloads\Speak and Spell" --listen listen
```

macOS・Linux(numpy は、macOS では `pip3 install numpy`、Ubuntu では `sudo apt install python3-numpy`):

```sh
python3 tools/make_words.py --src "$HOME/Downloads/Speak and Spell" --listen listen
```

- 1〜2分ほどかかります。終わると、次のような表示が出ます。
  `文字 26 / 単語 約155 / システム音声 約19 / メロディー 4 / 略称 0`
- `words.txt` と `melodies/` ができます。
- 同じ発音の語は自動でまとめます(`FOR|FOUR`、`TO|TWO|TOO`)。長い読み上げ(`…AS IN…`)は使いません。

### 3. 聞いて確認する

`listen/` に、変換後の音(`A.wav`)と、元の音(`A_orig.wav`)が組になって出ます。聞き比べて、聞き取れるか確認します。
LPC なので、「ビー」というロボットのような声になるのは正常です。調整のしかたは、GitHub の `tools/README.md` にあります。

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

## 面倒な手順が必要な理由

1. 音声は、昔の玩具の実際の音声を録音したものです。録音した人や、元の製造者の権利が残っています。
   録音を配っているサイト(SampleSwap)自身も、権利がクリアであるとは保証していません。
2. LPC に変換したデータは、元の録音を別の形式で表しただけで、権利の上では元の録音と同じ扱いになります。
3. そのため、私にも、このアプリを配る人にも、変換済みのデータを配る権限がありません。
4. GPL が自由にするのは**コード**だけです。音声データには及びません。

そこで、コードと変換の手順だけを公開し、データは各自が自分の責任で用意する形にしています。
入手と利用が、サイトの利用条件や、お住まいの国の法律に合っているかは、あなた自身で確認してください。
変換したデータ(`words.txt`、`melodies/`)は、**再配布しないでください**。

## うまくいかないとき

| こんなとき | 試すこと |
|---|---|
| 「NO VOICE DATA」のまま | `words.txt` が、**アプリと同じ USBメモリ**の `fj1-data/fj1-spell-talk/` にあるか確かめ、アプリを起動し直す |
| 「NO SECRET」と出る | 略称のリストを付けて変換したか確かめる(「SECRET モードの出題リストを作る」) |
| 起動・終了のメロディーが鳴らない | `melodies` フォルダの WAV を確かめる(8/16/24/32ビットの PCM、8つまで) |
| 「検証失敗」で起動できない | アプリのフォルダの中身が変わっています。ZIP を置き直す |

## ご注意とライセンス

- TI 社、FJ1 の提供元(Musignal Inc.)とは関係ありません。「Speak & Spell」は Texas Instruments 社の商標です。
- 大きな音に気をつけて、自己責任でお使いください。このアプリを使ったことで起きた損害について、作者は責任を負いません。
- プログラムは GNU GPL v2 or later です(`LICENSE`)。ソースコードは <https://github.com/MUNTAX/fj1-spell-talk> で公開しています。
- 使っているソフトウェアとフォントは `THIRD_PARTY_NOTICES.md` にまとめています。音声データは、このライセンスの対象ではありません。
