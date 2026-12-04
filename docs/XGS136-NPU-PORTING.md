# XGS136 NPU ホストドライバ移植計画 (Stage 0 調査)

対象: Sophos XGS 136 の Marvell CN9131 コプロセッサ (PCIe `11ab:7080`) を、OpenWrt 25.12.6 (kernel 6.12.112) のホストから駆動し、全14背面ポートを netdev として使うための移植計画。

前提: コプロセッサ側は工場出荷のファームウェア (Linux 4.14.207-10.22.03 + Marvell MUSDK + Sophos スタック) をそのまま使う。移植対象はホスト側のみ。現行 XG の LAN は 8 ポートを br-lan に束ねる構成であり、XGS 136 でも全ポートが独立 netdev として見えることがゴールになる。

## 1. ハードウェア構成の要点

- ホスト: AMD Ryzen Embedded R1606G (x86_64)、コプロ: Marvell CN9131 (AP807 + CP115 x2、AArch64)
- リンク: PCIe Gen3 x4、`11ab:7080`。BAR0 1 MB、BAR2 16 MB、BAR4 16 MB、MSI-X 16 本、SR-IOV VF 6 個 (VF デバイス ID `0x7081`。ベンダー Linux では sysfs に 8 VF が見えると npuforge の実測にある)
- 背面ポート 14 個: ラベル 1〜8 と F1/F2 は Marvell 88E6193X スイッチ配下、ラベル 9〜12 は AQR412C クアッド PHY 経由。いずれもコプロの向こう側にあり、ホストからは GIU データパスのタグで区別される
- コプロのリセット線はホスト内蔵 USB の MCP2210 (USB VID `0x04D8` / PID `0x00DE`) の GPIO (GP0/GP3/GP5、マスク `0x0029`) に接続されている

## 2. 純正 Linux ホストドライバの同定

SFOS_OSS (→ `SFOS_OSS-SOURCE.md`) の GPL パッケージに含まれる Marvell 製コンポーネント `pcie_ep_armada` (リリース `pcie_ep_armada-release-SDK10.22.03`、`pcie_ep_armada/src/` 配下) が、`11ab:7080` に bind する純正ホストドライバである。os-xgs-npu のソース内引用から同定したファイル構成:

| ファイル | 役割 |
|---|---|
| `facility_host.c` / `facility_conf.h` / `barmap.h` | facility フレームワーク。BAR マップ解釈、ハンドシェイク、ドアベル/MSI-X 管理 |
| `pcinet.c` / `pcinet.h` | mvmgmt 管理リンクの netdev ドライバ (Marvell `pcinet`) |
| `giu_nic.c` / `giu_nic.h` / `giu_nic_hw.h` / `giu_nic_mgmt.c` | GIU (AGNIC) データパス。トランク netdev 1 本を出す |
| `if_pport.h` (+ `mv_pport` モジュール) | ポートデマルチプレクス。rtnetlink のリンク種別としてトランク上にポート別 netdev を重ねる。GPL だがソースは開示に含まれず、実機バイナリのみ (インターフェースは npuforge が解読済み) |
| `mv_nwa_host.c` / `mv_nwa_host.h` (`module-host/` 配下) | NetAgent ホストモジュール。ポート属性・リンク状態のメールボックス通信 |

- ライセンス: Marvell 分は GPL-2.0-only 表記 (ファイルヘッダの SPDX で確認された範囲)。`usfp` は GPL-2.0 / BSD-2-Clause の選択式。
- Sophos はこのソースへ自社パッチを当てて出荷している (例: `0010-giu_tx_stuck_skb_fix_v2.patch`、`0011-giu_nic_cookie_init.patch`、`0027-pcie_ep_armada-giu_nic-SQ-fixes.patch`)。移植時はパッチ適用済みの挙動を正とする (npuforge の giu 文書に3件のバグ詳細あり)。
- 想定カーネル: コプロ側が 4.14.207-10.22.03 (SDK 10.22.03)。ホスト側 SFOS のカーネル版数は ISO 入手後に確定する。コード自体は 4.14〜5.x 世代の Linux ドライバ API で書かれている。
- 規模感: FreeBSD 再実装 npuep は `contrib/npuep/` の .c/.h 合計 24,731 行 (フロー/IPsec オフロード込み)。基本データパスに必要な中核 (facility + mvmgmt + GIU + NWA + RPC の一部) はその一部。純正 `pcie_ep_armada` 自体の行数は ISO 入手後に実測する。
- SR-IOV VF (`0x7081`) について: GIU のコマンド体系は PF/VF 両対応 (client_type に `CDT_VF`) だが、純正構成・npuep とも PF 駆動が本線。VF 専用ドライバの移植は計画に含めない。

