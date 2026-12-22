# 実装と検証

[トップ](../README.md) · [処理時間](benchmark.md)

## 3つのモデル

[モデル準備ツール](../tools/prepare.py) は3機種分のデータをまとめて生成します。入力ファイルのリビジョンと SHA-256 は [models.json](../tools/models.json) で固定しています。

| 処理 | 端末で使う構成 |
| --- | --- |
| [chibi-asr](https://huggingface.co/simulacra-inc/chibi-asr) | 12層のエンコーダーと文章・カナの2系統の CTC 出力。行単位で量子化し、Conformer ブロックの対象行列は10段階の値を4ビットで格納 |
| [chibi-yomi](https://huggingface.co/simulacra-inc/chibi-yomi) | 日本語の認識結果に合わせて文字表を4,605項目に縮小。文脈から読みとアクセントを推定。英単語辞書は非搭載 |
| [chibi-tts](https://huggingface.co/AILogDev/chibi-tts-ailog) | 追加学習した話者モデルと蒸留デコーダー。24 kHz、モノラル |

[区間分割](../core/segment.hpp) は5秒分の入力から静かな区間を探します。無音がなければ音量が小さい位置で分けるので、文の途中で区切られることもあります。

## 機種ごとの処理

- [CoreP4X](../boards/corep4x/main/main.cpp) は録音タスクが確定した区間から認識と読み推定を進めます。モデルはアプリの空き、読みモデル用の区画、`files` に分けて格納します。
- [CoreS3 と StopWatch](../boards/s3/src/main.cpp) は録音終了後に最大4区間ずつ処理します。量子化後のモデルを rANS で可逆圧縮し、層ごとに展開します。録音、認識、読み推定、合成の処理でメモリを再利用します。

[書き込み範囲](../tools/images.py) はビルド結果とバックアップを照合して決めます。アプリ外でモデルに使う最初のアドレスは `0x330000` です。アプリのサイズ上限は CoreP4X と StopWatch が `0x310000`、CoreS3 が `0x320000` です。ビルドツール上の空き容量にはモデル用の領域も含まれるため、必ず `plan` まで実行してください。

## 端末を使わないテスト

```sh
python tests/test_tools.py
c++ -std=c++17 tests/test_segment.cpp -o work/test_segment
work/test_segment
```

区間分割のテストは[モデル準備](install.md)後に作成される `work/` を使用します。さらに、ビルド後に対応する端末の導入前バックアップがある場合は、メモリ上で書き込みと復元を試せます。

```sh
python tests/test_layout.py --board "$BOARD" --image "$BACKUP/flash.bin"
```

このテストは USB を開きません。バックアップ自体に変更を加えず、機種の取り違え、保護領域への書き込み、途中で切断された場合の復元を確認します。
