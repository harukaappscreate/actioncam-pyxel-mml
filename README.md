# actioncam-pyxel-mml — Pocket Pyxel MML for Buildwin AX3295B Action Camera

Turn a **Buildwin AX3295B** generic action camera (`VID:PID 0x0219:0x3280`, firmware `32895B_CAR_V100` / `D600D_25B_V1`) into a live **Pyxel MML chiptune synthesizer & 162×132 color visualizer** playing out of the **camera's own built-in physical speaker**, **only in volatile SDRAM over USB** (**it never writes the flash**), **no disassembly**, **no `libusb`**, and **no microSD card required**.

[日本語版 README はこちら (README.ja.md)](README.ja.md)

## Features

- **Real Built-In Camera Speaker Output (`IRQ 6` DAC)**:
  - Drives the camera's onboard speaker DAC (`SPR 0x9140..0x9160`, IRQ 6) continuously via a lock-free ring buffer (`0x021c0000`) designed to avoid clicks and busy-wait hangs.
  - Optional `--mac-audio` / `[m]` toggle mirrors PCM audio through your Mac's speakers as well.
- **Zero-Dependency Fixed-Point C99 Synth Engine (`core/`)**:
  - Pure integer / fixed-point Pyxel-compatible MML + S3M/MIDI audio engine (`pyxel_mml.c`) and `162×132` 8-bit visualizer (`ui_162x132.c`) adapted from [`cardputer-pyxel-mml`](https://github.com/harukaappscreate/cardputer-pyxel-mml) and [`toycam-pyxel-mml`](https://github.com/harukaappscreate/toycam-pyxel-mml).
  - Zero `float`, zero `libm`, zero `libc` required on target (`or1knd` 32-bit little-endian OpenRISC without delay slots).
  - Includes **2 original MIT-licensed built-in demo songs** only (`NEON DRIFT` — 4 ch, `SKYLINE PULSE` — 6 ch). No copyrighted tracks are included.
- **Runs Only in Volatile SDRAM (Never Writes the SPI Flash)**:
  - Uploads directly into unused 2 MiB SDRAM (`0x021d8000`) via USB Mass Storage vendor SCSI `0xCD` commands (`0x110` / `0x118`), gated by USB config descriptor + SCSI `INQUIRY` + SDK jump-table SHA-256 verification.
  - Never erases or writes SPI NOR Flash; power-cycling or unplugging USB restores stock firmware untouched.
  - Provides a 768 KiB song buffer (`0x020e0000..0x021a0000`) so it works **without a microSD card**.
- **Native macOS Host via `IOKit` + `SDL2` (`host/`)**:
  - `pocket_mml_usb`: Controls playback, streams optional Mac audio, reads the camera's physical buttons, and displays live `IRQ` / `RST` telemetry while the camera renders its `ILI9225G` `162×132` color LCD (`RGB565` / `BGR565` / `AYUV` / `STOCK`).
  - `dump_spi_ax32xx`: Strictly read-only 2-pass SHA-256 verified SPI NOR Flash backup tool (supports Puya `P25Q80H`, 1 MiB).
  - `mac_test`: Offline C99 synthesis & UI regression test producing WAV/PPM sanity checks.
- **`.s3m` / `.mid` / `.mml` / `.py` → `.pmml` Converter (`tools/`)**:
  - Local Node.js converter (`convert_to_pmml.mjs`) packing your own songs into `.pmml` binary banks (`<= 768 KiB`).
- **macOS ARM64 `or1kle-elf` Toolchain Scripts (`toolchain/`)**:
  - Reproducible scripts to build a little-endian, **no-delay-slot** (`or1knd`) OpenRISC GCC 14.2 + Binutils 2.43.1 cross-compiler on Apple Silicon.

## Repository Layout

```text
.
├── core/         # Freestanding fixed-point C99 synth, 162x132 UI & 2 original built-in songs
├── firmware/     # AX3295B (D600D_25B_V1) live OR1K synth payload & verified hardware addresses
├── host/         # macOS IOKit USB host player, read-only SPI backup tool & offline Mac tests
├── tools/        # Local Node.js .mml / .mid / .s3m / .py -> .pmml converter (MIT parsers)
├── toolchain/    # macOS ARM64 little-endian no-delay-slot OR1K cross-compiler build scripts
├── Makefile
├── LICENSE       # MIT (haruka_apps)
└── README.md / README.ja.md
```

## Prerequisites (macOS)

- Xcode Command Line Tools (`clang`, `make`)
- [Homebrew](https://brew.sh/) `sdl2` (`brew install sdl2`) and `node` (optional, for converting custom `.pmml` files)
- Build prerequisites if compiling `or1kle-elf` from source (`zlib`, `bison`, `flex`, `texinfo` as needed; `download_prerequisites` fetches GMP/MPFR/MPC)

## Quick Start

### 1. Build the `or1kle-elf` Cross-Compiler (First Time Only)

```sh
./toolchain/download_sources.sh
./toolchain/build_or1kle.sh
```

> Or reuse an existing toolchain via `make OR1K_DIR=/path/to/or1kle all test`.

### 2. Build & Self-Test

```sh
make all test
```

Outputs `out/cam_synth.bin`, `out/pocket_mml_usb`, `out/dump_spi_ax32xx`, and `out/mac_test`.

### 3. (Recommended) Back Up Your Camera's SPI Flash First

Put the camera into **USB Mass Storage** mode (`0219:3280`) and unmount any mounted microSD volume first (e.g. `diskutil unmountDisk /dev/disk4`):

```sh
./out/pocket_mml_usb --check                    # Verify USB descriptor without sudo
sudo ./out/dump_spi_ax32xx                      # Saves 2-pass verified backup/spi_flash_backup.bin
```

### 4. Play the Built-In Tracks on the Camera Speaker

```sh
sudo ./out/pocket_mml_usb
```

To convert and stream your own `.mml` / `.mid` / `.s3m` / `.py` file (kept locally outside git):

```sh
node tools/convert_to_pmml.mjs out/my_song.pmml /path/to/my_song.mml
sudo ./out/pocket_mml_usb --rate 16000 out/my_song.pmml
```

Options:
- `--rate <16000|22050|32000>` — Sample rate in Hz (default `22050`; `16000` gives extra CPU headroom for high-channel tracks)
- `--mac-audio` — Also play PCM through Mac speakers (default: camera speaker only)
- `--check` — Verify matching USB device descriptor without `sudo`

## Controls

| Action | Mac Keyboard | Camera Physical Button (`AD-KEY` / Power) |
|---|---|---|
| Play / Pause | `Space` | `0x19` (`adc ≈ 0`) |
| Next / Previous Track | `n` / `p` (`→` / `←`) | `0x1a` (`adc ≈ 325`) |
| Toggle Tracker / Full-Scope View | `v` | `0x1b` (`adc ≈ 652`) |
| Cycle LCD Palette (`RGB565`/`BGR565`/`AYUV`/`STOCK`) | `c` | — |
| Toggle Camera Speaker / Mac Audio | `s` / `m` | — |
| Restart Track / Volume (`5%..100%`) | `r` / `+` `-` | — |
| Quit Cleanly (Restores Stock State) | `q` / `Ctrl-C` | `0x1e` (Power) |

## Verified Hardware Findings (`32895B_CAR_V100` / `D600D_25B_V1`)

All resident addresses in [`firmware/ax3295b_d600d_hw.h`](firmware/ax3295b_d600d_hw.h) are gated by the exact SDK jump-table SHA-256 (`8534c6ef3a0c8065602e32e682093171ded07d32ecedef8b08e1ffeebe391b44`):

- **Hardware Specs**: Buildwin **AX3295B** (`or1knd`), **2 MiB SDRAM** (`0x02000000..0x02200000`), Puya **`P25Q80H`** 1 MiB SPI NOR Flash (`JEDEC 0x856014`), **`ILI9225G`** LCD (physical OSD `132×164`, visible landscape **`162×132`**, `scan_mode = 5`), onboard speaker DAC (`SPR 0x9140..0x9160`, IRQ 6).
- **Preventing Key-Beep Hijack on Physical Buttons**: The stock button daemon checks `SysCtrl.f_keysound` at `0x0206ee23`. When non-zero, pressing any camera button replaces `HW_DAC_USER_CB_SLOT` (`0x0206bf88`) with the key-beep ISR (`0x020061d0`), which stops IRQ 6 when the beep ends. `cam_synth.c` saves `HW_SYSCTRL_KEYSOUND`, sets it to `0` during playback, and restores it on shutdown.
- **Non-Blocking DAC Recovery**: `HW_DAC_PLAY_START` (`0x0202979c`) calls `ax32xx_dacSampleRateSet` (`0x020213d8`) and `ax32xx_dacVolumeSet` (`0x020214cc`), which busy-poll `SPR 0x915c` and can deadlock if called while the DAC is already running. After initial startup, `cam_synth.c` feeds silence seamlessly across track switches and performs any emergency stall recovery strictly via non-blocking `ax32xx_dacStop` (`0x02021624`) + `ax32xx_dacStart` (`0x020215a8`).

## Related Project

- [`actioncam-sdboot`](https://github.com/harukaappscreate/actioncam-sdboot) — a sibling project for the same camera that cold-boots from microSD into a launcher and homebrew apps (including a Pyxel MML player) without a PC. Unlike this repository, it **rewrites part of the SPI Flash** (463 bytes) once during setup.

## Safety Notice

- **Unofficial project.** Not affiliated with or endorsed by Buildwin or any camera vendor/retailer.
- **Not an official Pyxel project.** Not affiliated with Pyxel (kitao/pyxel) or its author.
- **No warranty, use at your own risk.** Although no disassembly or flash writes occur, this is not a manufacturer-supported workflow.
- **Never flashes or erases SPI NOR Flash.** Keep backups, firmware dumps, and third-party music files out of version control (excluded by `.gitignore`).

## License

MIT License — Copyright (c) 2026 `haruka_apps`. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
