# tools/

| ファイル | 役割 |
|---|---|
| `make_words.py` | SampleSwap の `Speak and Spell` フォルダから、`words.txt` と `melodies/` を一括で作る |
| `wav2lpc.py` | WAV を TMS5100 形式の LPC データに変換する(`make_words.py` が内部で使う) |
| `test_wav2lpc.py` `test_make_words.py` | 上の2つのテスト(合成した音だけを使う。gcc と numpy が必要) |

必要なもの: Python 3 と numpy(Ubuntu: `sudo apt install python3-numpy`)。

## make_words.py

```sh
python3 tools/make_words.py --src "<...>/Speak and Spell" --secret-list secret_list.txt --listen listen
```
手順の全体は、トップの `README.md` の「音声データを用意する」を参照。
`--listen` を付けると、変換後の音(`A.wav`)と元の音(`A_orig.wav`)が組になって出る。聞き比べて確認する。

## wav2lpc.py(単体で使う)

```sh
# A.wav … Z.wav などが入ったフォルダを変換する。ファイル名がラベルになる(YOUR_SCORE.wav → "YOUR SCORE")
python3 tools/wav2lpc.py --dir wavs/ --out words_new.txt --listen listen/
```
- 先頭の `speak-and-spell-` は自動で取り除く(`--strip-prefix` で変更)。
- `--label-prefix '!'` でシステム音声用のラベルにする。`--skip '正規表現'` で変換しないファイルを指定する。
- 音の調整: `--preemph`(0〜0.95) / `--pitch-mode auto|keep|flat` / `--target-f0` / `--vthresh` / `--chip`。
  声が「ビー」と聞こえすぎるときは `--pitch-mode flat`、こもるときは `--preemph` を上げる。
- 入力のWAVは、サンプルレート・ビット数・モノステレオを問わない(8kHzに落として処理する)。

## PCで1語を聞く

```sh
make CC=gcc AR=ar BUILD_DIR=build/host wav
./build/host/lpc2wav words.txt A out.wav        # words.txt の A を out.wav に書き出す
```
