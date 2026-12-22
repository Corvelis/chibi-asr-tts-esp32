# 音声認識から読み上げまでの処理時間

[トップ](../README.md) · [English](#english) · [CSV](benchmark.csv)

10秒の音声を USB で送り、スピーカーを鳴らさずに合成まで実行した実機の参考値です。各機種1回の記録です。CoreP4X の測定後に字幕の表示処理を更新しています。

| 機種 | 認識 | 読み推定 | 合成 | 処理合計 | 生成音声 | 合計 RTF |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CoreP4X | 3.678 秒 | 0.585 秒 | 0.471 秒 | 4.734 秒 | 8.469 秒 | 0.4734 |
| CoreS3 | 15.940 秒 | 4.760 秒 | 2.124 秒 | 22.824 秒 | 8.479 秒 | 2.2824 |
| StopWatch | 10.955 秒 | 2.932 秒 | 1.496 秒 | 15.383 秒 | 8.479 秒 | 1.5383 |

**合計 RTF =（認識時間 ＋ 読み推定時間 ＋ 合成時間）÷ 入力音声の長さ**。録音、USB 転送、再生の時間を除きます。音声合成だけを比べる場合は、合成時間を生成音声の長さで割ります。

入力は「こんにちは、あいろぐだよ。」「おはようございます。」「今日はいい天気ですね。」「明日も一緒に頑張ろうね。」の合成音声です。文間に無音をほぼ均等に挿入して10秒に揃えています。CoreP4X は録音と同じ速さで処理側に音声を渡し、CoreS3 と StopWatch は全体を受け取ってから処理しています。すべて直前に別の短文を処理済みです。

実際の処理時間は声や間の長さ、文章の区切りで変わります。認識精度を測るには、別途、正解文と認識文の比較が必要です。

## 手元の音声で測る

[導入ガイド](install.md) の環境で、0.25〜60秒、16 kHz、モノラル、16ビット整数 PCM の WAV を用意します。端末が待機画面になってから実行してください。`--paced` は CoreP4X のみ指定できます。

```sh
python tools/bench.py --board corep4x --port "$PORT" --paced sample.wav
python tools/bench.py --board cores3 --port "$PORT" sample.wav
python tools/bench.py --board stopwatch --port "$PORT" sample.wav
```

指定したファイルだけを端末へ送ります。端末のマイクは使いません。出力はミリ秒と RTF の CSV です。端末の画面や USB の診断ログには認識した文章が出るため、個人情報を含む音声の扱いに注意してください。

## English

The table lists ASR, reading prediction, synthesis, their sum, output duration (all in seconds) and total RTF, in that order. [CSV](benchmark.csv) uses milliseconds. Each row comes from one USB test on hardware after a shorter utterance. The CoreP4X measurement predates a caption display change.

Total RTF divides the sum of the three processing stages by input duration. It excludes recording, USB transfer and playback. For TTS alone, divide synthesis time by output duration. Neither ratio measures transcription accuracy or time to first sound.

Four synthetic sentences separated by silence form a 10-second test. CoreP4X simulates live capture. Both S3 boards process the complete clip in a batch. To try your own file, use the commands above with a mono, 16-bit PCM WAV at 16 kHz, 0.25 to 60 seconds long. Only CoreP4X supports `--paced`. The tool uses no microphone or speaker. Transcripts can appear on screen and in device diagnostics.
