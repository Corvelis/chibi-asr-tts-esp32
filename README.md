# chibi-asr-tts-esp32

日本語 · [English](README.en.md)

**話しかけた日本語を画面に表示して、キャラクターが別の声で読み上げるデモです。** CoreP4X、CoreS3 搭載のｽﾀｯｸﾁｬﾝ、StopWatch で動作します。書き込み後は Wi-Fi、PC、microSD を使わず、本体だけで録音から再生まで行えます。

## 動作デモ

3本とも音声付きです。録音を止めてから読み上げるまでの待ち時間もそのまま収録しています。

### CoreP4X（9秒）

「僕が言ったことをそのまましゃべるよ」と話しかけると、録音を止めてから約2秒でキャラクターが同じ文を読み上げます。動画では録音の上限が5秒と表示されますが、現在は60秒です。

https://github.com/user-attachments/assets/9fc390e6-45fd-465d-a2e2-c834721c0e7e

[MP4 を開く](docs/demo/chibi-asr-tts-corep4x.mp4)

### CoreP4X と CoreS3 の比較（17秒）

同じ声を2台で録音し、順番に読み上げます。左が CoreP4X、右が CoreS3 です。

https://github.com/user-attachments/assets/734faf7a-956d-4027-bda7-9e5134c212df

[MP4 を開く](docs/demo/chibi-asr-tts-demo.mp4)

### StopWatch（19秒）

丸い画面で認識文を確認できます。録音から再生までの各処理にかかった時間も表示します。

https://github.com/user-attachments/assets/3f4ee0c1-73d6-4703-b72c-970e81978282

[MP4 を開く](docs/demo/chibi-asr-tts-stopwatch.mp4)

## 使い方

1. 「録音」をタップして、たとえば「今日はいい天気ですね」と話します。
2. 停止ボタンをタップします。録音は最長60秒で自動停止します。
3. 認識した文章が表示され、キャラクターが口を動かして読み上げます。「もう一度」で再生し、「−」「＋」で音量を調整できます。

話すときに文の間で少し間を空けると、長い発話も区切りやすくなります。マイクの音は16 kHzで取り込み、合成した音声は24 kHzで再生します。

## 導入する前に

**16 MiB のフラッシュと対応する区画構成が必要です。** まず [導入・復元ガイド](docs/install.md) で対象機種と書き換え範囲を確認してください。CoreP4X では内蔵の `files` 領域 4 MiB も使用します。工場出荷状態からの自動移行には対応していません。

| 端末 | 10秒の入力に対する処理時間の合計 | 合計 RTF |
| --- | ---: | ---: |
| CoreP4X | 4.734 秒 | 0.473 |
| CoreS3（ｽﾀｯｸﾁｬﾝ） | 22.824 秒 | 2.282 |
| StopWatch | 15.383 秒 | 1.538 |

4文のテスト音声を USB から入力した参考値です。合計は認識・読み推定・合成の処理時間です。CoreP4X は録音中にも処理を進めるため、停止後に待つ秒数とは異なります。[測定条件と内訳](docs/benchmark.md) · [モデル構成と実装](docs/implementation.md)

## 音声が返ってくるまで

- **chibi-asr** が音声から漢字かな交じりの文章とカナの読みを推定します。
- **chibi-yomi** が文脈に合わせて読みを決めます。推定した読みが音声認識のカナと異なる場合は、カナを使って発音を補います。画面には認識した文章を残し、文章が空の場合だけカナを表示します。
- **chibi-tts** が[デフォルトの声](https://huggingface.co/AILogDev/chibi-tts-ailog)で音声を合成します。[Keshin2D のキャラクター](examples/keshin2d/README.md)が再生に合わせて動きます。

マイクで録った音声は処理用のメモリで扱い、録音ファイルは作りません。聞き違いや読み間違いが起こることがあります。

テキストを入力して読み上げたい場合は [chibi-tts-esp32](https://github.com/Corvelis/chibi-tts-esp32) をご覧ください。

## ライセンス

コードは別途表示のある部分を除き [Apache-2.0](LICENSE) です。逆瀬川さんの chibi シリーズと nnnさんの [CoreP4X 向け ASR 実装](https://github.com/nnn112358/Chibi-ASR_for_M5CoreP4X) を利用しています。モデル、描画、フォントの出典とライセンスは [NOTICE](NOTICE) にまとめています。
