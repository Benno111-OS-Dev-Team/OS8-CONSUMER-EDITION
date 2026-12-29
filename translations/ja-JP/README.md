<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="../../media/graphics/branding/os8-banner-dark.png">
    <img src="../../media/graphics/branding/os8-banner-light.png" width="900" alt="OS 8 Consumer Edition">
  </picture>
</p>

# OS 8 — コンシューマーエディション

OS 8 はアルファ版であり、テスト専用です。LiberNT と ReactOS を基盤とした独立プロジェクトです。

## ドキュメントとリリース

- [OS 8 README (English)](../../README.md)
- [Installation](../../INSTALL.md)
- [OS 8 Releases](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/releases)
- [OS 8 Issues](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/issues)
- [LiberNT — upstream documentation](https://github.com/LiberNT/LiberNT/blob/master/translations/ja-JP/README.md)
- [GPL-3.0](../../COPYING) · [Credits](../../CREDITS.md)

---

## OS 8 に含まれるもの

OS 8 は最新のハードウェアとプラットフォームを NT アーキテクチャにもたらします。

| 機能 | あなたにとっての意味 |
| --- | --- |
| **64 ビット優先** | カーネル、HAL、FreeLoader が amd64、arm64、riscv64 で動作します。 |
| **UEFI ブート** | UEFI ファームウェアで起動し、GOP フレームバッファーと早期の画面表示に対応します。プリインストール済みディスクは UEFI と BIOS のどちらでも起動します。 |
| **最新のバスとストレージ** | PCIe、PCI、プラグアンドプレイ、xHCI による USB、SD/eMMC、そしてストレージとバスのドライバー。 |
| **ボードのサポート** | Raspberry Pi とその RP1 I/O コントローラーを含む実機ボード。 |
| **Windows 11 のドライバーモデル** | Windows 11 (NT10) との互換性とドライバーモデルの取り組みを、Windows 11 そのものと照らし合わせて確認しています。 |
| **Arm でのグラフィックスと x86 アプリ** | Mesa を使ったグラフィックスドライバーモデルと、FEX を使った WoW64 は、有効にできるビルドオプションです。 |
| **OS 8 セットアップ** | Windows セットアップと同じようにドライブを一覧表示し、パーティションの作成、削除、フォーマット、縮小、拡張を行い、必要な EFI システムパーティションとともに OS 8 を NTFS にインストールします。 |
| **自分だけのビルド** | `menuconfig` で、ターゲット、コンパイラー、ビルドの種類を選び、機能のオン・オフを切り替えられます。 |

> [!TIP]
> [Releases](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/releases) ページの各ビルドには、前回からの変更点が記載されています。

---

## 対応プラットフォーム

| アーキテクチャ | ビルド済みイメージ | ソースからのビルド | 備考 |
| --- | :---: | :---: | --- |
| **amd64** | ✓ | ✓ | Clang（既定）または GCC |
| **arm64** | ✓ | ✓ | Raspberry Pi のサポートを含む |
| **riscv64** | ✓ | ✓ | JH7110 ボード用に別のイメージをビルド |
| **i386** | | ✓ | 32 ビット x86 |

リリースビルドには PowerPC イメージも含まれます。

---

## はじめに

### ステップ 1: ビルドをダウンロードする

[Releases](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/releases) ページの各ビルドは、イメージとアーキテクチャごとに 1 つの ZIP ファイルで提供されます。

| ファイル | 内容 |
| --- | --- |
| `OS 8-…-<arch>-….iso` | `OS8.iso`。OS 8 を実行するか、OS 8 セットアップを起動する CD イメージ |
| `OS8-img-…-<arch>-…zip` | `OS8.img`。OS 8 がインストール済みのディスク |

> [!NOTE]
> これらは、GitHub Actions が `master` ブランチから作成した Clang の Debug ビルドです。

### ステップ 2: 起動する

OS 8 を最も手早く試せるのは、プリインストール済みディスクです。

1. `OS8.img`（または `OS8.vhd`）を展開します
2. **QEMU** などの仮想マシンで起動するか、VHD を **VirtualBox** または **Hyper-V** 第 1 世代の仮想マシンで使います。Hyper-V 第 2 世代は `OS8.vhdx` しか受け付けず、セキュアブートを無効にする必要があります
3. または、`OS8.img` を USB ドライブや SD カードに書き込み、そこからマシンを起動します。UEFI と BIOS のどちらでも起動します

> [!CAUTION]
> `OS8.img` を USB ドライブや SD カードに書き込むと、その中身はすべて消去されます。書き込み先のデバイスを必ず確認してください。

### ステップ 3: OS 8 をインストールする

仮想マシンまたは PC で `OS8.iso` を起動し、**OS 8 セットアップ**の指示に従います。

プリインストール済みディスクにも OS 8 セットアップが入っています。実行中のシステムから別のディスクに OS 8 をインストールするには、`C:\<アーキテクチャ>\libernt.exe`（たとえば `C:\arm64\libernt.exe`）を実行します。

> [!CAUTION]
> セットアップはパーティションを削除・フォーマットできます。インストールの前に、インストール先ディスクの大切なデータをバックアップしてください。

インストール手順の詳細は [INSTALL.md](INSTALL.md) を参照してください。

---

## OS 8 を自分でビルドする

OS 8 は、クロスビルド用ツールチェーンの RosBE でビルドします。以下の手順は Linux と macOS、そして WSL2 経由の Windows で使えます。

### 1. ツールチェーンをインストールする

自分のマシン用の Git、CMake、Ninja、C/C++ コンパイラーが必要です。RosBE は OS 8 をビルドするコンパイラーを追加します。

```sh
curl -fsSL https://raw.githubusercontent.com/LiberNT/libernt-build-toolchain/main/rosbe-unix-bootstrap.sh | sh
```

> [!TIP]
> Windows では WSL2 をおすすめします。`wsl --install` でインストールし、追加された Linux ターミナルを開いて、そこで Linux の手順に従ってください。ソースは `/mnt/c` の下ではなく Linux のファイルシステム内に置いてください。`/mnt/c` ではビルドが遅くなります。

### 2. ソースを取得する

```sh
git clone https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION.git
cd OS8-CONSUMER-EDITION
```

> [!NOTE]
> 最初の構成時に、ビルドに必要なサブモジュールと外部ソースも取得されます。

### 3. 構成する

```sh
./configure.sh
```

オプションを付けない場合、`output-Clang-amd64-debug` フォルダーに Clang による AMD64 Debug ビルドが構成されます。フォルダー名は常に `output-<コンパイラー>-<アーキテクチャ>-<debug|release>` というパターンになります。

| オプション | 動作 |
| --- | --- |
| `-a`, `--arch <arch>` | ターゲットのアーキテクチャを選びます。`amd64`（既定）、`i386`、`arm64`、`riscv64` のいずれかです。 |
| `--clang` | RosBE の Clang/LLVM でビルドします。これが既定です。 |
| `--gcc` | Clang の代わりに RosBE の GCC でビルドします。macOS 版の RosBE には GCC が含まれません。 |
| `-r`, `--release` | 最適化された Release ビルドを作成します。指定しない場合は、デバッグしやすい Debug ビルドになります。 |
| `menuconfig` | 先にメニューを開き、オプションのコンポーネントを選びます。選択内容は出力フォルダーに保存されます。 |
| `makefiles` | Ninja の代わりに `make` を使います。 |
| `--no-feeds-update` | `feeds.conf` に記載された外部ソースの取得を省略します。オフライン時などに使います。 |
| `-D<name>=<value>` | 設定を CMake にそのまま渡します。 |

例:

```sh
./configure.sh -a arm64              # Clang による ARM64 Debug ビルド
./configure.sh -a i386 --gcc         # GCC による 32 ビット x86 ビルド
./configure.sh -a amd64 --release    # 最適化された AMD64 ビルド
```

より自分好みのビルドにするには、`menuconfig` を追加します。

```sh
./configure.sh menuconfig
```

Linux カーネルのものによく似たメニューが開き、ターゲット、コンパイラー、ビルドの種類を選んだり、機能のオン・オフを切り替えたりできます。コード生成とチューニング、グラフィックスドライバーモデルと Mesa、WoW64 と FEX、カーネルデバッグ、テスト実行などです。各オプションで `?` を押すとヘルプ、`S` で保存、`Q` で終了します。選択内容は出力フォルダーに保存され、再構成するたびに使われます。

### 4. ビルドする

出力フォルダーに移動し、目的のターゲットを指定して Ninja を実行します。

```sh
cd output-Clang-amd64-debug
ninja liberntimg
```

| コマンド | 作成されるもの | 用途 |
| --- | --- | --- |
| `ninja liberntiso` | `OS8.iso` | 仮想マシンまたは PC で、CD イメージから OS 8 をインストールする。 |
| `ninja liberntimg` | `OS8.img` | OS 8 がインストール済みのディスクを起動する。QEMU などの仮想マシンで起動するか、USB ドライブや SD カードに書き込みます。UEFI と BIOS のどちらでも起動します。 |
| `ninja liberntvhd` | `OS8.vhd`、`OS8.vhdx` | 同じプリインストール済みディスクを仮想マシンで使う。VHD は VirtualBox と Hyper-V 第 1 世代で、VHDX は VHD ディスクを受け付けない Hyper-V 第 2 世代で使います。 |

各ターゲットは必要なものをすべて先にビルドし、ファイルは出力フォルダーに書き出されます。

---

## ビルドホスト

| ホスト | コンパイラー | 備考 |
| --- | --- | --- |
| **Linux** x86_64 / aarch64 | Clang と GCC | RosBE ツールチェーン一式 |
| **macOS** Intel / Apple Silicon | Clang | RosBE には macOS 用の GCC ビルドがありません |
| **Windows** | Clang と GCC | WSL2 経由で、Linux の手順に従います |

どのホストでも、Git、CMake、Ninja、Flex、Bison をパッケージマネージャーでインストールしてください。RosBE が提供するのはクロスコンパイラーだけです。ビルド済みのツールチェーンは [LiberNT/libernt-build-toolchain](https://github.com/LiberNT/libernt-build-toolchain) にあります。

---

## プロジェクトの構成

```text
OS 8/
├── base/            # アプリケーション、サービス、セットアップ、シェル
├── boot/            # FreeLoader、ブートデータ、ブートイメージ
├── bootloader/      # ブートマネージャー、Windows ローダー、UEFI と Open Firmware のサポート
├── dll/             # ntdll と Win32 ライブラリを含むユーザーモード DLL
├── drivers/         # カーネルモードドライバー: バス、ストレージ、ファイルシステム、ネットワーク、入力など
├── hal/             # x86、Arm、Arm64、PowerPC、RISC-V 用のハードウェア抽象化レイヤー
├── media/           # フォント、テーマ、INF ファイル、サウンド、ブランド素材
├── modules/         # オプションのアプリケーション、テスト、壁紙
├── ntos/            # NT カーネルとエグゼクティブ
├── sdk/             # ヘッダー、ライブラリ、ビルドツール
├── submodules/      # 外部コンポーネントのレシピとパッチ
├── subsystems/      # CSRSS と Windows サブシステム
│   └── win/win32k/  # win32k、USER、GDI、ディスプレイドライバー
├── configure.sh     # Linux、macOS、WSL2 でビルドを構成する
└── configure.cmd    # Windows でビルドを構成する
```

---

## 貢献する

バグの報告や機能の提案は [Issues](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/issues) で、ガイドやメモは [Wiki](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/tree/master/docs) で見つけられます。


> [!WARNING]
> **法的注意事項:** Microsoft Windows のプロプライエタリなソースコード（流出した Windows NT 3.5、NT 4、2000 のソースコードや Windows Research Kernel を含みますが、これらに限りません）を見たことがある場合、著作権侵害のおそれがあるため、あなたの貢献は受け付けられません。

---

## AI の利用

はっきりさせておきます。AI は OS 8 の開発方法の一部です。コードのレビューや作成を手伝い、AI が書いたものはすべて人間がレビューします。メインブランチに何かが入る前に、人間がエンドツーエンドのテストを実行して検証します。私たちはこのプロジェクトを大切に思っているので、リグレッションを見逃すことはしません。

AI は、ドキュメントを読む、定義を抽出する、バグを修正するといった作業も手伝います。個々のバグについて、Microsoft Learn の公式ドキュメントの記述と私たちの関数の実際の動作を比較し、動作がどこで食い違っているかを正確に把握できるようにします。

ほかのツールと同じように、AI は私たちが目標を達成するための助けです。AI も、私たちが自らに課している [AGENTS.md](../../AGENTS.md) のルールに従います。

- Windows SDK と WDK のヘッダー、Windows 11 の公開シンボル、Microsoft のドキュメント、Windows 11 上でのブラックボックス実行をもとに開発します。
- クリーンルームを守ります。逆アセンブルや逆コンパイルした Windows のコードを書き写すことは決してなく、Linux の GPL コードをコピーすることもありません。
- 修正は、実際の起動やテスト実行で動作を確認して初めて修正といえます。テストが通るようになったら、将来の CI がそれを維持し、全体の進捗を守ります。
- テスト結果は、Windows 11 で実行した同じテストと 1 項目ずつ比較します。

> [!TIP]
> 自分の貢献に AI を使っている方も歓迎します。どの部分で AI の助けを借り、どのようにテストしたかをプルリクエストで伝えてください。お願いしたいのは、その誠実さだけです。

---
