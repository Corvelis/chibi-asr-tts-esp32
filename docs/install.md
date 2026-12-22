# 導入と復元

[トップ](../README.md) · [English](install.en.md)

## 1. 対応する端末を確認する

書き込みツールは [chibi-tts-esp32 v1.1.0](https://github.com/Corvelis/chibi-tts-esp32/tree/v1.1.0) と同じ区画構成を対象にしています。動作中のアプリとデータの一部を置き換えます。元のアプリを再び使うときは、バックアップから復元します。

| 機種 | `--board` | 条件と注意点 |
| --- | --- | --- |
| CoreP4X | `corep4x` | ESP32-P4 rev. 3.x。アプリ、読みモデルの領域、**`files` の全4 MiB**を使用 |
| CoreS3 搭載のｽﾀｯｸﾁｬﾝ | `cores3` | ESP32-S3。アプリ区画内にファームとモデルを格納 |
| StopWatch | `stopwatch` | ESP32-S3。アプリと読みモデルの区画を使用。製造情報とクラッシュダンプの領域は保持 |

いずれもフラッシュは16 MiBです。セキュアブート、フラッシュ暗号化を有効にした端末は対象外です。ブートローダーや区画表は書き換えません。既存の構成が未対応の場合は `plan` で停止します。区画表の変更や全消去は行わないでください。

## 2. モデルを準備する

macOS または Linux のシェルで、リポジトリの先頭から実行します。Python 3.10〜3.12、curl、C++17 コンパイラを用意してください。

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python tools/prepare.py
```

初回は [取得先一覧](../tools/models.json) の6ファイルを自動で取得し、SHA-256 を照合します。入力は `.cache/`、変換結果は `work/` に保存します。取得済みなら `python tools/prepare.py --offline` でも変換できます。

## 3. 対象機種をビルドする

ビルドツールを設定した別のターミナルで、次のうち必要なコマンドだけを実行します。初回はライブラリの取得に通信が必要です。

| 機種 | ツール | コマンド |
| --- | --- | --- |
| CoreP4X | ESP-IDF 6.0.0、esp32p4 | `idf.py -C boards/corep4x build` |
| CoreS3 | PlatformIO Core 6 | `pio run -d boards/s3 -e stack` |
| StopWatch | PlatformIO Core 6 | `pio run -d boards/s3 -e watch` |

**書き込みには下の専用ツールを使います。** 通常の `idf.py flash` や PlatformIO の Upload では、アプリ外のモデルの配置と保護領域の確認ができません。

## 4. 全体を保存し、書き込み範囲を確認する

手順2のターミナルに戻り、シリアルモニターを閉じて対象機を USB 接続します。

```sh
python -m serial.tools.list_ports -v
```

次は CoreP4X の例です。`BOARD` と `PORT` は実際の機種と接続先に変更します。`BACKUP` はリポジトリの外にある**まだ存在しない**ディレクトリを指定します。

```sh
BOARD=corep4x
PORT=/dev/ttyACM0
BACKUP="$HOME/chibi-backups/$BOARD-$(date +%Y%m%d-%H%M%S)"
echo "$BACKUP"
python tools/flash.py backup --board "$BOARD" --port "$PORT" --backup "$BACKUP"
python tools/flash.py plan --board "$BOARD" --backup "$BACKUP"
```

`backup` は16 MiB全体を読み出して端末と照合します。`plan` は保存したデータとビルド結果を使って、変更する範囲を表示します。端末には接続しません。バックアップには個人の設定が含まれることがあります。**保存先を控え、ディレクトリごと非公開で保管してください。**

## 5. 書き込む

表示された範囲を置き換えてよければ、次を実行します。完了するまで USB と電源を外さないでください。

```sh
python tools/flash.py install --board "$BOARD" --port "$PORT" --backup "$BACKUP" --yes
```

機器や内容がバックアップと違う場合は停止します。端末の内容が変わった場合は別の保存先で手順4からやり直します。書き込み後に全16 MiBを照合します。再起動したら「録音」をタップし、短い文で表示と音を確認します。

## 6. 元のアプリに戻す

同じ端末と、導入時に使用した `BACKUP` を指定します。再接続した場合はポート名も確認します。モデルやビルド成果物は不要です。

```sh
python tools/flash.py restore --board "$BOARD" --port "$PORT" --backup "$BACKUP" --yes
```

導入時に変更したセクターだけを戻します。対象外の設定領域などは現在のまま残ります。書き込み中の切断で通常の復元が止まる場合だけ、同じ復元コマンドに `--recover` を追加できます。変更対象内の新しいデータは失われます。別のファームを入れた後には使わないでください。
