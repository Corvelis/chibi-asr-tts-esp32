# Keshin2D

ろてじんさんの [Keshin2D](https://github.com/rotejin/Keshin2D) で作ったキャラクターを3機種で表示します。音声の再生位置に合わせて口を動かします。

- `ailog.bin` は描画用のキャラクターです。声のモデルは [tools/models.json](../../tools/models.json) から別途取得します。
- `stage.cpp` と `RigRenderer.cpp` が表情と動きを描画します。
- [描画と素材のライセンス](LICENSE) · [フォントのライセンス](TouchSansJP-OFL.txt)

[導入手順](../../docs/install.md) のモデル準備時に描画データも自動で変換されます。素材を変更した場合は、変換とビルドをやり直してください。

The [setup script](../../tools/prepare.py) packs the character and text assets automatically. The rig contains no speech weights. See the [installation guide](../../docs/install.en.md).