## 3. コプロセッサ側の構成 (変更しない前提の理解)

コプロ上では次が動いており、ホストドライバはこれらの対向相手になる。

- Marvell MUSDK の Network Management Proxy (NMP): GIU ファシリティのターゲット側。オープンソースでプロトコル仕様が読める
- Sophos NetAgent デーモン: `nwa` ファシリティのメールボックスを処理し、88E6193X スイッチ (UMSD) と PHY を操作する。ポートのリンク・MTU・MAC・フィルタ設定は全てここ経由
- Sophos `usfp` ユーザーランド高速パス: RPC ファシリティを処理し、受信フレームの振り分け表 (LIF テーブル) を持つ。ホストのハンドシェイクを契機に起動し、起動時に LIF テーブルを初期化する

## 4. ユーザーランド依存の評価

結論: **データパスはカーネルモジュールのみで完結する。ホスト側デーモンは不要。** ただし起動前に1つだけユーザーランドの仕事がある。

### 4.1 必須: コプロのリセット解除 (ユーザーランド、小物)

- ARMADA 系ボード (XGS 126/136 = アセンブリ AMDA0201) では、電源投入時にコプロは MCP2210 の GPIO で**リセット保持された状態**にある。保持したままでは PCIe エンドポイント自体が応答しない (BAR 読みは返ってこないため、ドライバ側からの回復手段はない)。
- 解除は「保持値 → 解除値」の**パルス**が必須 (解除値だけを書いても起動しないことが実測されている)。AMDA0201 の値: 保持 `0xFFFF`、解除 `0xFFD7`、対象マスク `0x0029`。
- 書き込みは MCP2210 の揮発設定に対して行い、電源断で工場状態 (保持) に戻る。したがって**毎ブート実行**する。NVRAM へ焼いて固定してはいけない (安全側の退路が消える)。
- Linux では MCP2210 は標準の hidraw デバイスとして見えるため、実装は 64 バイトレポートを読み書きする単機能ツールで足りる。npuforge の `mcp2210.py` (os-xgs-npu リポ内、`src/opnsense/scripts/npuctl/`) が実績のある実装で、プロトコル上の注意点 (初回コマンドのドロップ、応答の残留バイト、キュー非同期への対処として「毎回ドレイン + エコー確認 + タイムアウト付き読み」) まで文書化されている。
- ボード同定は MCP2210 の EEPROM 先頭2バイト (アセンブリ番号) でも、SMBIOS シリアル内の埋め込みでも可能。不明なボードではリセット線を駆動しないガードを入れる。

### 4.2 不要: データパス用のホスト側デーモン

- facility ハンドシェイク、mvmgmt、GIU、NetAgent メールボックス、RPC は全てカーネルモジュールから共有メモリ + DMA リング + ドアベルで完結する。純正構成でもホスト側の対向は全てカーネルモジュール (`pcinet`、`giu_nic`、`mv_nwa_host`、`mv_pport`) である。
- NetAgent の実体はコプロ側デーモンだが、ホストから見れば BAR0 内メールボックスへの読み書きであり、ホスト側ユーザーランドは関与しない。
- RPC の LIF テーブル書き込みは応答待ちを伴うため、カーネル内ではスリープ可能な専用スレッドから実行する (npuep の実装形態)。これもデーモンではない。

### 4.3 ハートビートの維持

- facility ハンドシェイクの `HOST_ALIVE` ビットはコプロ側が読むたびにクリアするハートビートであり、ドライバが定期的に立て続ける必要がある。立て忘れるとコプロ側はホスト不在と判断する。カーネル内タイマ/ワークで処理する。

## 5. プロトコル要約 (npuforge 文書の転記)

### 5.1 facility フレームワーク

