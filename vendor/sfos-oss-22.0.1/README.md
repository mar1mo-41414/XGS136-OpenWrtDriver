# SFOS_OSS 22.0.1 MR-1 から抽出した NPU ドライバソース

抽出元: `SFOS_OSS-22.0.1_MR-1-490.iso` (2,630,428,672 バイト、SHA256 `f64e1f0c45bf31a5b04a391ff84c26c382b593edf2861c9ea61dfbe4824f0d80`)
ISO 内パス: `BSP/npuos-gpl-package-2026.0213-1238-56-v22.0.Maint.040.Luzon/gpl-package-2026.0213-1238-56-v22.0.Maint.040.Luzon.tar.bz2` (SHA256 `7cade18d1555699a57dcbe54d46064864caeac8246ffc72d00028852e94c1e8f`) → `gpl-package/gpl-pkg.tar.bz2` → コンポーネント別 tarball / ツリー

GPL パッケージ全体は 46 コンポーネント (一覧は `manifest-gpl-package.json`)。ここに収めたのは XGS 136 (ARMADA / CN9131) のホストドライバ移植に関係する分のみで、合計 441 ファイル・約 5 MB。ISO 全体の展開はしていない。

## 収納物

| パス | 内容 | ファイル数 | 行数 (.c/.h) | ライセンス |
|---|---|---|---|---|
| `pcie_ep_armada/` | 主対象。facility コア + pcinet (mvmgmt) + GIU データパス。ホスト側・ターゲット側の両方を含む | 40 | 12,723 | GPL-2.0-only (SPDX 表記) |
| `pport/` | ポート分離モジュール `mv_pport` の全ソース | 16 | 4,390 | GPL-2.0 (SPDX 表記) |
| `netagent/` | NetAgent ホストモジュール `mv_nwa_host` (`module-host/` のみが tarball に含まれる) | 3 | 2,022 | GPL-2.0-only (SPDX 表記) |
| `mvmdio_uio/` | MDIO の UIO 公開モジュール (コプロ側寄り) | 8 | 320 | GPL (`MODULE_LICENSE("GPL")`) |
| `mrvl-host-utils/` | ホストから PCIe 経由で EP をブート/コンソール操作するユーザーランドツール群 (`mrvl-remote-*`) | 33 | 9,863 | Marvell (各ファイルヘッダ参照) |
| `patches/pcie_ep_armada/` | SFOS ビルドで上記 pristine ソースへ当てる Sophos パッチ 28 件 (kernel 6.1 / 6.8 / 6.12 対応を含む) | 28 | — | GPL-2.0 |
| `patches/pport/` | 同 pport 向け 20 件 (kernel 6.1 / 6.8 / 6.12 対応を含む) | 20 | — | GPL-2.0 |
| `sdk-ext-pcie-ep/package/` | buildroot パッケージ定義とホストセットアップスクリプト (`armada_host_setup.sh` 等) | 10 | — | GPL-2.0 |
| `sdk-ext-sophos/package/` | `rpc_handler` / `rpc_provider` / `nwa_board_db` のパッケージ定義のみ (後述) | — | — | GPL-2.0 |
| `sdk-ext-sophos/startup-scripts/` `npu_conf/` | コプロ側起動スクリプトと NPU 設定 | — | — | GPL-2.0 |
| `xgs-bsp/` | x86 ホスト側管理ユーティリティ (`xgs-host-startup.sh`、`xgs_spi_cpld.c`、機種別ボードファイル `data/AMDA0201-*.txt` 他) | 253 | 34,705 | GPL-2.0 |
| `manifest-gpl-package.json` | GPL パッケージのコンポーネント一覧 (46 件、git remote / commit 付き) | 1 | — | — |
| `gpl-package-README.md` | GPL パッケージ同梱のビルド手順書 (x86 ホストドライバのビルド順序の正本) | 1 | — | — |
| `npuos-gpl-package.Makefile` | ISO 内の npuos-gpl-package パッケージ定義 (OpenWrt 形式、`PKG_LICENSE:=GPL-2.0`) | 1 | — | GPL-2.0 |

除外したもの:

- `xgs-bsp/data/keys/` (SSH ホスト鍵): GPL パッケージ同梱物だが、鍵素材をリポジトリに含めないため除外した。
- `xgs-bsp/xgs-bsp.tar.bz2`: 同一内容の tarball 複製のため除外した。
- `umsd` (Marvell スイッチ SDK、476 ファイル / 304,941 行): コプロ側で動作するユーザーランドライブラリで、ホストドライバ移植の対象外のため未抽出。ISO 内 `gpl-pkg.tar.bz2` 直下の `umsd.tar.bz2` から再抽出できる。

## pcie_ep_armada のモジュール対応 (Kbuild より)

ホスト側 (`MV_PCIE_EP_HOST=m` でビルド):

| モジュール | ソース | 役割 |
|---|---|---|
| `mv_armada_drv` | `src/armada_pci.c` + `src/facility_host.c` | PCI probe (`11ab:7080` に bind) と facility コア (ホスト側) |
| `mv_pcinet_drv` | `src/pcinet.c` + `src/pcinet_host.c` | mvmgmt 管理リンク |
| `mv_giu_drv` | `src/giu_nic.c` + `src/giu_nic_ethtool.c` + `src/giu_nic_mgmt.c` + `src/giu_custom_mgmt.c` | GIU データパス |

ターゲット側 (コプロ側 Linux 用、`MV_PCIE_EP_TARGET=m`):

| モジュール | ソース | 役割 |
|---|---|---|
| `mv_armada_ep` | `src/armada_ep.c` + `src/facility_target.c` | エンドポイント側 facility |
| `mv_pcinet_trgt` | `src/pcinet.c` + `src/pcinet_target.c` | mvmgmt ターゲット側 |
| `mv_facility_trgt_dma` | `src/facility_dma_copy.c` | facility DMA コピー |

主要ファイルの行数: `giu_nic.c` 4,478 / `facility_target.c` 1,457 / `facility_host.c` 1,288 / `pcinet.c` 1,186 / `giu_nic_mgmt.c` 591 / `giu_nic_hw.h` 642。

## ビルド順序 (gpl-package-README.md より)

1. `pport` を先にビルドし、`Module.symvers` を後段へ渡す (`KBUILD_EXTRA_SYMBOLS`)。
2. `netagent/module-host` (`mv_nwa_host`)。
3. `pcie_ep_armada` を `MV_PCIE_EP_HOST=m`、`PPORT_INC_DIR=<pport>` でビルドし、`mv_armada_drv` / `mv_giu_drv` / `mv_pcinet_drv` を得る。

pristine ソースへは `patches/` の Sophos パッチを適用した状態が SFOS の出荷構成になる。

## manifest にあるが GPL パッケージにソースが含まれないもの

`manifest-gpl-package.json` の 46 コンポーネントのうち、以下はソース tarball が GPL パッケージ内に存在せず、パッケージ定義 (.mk / Config.in) のみの収録になった。ビルド時は Marvell 内部リポジトリから取得される構成で、開示対象から外れている。

- `rpc_handler` / `rpc_provider`: `sdk-ext-sophos/package/` に定義のみ。なお `gpl-package-README.md` では rpc_provider は "sample app" とされ、Fastpath チームはコンパイルも使用もしていないと明記されている。
- `network_agent_db` (`nwa_board_db` として定義のみ)、`custom_mod` (同上、sample app)、`kmod-xni`、`microchip-usb-spi-flash`、`upport`: 定義・言及のみでソースなし。
- `usfp`: manifest の 46 コンポーネントに含まれない (コプロ側ユーザーランドのため開示パッケージ外)。
