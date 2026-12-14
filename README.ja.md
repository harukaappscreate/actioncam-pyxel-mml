# actioncam-pyxel-mml — Buildwin AX3295B アクションカム用ポケット Pyxel MML シンセ

**Buildwin AX3295B** 搭載ジェネリック・アクションカメラ（`VID:PID 0x0219:0x3280`、ファーム `32895B_CAR_V100` / `D600D_25B_V1`）を、**本体内蔵スピーカーでそのまま鳴る Pyxel MML チップチューン・シンセ＆ 162×132 カラービジュアライザー**にするプロジェクトです。  
**USB 経由で揮発 SDRAM 上のみで実行（SPI Flash には書き込まない・分解不要・`libusb` 不要・microSD カード不要）** で動作します。

[English README is here (README.md)](README.md)

## 主な特徴

- **本体内蔵スピーカー DAC からのリアルタイム発音（`IRQ 6`）**:
  - カメラ基板に実装されたスピーカー DAC（`SPR 0x9140..0x9160` / IRQ 6）を、ロックフリー・リングバッファ（`0x021c0000`）で途切れなく連続駆動します。
  - `--mac-audio` オプション（または `[m]` キー）で Mac 側スピーカーからの同時再生も可能です。
- **依存ゼロ・固定小数点 C99 シンセエンジン（`core/`）**:
  - [`cardputer-pyxel-mml`](https://github.com/harukaappscreate/cardputer-pyxel-mml) / [`toycam-pyxel-mml`](https://github.com/harukaappscreate/toycam-pyxel-mml) 由来の整数・固定小数点 Pyxel 互換エンジン（`pyxel_mml.c`）と `162×132` 8bit ビジュアライザー（`ui_162x132.c`）を搭載。
  - ターゲット側（`or1knd`: 32bit リトルエンディアン OpenRISC・ディレイスロットなし）で `float` / `libm` / `libc` を一切使用しません。
  - 収録デモ曲は **MIT ライセンスの自作オリジナル 2 曲のみ**（`NEON DRIFT` 4ch / `SKYLINE PULSE` 6ch）。著作権保護されたサードパーティ楽曲は同梱していません。
- **揮発 SDRAM のみで実行（SPI Flash には書き込まない）**:
  - USB マスストレージのベンダー SCSI コマンド `0xCD`（`0x110` / `0x118`）で未使用 SDRAM（`0x021d8000`）へ直接アップロードして実行します。USB Config Descriptor + SCSI `INQUIRY` + SDK テーブル SHA-256 による厳格な一致ガード付きです。
  - SPI NOR Flash の消去・書き込みは一切行わないため、電源オフまたは USB 抜去で元の状態に戻ります。
  - 768 KiB の曲バッファ（`0x020e0000..0x021a0000`）を RAM 内に確保するため、**microSD カードなし**で動作します。
- **macOS ネイティブホスト（`IOKit` + `SDL2`、`host/`）**:
  - `pocket_mml_usb`: 曲転送・再生制御・本体ボタン監視・Mac 側音声出力・`IRQ`/`RST` テレメトリ表示を担当し、カメラ側は `ILI9225G` `162×132` カラー液晶（`RGB565` / `BGR565` / `AYUV` / `STOCK`）を描画します。
  - `dump_spi_ax32xx`: Puya `P25Q80H`（1 MiB）対応の読み取り専用・2パス SHA-256 照合付き SPI Flash バックアップツール。
  - `mac_test`: WAV 音声・PPM 画面出力によるオフライン単体テスト。
- **ローカル変換ツール（`tools/`）**:
  - 手持ちの `.mml` / `.mid` / `.s3m` / `.py` ファイルを `.pmml` バイナリ（最大 768 KiB）に変換する Node.js スクリプト（`convert_to_pmml.mjs`）を同梱。

## ディレクトリ構成

```text
.
├── core/         # 固定小数点 C99 シンセ、162x132 UI、自作デモ曲 2 曲 (MIT)
├── firmware/     # AX3295B (D600D_25B_V1) 実機用 OR1K ペイロード＆検証済みアドレス定義
├── host/         # macOS IOKit USB ホスト、読取専用 SPI ダンプツール、Mac テスト
├── tools/        # .mml / .mid / .s3m / .py -> .pmml ローカル変換ツール (MIT)
├── toolchain/    # macOS ARM64 用 or1kle-elf (or1knd) クロスコンパイラ構築スクリプト
├── Makefile
├── LICENSE       # MIT (haruka_apps)
└── README.md / README.ja.md
```

## 必要な環境（macOS）

- Xcode Command Line Tools（`clang`, `make`）
- [Homebrew](https://brew.sh/) の `sdl2`（`brew install sdl2`）、および任意で `node`（カスタム曲の `.pmml` 変換用）

## クイックスタート

### 1. `or1kle-elf` クロスコンパイラの構築（初回のみ）

```sh
./toolchain/download_sources.sh
./toolchain/build_or1kle.sh
```

> すでにビルド済みのツールチェインがある場合は `make OR1K_DIR=/path/to/or1kle all test` でそのまま利用できます。

### 2. ビルド＆セルフテスト

```sh
make all test
```

`out/cam_synth.bin`、`out/pocket_mml_usb`、`out/dump_spi_ax32xx`、`out/mac_test` が生成されます。

### 3. （推奨）最初に SPI Flash を読み取り専用バックアップ

カメラを **USB ストレージモード**（`0219:3280`）で接続し、microSD がマウントされている場合は先にアンマウントしてから実行してください（例: `diskutil unmountDisk /dev/disk4`）：

```sh
./out/pocket_mml_usb --check                    # sudo なしで USB 認識確認
sudo ./out/dump_spi_ax32xx                      # 2パス照合付きで backup/spi_flash_backup.bin を保存
```

### 4. カメラ実機の内蔵スピーカーで内蔵デモ曲を鳴らす

```sh
sudo ./out/pocket_mml_usb
```

手元の `.mml` / `.mid` / `.s3m` / `.py` をローカルで `.pmml` に変換して鳴らす場合（曲ファイルは `.gitignore` で除外されます）：

```sh
node tools/convert_to_pmml.mjs out/my_song.pmml /path/to/my_song.mml
sudo ./out/pocket_mml_usb --rate 16000 out/my_song.pmml
```

主なオプション：
- `--rate <16000|22050|32000>` — サンプルレート指定（既定 `22050` Hz。多チャンネル曲では `16000` にすると CPU 余裕が増えます）
- `--mac-audio` — Mac 側のスピーカーからも同時再生（既定は本体スピーカーのみ）
- `--check` — `sudo` なしで USB ディスクリプタ一致確認のみ実行

## 操作方法

| 操作 | Mac キーボード | カメラ本体ボタン (`AD-KEY` / 電源) |
|---|---|---|
| 再生 / 一時停止 | `Space` | `0x19` (`adc ≈ 0`) |
| 次の曲 / 前の曲 | `n` / `p` (`→` / `←`) | `0x1a` (`adc ≈ 325`) |
| TRACKER / SCOPE 表示切替 | `v` | `0x1b` (`adc ≈ 652`) |
| 液晶パレット切替 (`RGB565`/`BGR565`/`AYUV`/`STOCK`) | `c` | — |
| 本体スピーカー ON/OFF・Mac 音声 ON/OFF | `s` / `m` | — |
| 曲頭出し / 音量 (`5%..100%`) | `r` / `+` `-` | — |
| 安全終了（純正状態へ復元） | `q` / `Ctrl-C` | `0x1e` (電源) |

## 実機解析から得たハードウェア知見（`32895B_CAR_V100` / `D600D_25B_V1`）

[`firmware/ax3295b_d600d_hw.h`](firmware/ax3295b_d600d_hw.h) に記載した全アドレスは、SDK テーブル SHA-256（`8534c6ef3a0c8065602e32e682093171ded07d32ecedef8b08e1ffeebe391b44`）で照合されたファームウェア固有値です：

- **実機スペック**: Buildwin **AX3295B** (`or1knd`)、**SDRAM 2 MiB** (`0x02000000..0x02200000`)、Puya **`P25Q80H`** 1 MiB SPI NOR Flash (`JEDEC 0x856014`)、**`ILI9225G`** 液晶（物理 OSD `132×164`・表示領域 **`162×132`**, `scan_mode = 5`）、内蔵スピーカー DAC (`SPR 0x9140..0x9160`, IRQ 6)。
- **本体ボタン押下時のキー音割り込み対策**: 純正常駐デーモンは `SysCtrl.f_keysound`（`0x0206ee23`）が非 0 だとボタン押下時に `HW_DAC_USER_CB_SLOT`（`0x0206bf88`）を純正キー音 ISR（`0x020061d0`）で上書きし、ビープ終了時に IRQ 6 を停止してしまいます。本実装では再生中に `HW_SYSCTRL_KEYSOUND = 0` に退避無効化し、終了時に元の値へ復元します。
- **ビジー待ち回避の非ブロッキング DAC リカバリ**: `HW_DAC_PLAY_START`（`0x0202979c`）内部の `ax32xx_dacSampleRateSet` / `ax32xx_dacVolumeSet` は `SPR 0x915c` のビジーポーリングを行うため、DAC 動作中に再呼び出しするとハングします。本実装では初期化時に 1 回だけ起動し、曲切替時は無音を挟んで連続稼働させ、万一の復帰時のみビジー待ちゼロの `ax32xx_dacStop`（`0x02021624`）＋ `ax32xx_dacStart`（`0x020215a8`）を使用します。

## 関連プロジェクト

- [`actioncam-sdboot`](https://github.com/harukaappscreate/actioncam-sdboot) — 同じカメラ用の兄弟プロジェクトです。PC なしで、電源ボタンだけで microSD のランチャーと自作アプリ（Pyxel MML プレイヤーを含む）を起動します。このリポジトリと違い、最初の準備で **SPI Flash の一部（463 バイト）を書き換えます**。

## 注意事項・免責

- **非公式プロジェクトです。** Buildwin 社およびカメラ販売元・製造元とは一切関係ありません。
- **Pyxel の公式のものではありません。** Pyxel（kitao/pyxel）や、その作者とは関係のない個人のプロジェクトです。
- **無保証（自己責任）です。** 分解やフラッシュ書き換えは行いませんが、メーカー保証外の挙動であるため自己責任でご利用ください。
- **SPI Flash への書き込み・消去機能は含みません。** ファームウェアダンプ・バックアップ・楽曲ファイルは `.gitignore` により Git 管理から除外されています。

## ライセンス

MIT License — Copyright (c) 2026 `haruka_apps`. 詳細は [LICENSE](LICENSE) および [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) をご覧ください。