- BAR2 上端に facility ウィンドウがある (16 MB BAR2 では `BAR2 + 0xEFC000` 起点)。`npu_bar_map` (version 5、cookie `0xD0FAC10D`) が facility 5 種 (ctrl / mvmgmt / nwa / rpc / giu) の配置を公開する。公開はアトミックではなく、cookie の後にエントリが順に現れる (リセットパルス後 約14 秒が実測)。未公開領域は全ビット 1 で読める。
- 配置はコンパイル時定数で決め打ちせず、必ず実行時にマップを読んで決める (ファームウェア更新で動く可能性がある)。
- ハンドシェイク (ctrl ファシリティ、cookie `0xAFACAFAC`): コプロが `TRGT_INIT` を立て → ホストが MSI-X を確保してから `HOST_INIT` を立て → `HOST_ALIVE` を立て続ける。コプロの起動スクリプトは `(handshake & 0x0b) == 0x0b` を待つ。
- target→host ドアベルは合計5本 (mvmgmt 1、giu 4) で、facility 順のフラットな MSI-X ベクタ番号になる。mvmgmt の本数は IRQ マクロが 0 でも 1 として数える (ベンダーコメント: "Workaround for MSI NMP zero MSIX ID entry issue")。MSI-X テーブル自体が BAR0 + 0x1000 (GIU ウィンドウ内) にあるため、BAR0 のマップは必須。
- コプロはドアベルを「MSI メッセージを自分で書く」ことで鳴らす。ベクタを解放してもコプロは書き続けるため、ドライバのアンロード時は先にハンドシェイクから降り、最後にバスマスタを切る。確実な停止はリセットパルスのみ。

### 5.2 mvmgmt (管理リンク)

- ホスト⇔コプロ間の仮想 Ethernet。リングはホストメモリ上に置き、コプロがアウトバウンドウィンドウ経由でアクセスする。DMA アドレスは **2^36 未満**が必須 (`dma_set_mask_and_coherent(DMA_BIT_MASK(36))` 相当)。
- ドアベルは使わず両側 10 ms ポーリング (ベンダーソースの `dbell_nr = 0` 固定。出荷バイナリでも一致を確認済み)。受信割り込みは実装しない。
- 制御構造体 (40 バイト) に RX/TX キューの物理アドレスを単一の 8 バイト書き込みで公開し、その後 `link_status = PCINET_LINK_HOST_UP (0x82)` を書く。コプロが `PCINET_LINK_ESTABLISHED (0x83)` を返す。
- インデックスは自分の分だけを保持し、共有ワードから読み戻して添字に使わない (相手側 AArch64 の 64 ビット合并ストアで壊れる危険があるため)。相手のインデックスは毎回レンジチェックする。
- 停止時は `NETIF_STOP → LINK_IS_DOWN` の交換を完了してから DMA メモリを解放する。未完了のまま解放するとコプロが解放済みメモリへ書き続ける。

### 5.3 GIU データパス (AGNIC)

- 設定構造体 `agnic_config_mem` は BAR0 の facility ウィンドウ先頭 (1 KB)。リングの生産/消費インデックスも BAR0 内 (オフセット `dev_use_size` 以降) にあり、通常メモリではなく MMIO として扱う。
- コマンド/通知リングはホストメモリ上の 64 バイトディスクリプタ x 256。応答は必ず2ディスクリプタに跨る (2つ目が `LAST`)。コマンドは `cmd_idx` で照合し、`0xFFFF` はコプロ発の通知 (リンク変化、キープアライブ)。
- 立ち上げ手順 (順序が契約): `CC_PF_INIT` → `CC_PF_INGRESS_TC_ADD` → `CC_PF_INGRESS_DATA_Q_ADD` → `CC_PF_EGRESS_TC_ADD` → `CC_PF_EGRESS_DATA_Q_ADD` → `CC_PF_INIT_DONE` → (インターフェース up 時に) `CC_PF_ENABLE`。
- フレームには **66 バイトのプレフィクス** (2 バイトのポート ID (ネットワークバイトオーダ) + 64 バイトのメタデータ) が付く。VLAN タグではない。ポート ID は2系統: スイッチ配下 10 ポートが `0x8000 + n*0x100` (n=1..10、`0x8000` 自体はスイッチのアップリンク)、SoC 直結 4 ポートが `0x0001`〜`0x0004`。
- 純正 Linux では `giu_nic` がトランクを出し、`mv_pport` がタグで振り分けてポート別 netdev を作る。OpenWrt 移植でも同じ2層構造 (トランク + スタックド netdev) が自然。

### 5.4 NetAgent (nwa)

