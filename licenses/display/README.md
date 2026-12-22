# 画面表示に使用するフォントとライブラリ

## 日本語の表示

3機種の日本語表示には、M5GFX の `lgfxJapanGothic_20` を使います。これは IPAゴシック（`ipag.ttf`）から変換されたデータで、[IPAフォントライセンスv1.0](IPA_Font_License_Agreement_v1.0.txt) が適用されます。

Copyright(c) Information-technology Promotion Agency, Japan (IPA), 2003-2011.

配布 ZIP では、このフォルダに変換後の配列 `lgfx_font_japan_gothic_20.c`、M5GFX の文字マップ `ja.map` と変換手順 `conversion.md` を収録しています。[M5GFX の変換元資料](https://github.com/m5stack/M5GFX/tree/ad9b814264d4e2000e9f30070002310bbccaffc9/src/lgfx/Fonts/IPA) も参照できます。

### オリジナルに置き換える方法

1. [IPAフォントの配布ページ](https://moji.or.jp/ipafont/ipa00303/) から IPAゴシックをダウンロードし、展開してオリジナルの `ipag.ttf` を取り出します。
2. 元の書体を利用する場合は変換した配列の使用をやめ、TrueType 対応のソフトウェアに `ipag.ttf` を指定してください。変換済みデータから元の文字を復元する必要はありません。
3. ファームウェアで原版を直接使う場合は、CoreP4X の `boards/corep4x/main/main.cpp` の `text`、または CoreS3 と StopWatch の `boards/s3/src/main.cpp` の `label` で `lgfxJapanGothic_20` の代わりに原版を読み込む TrueType 描画処理を使い、再ビルドします。原版の格納領域は別途確保してください。配列と TTF は形式が異なるため、ファイルの上書きだけでは置き換えられません。

## グラフィックス

- [M5GFX のライセンス一覧](https://github.com/m5stack/M5GFX/tree/ad9b814264d4e2000e9f30070002310bbccaffc9#license)
- [LovyanGFX](LovyanGFX.txt) と [TFT_eSPI の Font2](TFT_eSPI.txt)
- 関連するフォントと描画機能の権利表示はこのフォルダの各テキストファイルに収録しています。

## Original font and redistribution

The converted Japanese font is covered by the [IPA Font License Agreement v1.0](IPA_Font_License_Agreement_v1.0.txt). To replace it, download the [original IPA Gothic](https://moji.or.jp/ipafont/ipa00303/), extract `ipag.ttf` and use it directly in a TrueType renderer in place of the converted array. For firmware builds, change the `text` or `label` function listed above to use the original TTF, provide enough storage and rebuild. The release archive includes the converted array, mapping file and conversion notes.
