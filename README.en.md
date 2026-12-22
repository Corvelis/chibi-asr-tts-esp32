# chibi-asr-tts-esp32

[日本語](README.md) · English

**Speak Japanese, see the transcript and hear a character repeat it in a synthesized voice.** The demo runs on CoreP4X, CoreS3-based StackChan and StopWatch. Once installed, it runs entirely on the device without Wi-Fi, a computer or a microSD card.

## Demos

[**Watch the CoreP4X demo** (9 seconds)](docs/demo/chibi-asr-tts-corep4x.mp4)

The speaker says “I’ll repeat exactly what I said” in Japanese. About two seconds after recording stops, the character starts repeating the sentence. The video shows a five-second recording limit. The current limit is 60 seconds.

| Video | What to look for |
| --- | --- |
| [CoreP4X and CoreS3 side by side (17 seconds)](docs/demo/chibi-asr-tts-demo.mp4) | Both devices record the same utterance. Hear CoreP4X on the left respond first, followed by CoreS3 on the right. |
| [StopWatch (19 seconds)](docs/demo/chibi-asr-tts-stopwatch.mp4) | Follow the transcript on the round display and the timing breakdown for each stage. |

All three videos include sound and preserve the actual wait between recording and playback.

## Try it

1. Tap **録音** (Record) and say something like “今日はいい天気ですね”.
2. Tap the stop button. Recording also stops automatically after 60 seconds.
3. Read the transcript while the character speaks. Tap **もう一度** to replay or **− / ＋** to adjust volume.

A short pause between sentences helps the device split long recordings. Input is 16 kHz mono. Speech plays at 24 kHz.

## Before installing

**You need 16 MiB of flash and a compatible partition layout.** Read the [installation and restore guide](docs/install.en.md) before writing. On CoreP4X the models also occupy the entire 4 MiB `files` partition. The installer does not migrate a factory layout.

| Device | Processing time for 10 s of input | Total RTF |
| --- | ---: | ---: |
| CoreP4X | 4.734 s | 0.473 |
| CoreS3 (StackChan) | 22.824 s | 2.282 |
| StopWatch | 15.383 s | 1.538 |

These reference measurements sum recognition, reading prediction and synthesis for four sentences sent over USB. CoreP4X can start processing while you speak, so this sum differs from the wait after you stop. See the [timing breakdown and test method](docs/benchmark.md#english).

## How it works

- **chibi-asr** predicts Japanese text and a separate kana reading.
- **chibi-yomi** estimates pronunciation in context. When the two readings disagree, the device uses the kana prediction to guide pronunciation. The screen keeps the recognized text and shows kana only if the text is empty.
- **chibi-tts** synthesizes speech with the [default voice](https://huggingface.co/AILogDev/chibi-tts-ailog). A [Keshin2D character](examples/keshin2d/README.md) moves in sync with playback.

Microphone audio is processed in RAM. The firmware does not save recordings to files. Recognition and pronunciation can both make mistakes.

For typed input, see [chibi-tts-esp32](https://github.com/Corvelis/chibi-tts-esp32).

## License

Code is [Apache-2.0](LICENSE) unless marked otherwise. This project uses Sakasegawa’s chibi models and [nnn’s ASR port for CoreP4X](https://github.com/nnn112358/Chibi-ASR_for_M5CoreP4X). See [NOTICE](NOTICE) for sources and separate terms for models, graphics and fonts.