- BAR0 + 0x4000 の 64 KB メールボックス (cookie `0xCAFEBABE`)。ドアベルなし、両側ポーリング。1リクエスト約 12 ms (相手異常時は最大 約4 秒) かかるため、データパスやロック保持中からは呼ばない。
- ホストから応答がある操作は4つだけ: `SWITCH_INIT (0x01)`、`PORT_ATTR_SET (0x03)`、`PORT_ATTR_GET (0x04)`、`ALL_COMB_PORT_INFO (0x45)`。属性: 管理状態 (0x00)、MTU (0x02)、MAC (0x03)、リンク速度取得 (0x04)、promiscuous (0x45)、all-multicast (0x46)。
- **MAC 属性 (0x03) はスイッチのユニキャスト受信を武装する操作でもある**。送らないポートはブロードキャストしか受信できない。promiscuous (0x45) はブリッジ所属ポートに、all-multicast (0x46) は IPv6 を使うルーテッドポートに必須。
- 拒否 (status 付き ACK) とタイムアウトは区別する。拒否は再試行せず、タイムアウトは上限付きで再試行する。

### 5.5 RPC (受信成立条件)

- BAR2 + 0x2000 の 1 MB ウィンドウ。DMA リング + host→target ドアベル1本。先頭8バイト (magic `0xD7D3AB00` 等) は単一の 64 ビットストアで、0 を書いてから本値を書く。
- high リングを1本 (ドアベル共有、空でよい) 必ず宣言する。宣言しないとコプロ側のタスクレットが自己再スケジュールし続けるライブロックになり、復旧はコールド電源断のみ。
- 受信を成立させるにはポート毎に `RPC_CMD_LIF_ADD_UPDATE (3)` (fwd_mode=1 (L2)、offload_disabled=1、update_mask `0x00FF` で作成) と `RPC_CMD_PPORT_UPDATE (5)` (タグはリトルエンディアンで書く。データパスのフレーム内タグはビッグエンディアン) を送る。
- **コプロ側 usfp はハンドシェイクの約13秒後に LIF テーブルを初期化する**。それ以前の書き込みは応答 rc 0 でも消える。対策は「書いた後に `RPC_CMD_LO_LIF_READ` で読み戻して検証し、消えていたら書き直す」を専用スレッドで回すこと。
- コマンド番号はベンダーバージョンでずれる (v23 では +1)。`PLATFORM_READ` の応答で版を判定してから使う。

### 5.6 スイッチと PHY の扱い

- 88E6193X の初期化と TCAM 等の管理はコプロ側 (UMSD + NetAgent) が担う。ホストドライバがスイッチレジスタを直接叩く場面はない。ホストの仕事は NetAgent 属性と GIU タグ、RPC テーブルの整合を取ることに限られる。
- AQR412C (ラベル 9〜12) も同様にコプロ側管理。ホストからは SoC 直結ポートとしてタグ `0x0001`〜`0x0004` で扱う。

## 6. 移植計画

### Stage 1: リセット解除と facility 読み取り

- MCP2210 hidraw ツールの Linux 版 (保持→解除パルス、アセンブリ番号ガード、毎ブート実行フック)
- 最小限の読み取り手段 (PCI sysfs + /dev/mem は OpenWrt では制約があるため、小さなプラットフォームモジュールか VFIO 経由) で `npu_bar_map` の cookie と facility 配置、ctrl cookie を読めることを確認する
- 完了条件: リセットパルス後に cookie `0xD0FAC10D` / `0xAFACAFAC` が読め、コプロのコンソール (ホスト uart2 = 0x3E8) に "Waiting for host driver handshake to complete" が出る

### Stage 2: facility コア + ハンドシェイク + mvmgmt

- `pcie_ep_armada` の facility 層を 6.12 向けに移植 (BAR マップ、MSI-X 割当、ハンドシェイク、ハートビート)
- `pcinet` を移植し mvmgmt0 を確立 (`LINK_ESTABLISHED` 到達、コプロとの疎通)
- 完了条件: 再起動を挟んでも mvmgmt が再確立し、ティアダウン→再ロードがコプロを巻き込まずに行える

### Stage 3: GIU データパス + pport

- `giu_nic` のコマンドチャネルと立ち上げ7コマンド、データキュー (初期は TC 1 / キュー 1 でよい)、バッファプール
- `mv_pport` 相当を新規実装 (ソースが開示に無いため、npuforge の解読インターフェースを元に rtnetlink スタックド netdev として書く) し、14 ポート分の netdev を出す
- 完了条件: 2ポート間の L2 疎通 (タグ往復) と、ポート毎のリンク通知反映

