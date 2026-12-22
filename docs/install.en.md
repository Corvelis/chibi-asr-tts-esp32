# Install and restore

[Home](../README.en.md) · [日本語](install.md)

## 1. Check compatibility

This installer supports the partition layouts used by [chibi-tts-esp32 v1.1.0](https://github.com/Corvelis/chibi-tts-esp32/tree/v1.1.0). It replaces the installed app and some data. To use the old app again, restore your backup.

| Device | Board argument | Affected storage |
| --- | --- | --- |
| CoreP4X (ESP32-P4 rev. 3.x) | `corep4x` | App, reading model partitions and **all 4 MiB of `files`** |
| CoreS3 StackChan (ESP32-S3) | `cores3` | Firmware and models share the app partition |
| StopWatch (ESP32-S3) | `stopwatch` | App and reading model partitions. Manufacturer and crash dump areas are preserved |

All boards require 16 MiB of flash. Secure boot and flash encryption are unsupported. The installer leaves the bootloader and partition table in place. If `plan` rejects your layout, stop. Do not erase or repartition the device.

## 2. Prepare the models

Use Python 3.10–3.12, curl and a C++17 compiler. Run from the project root in a macOS or Linux shell.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python tools/prepare.py
```

The script downloads [six pinned inputs](../tools/models.json) into `.cache/`, checks their SHA-256 digests and generates the device files in `work/`. To reuse a populated cache without a network connection, run `python tools/prepare.py --offline`.

## 3. Build your board

Use a separate shell with the appropriate toolchain activated. Run only the command for your board. The first build needs access to the dependency registries.

| Device | Toolchain | Command |
| --- | --- | --- |
| CoreP4X | ESP-IDF 6.0.0, esp32p4 | `idf.py -C boards/corep4x build` |
| CoreS3 | PlatformIO Core 6 | `pio run -d boards/s3 -e stack` |
| StopWatch | PlatformIO Core 6 | `pio run -d boards/s3 -e watch` |

**Use the installer below.** Standard PlatformIO Upload and `idf.py flash` skip the external model placement and protected-area checks.

## 4. Back up and preview

Return to the shell from step 2. Close any serial monitor, connect the device over USB and identify its port.

```sh
python -m serial.tools.list_ports -v
```

Replace the example board and port below. Choose a **new** directory outside the source tree.

```sh
BOARD=corep4x
PORT=/dev/ttyACM0
BACKUP="$HOME/chibi-backups/$BOARD-$(date +%Y%m%d-%H%M%S)"
echo "$BACKUP"
python tools/flash.py backup --board "$BOARD" --port "$PORT" --backup "$BACKUP"
python tools/flash.py plan --board "$BOARD" --backup "$BACKUP"
```

The backup covers all 16 MiB and is verified against the device. The plan runs offline and prints the ranges to replace. **Keep the entire directory private and record its location.** It may contain personal settings.

## 5. Install

Proceed only if you accept the listed changes. Keep USB and power connected until verification finishes.

```sh
python tools/flash.py install --board "$BOARD" --port "$PORT" --backup "$BACKUP" --yes
```

The installer checks the device identity and flash contents again. If the flash changed, repeat step 4 with a fresh directory. After installation it verifies all 16 MiB. Once the device reboots, tap 録音 and try a short sentence to check the screen and speaker.

## 6. Restore

Use the same device and backup directory. Check the port again after reconnecting. Build outputs and models are optional for this step.

```sh
python tools/flash.py restore --board "$BOARD" --port "$PORT" --backup "$BACKUP" --yes
```

Restore reverses only the sectors changed by the installation. Other areas, including current settings, stay intact. If a write was interrupted and normal restore rejects partial data, append `--recover` to the restore command. This overwrites any newer data within the affected sectors. Never use it after installing a different firmware.