### Stage 4: NetAgent + RPC プログラミング

- `mv_nwa_host` 移植: SWITCH_INIT、属性 set/get、リンクポーリング、promisc/all-multicast の自動追随
- RPC チャネル実装と LIF/PPORT プログラミングスレッド (読み戻し検証 + usfp 初期化競合へのリトライ)
- 完了条件: 全14ポートでユニキャスト受信が成立し、ブリッジ所属と IPv6 疎通が確認できる

### Stage 5: OpenWrt 統合

- kmod パッケージ化 (ImageBuilder の自作パッケージとして `kmod-npuep` 相当を作り、XGS136 用イメージに同梱)
- netifd / board.d 連携: ポート名と現行 config (br-lan に eth 相当を束ねる構成) へのマッピング、リセット解除ツールの procd 化
- sysupgrade 耐性と、ドライバ不在時に USB NIC へフォールバックできる構成の維持

## 7. カーネル API 差分の見通し (4.14/5.x 世代 → 6.12)

- ネットデバイス: `ndo_*` のシグネチャ変更、ページ プール前提の受信 API への移行圧力 (ベンダー実装は skb ベースのまま移植可能か要検証)、GRO/GSO フラグの扱い
- DMA: `dma_set_mask_and_coherent` の 36 ビット指定は現行 API でも有効。コヒーレント確保と DMA ハンドルの扱いは概ね互換
- MSI-X: `pci_alloc_irq_vectors` 系への置き換え (ベンダーコードが旧 `pci_enable_msix_range` 世代なら要書き換え)
- タイマ/遅延実行: `timer_setup`、ワークキューの API は世代差が小さい
- rtnetlink リンク種別 (pport): `rtnl_link_ops` の構造は比較的安定。新規実装で吸収する
- その他: `class_create` 等のデバイスモデル、proc/sysctl の作法、`ioremap` の属性指定 (BAR はデバイスメモリとしてマップする)

## 8. 難所トップ3

1. **usfp の起動競合と RPC テーブルの生存競争**。ハンドシェイク後 約13 秒でコプロ側が LIF テーブルを初期化するため、書いた設定が応答成功のまま消える。読み戻し検証と再書き込みを前提に設計しないと「送信はできるが受信だけ黙って死ぬ」状態になる。high リング未宣言のライブロック (復旧は電源断のみ) も同居する。
2. **スイッチ受信フィルタの意味論**。MAC 属性でユニキャスト武装、promiscuous でブリッジ、all-multicast で IPv6 という3点セットを netdev の状態変化に正しく追随させないと、リンクが上がって見えるのに通信できないポートになる。ポート ID の2系統 (スイッチ `0x8x00` 系 / SoC 直結 `0x0001`〜) の取り違えも同じ症状になる。
3. **ティアダウンとリセットの安全性**。ホストが正規手順を踏まずに消えると、コプロは解放済み DMA バッファへ書き込み続け、MSI も止まらない。再起動・モジュール再ロード・クラッシュの各経路で「ハンドシェイク離脱 → バスマスタ解除 → 必要ならリセットパルス」の順序を保証する設計が安全上必須。加えて、リセット保持中のエンドポイントへの BAR 読みは応答が返らずホストが止まるため、生存確認は必ず config 空間読みで行う。

その他の注意点: DMA 36 ビット上限、MCP2210 トランスポートの不誠実さ (応答バッファの残留、初回コマンドのドロップ)、NetAgent メールボックスの遅さ (異常時 約4 秒) とロック設計、RPC コマンド番号のベンダーバージョン依存。

## 9. 素材と参照

- `research/SFOS_OSS-SOURCE.md` — 純正ソースの入手記録 (入手完了後に SHA256 等を追記)
- `research/os-xgs-npu/` — npuforge の os-xgs-npu リポ (BSD-2-Clause) の clone。プロトコル転記と FreeBSD 実装が移植時の照合相手になる
- npuforge.org の文書: facility-protocol / mvmgmt / giu / netagent / rpc / npu-bring-up (npuep 配下)
- os-xgs-npu `docs/provenance.md` (ARMADA) と `docs/octeontx/provenance.md` — 素材の出所とライセンス境界の記録

## 10. ISO 入手後の実測による訂正・補足

SFOS_OSS ISO を入手し、`vendor/sfos-oss-22.0.1/` へ抽出した実物で §2・§6・§7 の前提を検証した結果。実測値の詳細は `vendor/sfos-oss-22.0.1/README.md`。

### 10.1 mv_pport のソースは開示されている (訂正)

- §2 の表と §6 Stage 3 で「ソースは開示に含まれず、実機バイナリのみ」「相当品を新規実装」としていたが、GPL パッケージに `pport` コンポーネントの全ソースが含まれていた (16 ファイル、4,390 行。`pport_main.c` / `pport_dev.c` / `pport_core.c` / `pport_netlink.c` / `pportproc.c` と UAPI ヘッダ群)。
- Stage 3 の作業は新規実装ではなく、ベンダーソース (GPL-2.0) + Sophos パッチ 20 件の移植に変わる。npuforge の解読インターフェースは照合用として引き続き有効。

### 10.2 対象カーネル世代は 6.12 まで到達済み (訂正)

- pristine ソース内の `LINUX_VERSION_CODE` 分岐は 4.14〜5.10 世代が中心だが、SFOS の出荷構成では Sophos パッチが上乗せされ、kernel 6.1 / 6.8 / **6.12** 対応が含まれる (`patches/pcie_ep_armada/0029-pcie_ep_armada-kernel-6p12-support.patch`、`patches/pport/0016-pport-kernel-6p12-support.patch` 他、pcie_ep_armada 28 件・pport 20 件)。
- したがって §7 の作業は「4.14/5.x 世代 API からの一からの移植」ではなく、「パッチ適用済みの 6.12 対応コードを OpenWrt の 6.12.112 へ統合する」ことが中心になる。残る差分は OpenWrt 側のカーネル設定・パッケージング・netifd 連携が主で、ドライバ API 差分の吸収はパッチ列が担う。
- netagent には Sophos パッチは無い (パッチディレクトリは空で、pristine のまま出荷)。

### 10.3 モジュール構成と規模の実測

Kbuild によるホスト側モジュール対応 (§2 のファイル表の確定版):

| モジュール | ソース | 行数 |
|---|---|---|
| `mv_armada_drv` | `armada_pci.c` + `facility_host.c` | 189 + 1,288 |
| `mv_pcinet_drv` | `pcinet.c` + `pcinet_host.c` | 1,186 + 138 |
| `mv_giu_drv` | `giu_nic.c` + `giu_nic_ethtool.c` + `giu_nic_mgmt.c` + `giu_custom_mgmt.c` | 4,478 + 174 + 591 + 126 |
| `mv_pport` | pport コンポーネント一式 | 4,390 (全体) |
| `mv_nwa_host` | `netagent/module-host/mv_nwa_host.c` + `.h` | 1,595 + 427 |

- `pcie_ep_armada` 全体は 40 ファイル / 12,723 行で、ターゲット側 (`facility_target.c` 1,457 行、`armada_ep.c`、`pcinet_target.c`、`facility_dma_copy.c`) も同梱される。移植対象はホスト側のみだが、プロトコルの対向仕様としてターゲット側ソースが読める。
- `armada_pci.c` の PCI ID テーブルが bind するのは PF `11ab:7080` のみ。VF `0x7081` はヘッダで定義されるがホストドライバの対象外 (§2 の VF 方針と一致)。
- ビルド順序 (GPL パッケージ README が正本): `pport` → `netagent/module-host` → `pcie_ep_armada` (`MV_PCIE_EP_HOST=m`、`PPORT_INC_DIR` 指定、`KBUILD_EXTRA_SYMBOLS` に pport の `Module.symvers`)。

### 10.4 開示範囲の確定

- `netagent` の tarball に含まれるのはホストモジュール (`module-host/`) のみで、コプロ側 NetAgent デーモンのソースは含まれない (§3 の「コプロ側は変更しない前提」に影響なし)。
- `rpc_provider` と `custom_mod` は GPL パッケージ README で "sample app" と明記され、Fastpath チームはコンパイルも使用もしていない。両者ともソースは GPL パッケージに含まれない。`rpc_handler` のソースも含まれず、パッケージ定義のみ。Stage 4 の RPC 実装はホスト側カーネルモジュールと、コプロ側 usfp / rpc ハンドラとの対向で完結させる前提に変更はない。
- `usfp` は manifest の 46 コンポーネントに含まれない。
