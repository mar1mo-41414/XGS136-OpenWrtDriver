# XGS136-OpenWrtDriver

Sophos XGS 136 の Marvell CN9131 コプロセッサ (PCIe `11ab:7080`) 向け、OpenWrt (Linux 6.12) ホストドライバのリポジトリ。移植済みドライバ一式、無人ブート列、再セットアップ用パッケージ、移植の記録を収める。

## 対象ハードウェア

XGS 136 は2コンピュータ構成である。

- ホスト: AMD Ryzen Embedded R1606G (x86_64、8GB RAM、M.2 SATA SSD)。OpenWrt が動く側。
- コプロセッサ: Marvell CN9131 (AP807 + CP115 x2、ARM)。背面の全14ポートを所有し、自身の Linux (工場出荷ファームウェア) を単独起動する。コプロ側は変更しない。
- 接続: PCIe Gen3 x4、デバイス `11ab:7080` (BAR0 1MB / BAR2 16MB / BAR4 16MB、MSI-X 16本、SR-IOV VF `0x7081`)。
- 背面ポート: ラベル1–8 と F1/F2 (SFP) は Marvell 88E6193X スイッチ配下、ラベル9–12 は AQR412C クアッド PHY 直結 (2.5GbE はラベル11・12 のみ。ラベル9・10 は 1GbE)。
- 前面はインジケータランプ群・USB 2.0・COM (Micro-B) のみで、LAN ポートは全て背面にある。前面 COM はホストのシリアルコンソール、ターゲット (コプロ) のコンソールはホストの `/dev/ttyS2` から入る。

素の OpenWrt にはこのエンドポイントのドライバが存在せず、背面ポートは1つも使えない。本リポジトリのドライバがそれを担う。

## プロトコル要素

ホスト⇔コプロ間は BAR 上の共有メモリと DMA リング、ドアベルで通信する。データパスはカーネルモジュールのみで完結し、ホスト側ユーザーランドデーモンは不要 (NetAgent の実体はコプロ側)。

- facility フレームワーク: BAR2 上端の facility ウィンドウ (基底 BAR2+0xEFC000) に cookie `0xAFACAFAC` のテーブル (facility 5種) と BARMAP (cookie `0xD0FAC10D`) が公開される。コプロは単独起動してハンドシェイクを待ち、ホストドライバが HOST_INIT / HOST_ALIVE を立てると NetAgent・usfp を起動する。
- mvmgmt (`mv_pcinet_drv`): 管理用仮想 Ethernet `mvmgmt0`。ドアベルなしのポーリング駆動。
- GIU データパス (`mv_giu_drv`): トランク netdev `mv-pcimux0` を出す。フレームには 66 バイトのプレフィクス (ポートタグ 2バイト + メタデータ 64バイト) が付く。
- pport (`mv_pport`): トランク上でタグごとにポート別 netdev (`pport_*`) を出す。
- NetAgent ホスト側 (`mv_nwa_host`): BAR0+0x4000 のメールボックス経由で SWITCH_INIT を受け、タグ表から pport netdev を自動生成する。ポートの MAC・promiscuous・all-multicast 属性設定もここ経由 (MAC 属性はスイッチのユニキャスト受信の武装を兼ねる)。
- RPC (`rpcprog`、補助モジュール): RPC チャネルを開設し、ポート毎の LIF 表とタグ結合をプログラミングする。ユニキャスト受信の成立条件。high リングの宣言とドアベルは必ずセットで行う (未宣言のドアベルはターゲットをライブロックさせる)。

ドライバの原典は SFOS_OSS 22.0.1 の GPL ソース (Marvell pcie_ep_armada / pport / netagent ホスト側) + Sophos パッチ列 (6.12 対応を含む)。プロトコルの照合には npuforge (os-xgs-npu、FreeBSD 実装) の公開文書を使った。詳細は `docs/XGS136-NPU-PORTING.md`。

## 現在の到達点

- XGS136 が SSD から無人ブートし、OpenWrt 25.12.6 (カーネル 6.12.112) + 本ドライバで全背面ポートを駆動できることを確認済み。PPPoE セッションの確立、br-lan (ラベル1–7) / WAN (ラベル8) 構成、Tailscale ノードとしての動作、ファイアウォール設定と併用した場合の動作まで確認済み。
- 全14ポートが独立 netdev として動作する。2.5G ポート (ラベル11・12) は 2500Mb/s でのリンクと双方向フレーム通過を実測済み。
- SFP (F1/F2) は**光モジュールと DAC のみ使用可能**。RJ45 (1000BASE-T) モジュールはベンダー・型番の異なる2個体とも約2–4秒周期のフラップを再現し使用不可と確定した (スロットの serdes が 1000BASE-X 系で、銅モジュールの SGMII オートネゴシエーションと噛み合わないため)。
- PoE は受電デバイスが無く未検証 (給電はターゲット側の仕事で、ホストドライバの完成とは独立)。

## ラベルと netdev の対応 (実測)

| 背面ラベル | netdev | タグ | 接続 | 備考 |
|---|---|---|---|---|
| 1 | pport_l0s0p1 | 0x8100 | スイッチ | carrier 実測で同定。br-lan |
| 2 | pport_l0s0p2 | 0x8200 | スイッチ | br-lan |
| 3 | pport_l0s0p3 | 0x8300 | スイッチ | br-lan |
| 4 | pport_l0s0p4 | 0x8400 | スイッチ | br-lan |
| 5 | pport_l0s0p5 | 0x8500 | スイッチ | br-lan |
| 6 | pport_l0s0p6 | 0x8600 | スイッチ | br-lan |
| 7 | pport_l0s0p7 | 0x8700 | スイッチ | br-lan |
| 8 | pport_l0s0p8 | 0x8800 | スイッチ | carrier 実測で同定。WAN (PPPoE) |
| 9 | pport_l1 | 0x0001 | AQR412C | 1GbE |
| 10 | pport_l3 | 0x0003 | AQR412C | 1GbE |
| 11 | pport_l4 | 0x0004 | AQR412C | 2.5GbE。ラベル12とのループバックで実証 |
| 12 | pport_l2 | 0x0002 | AQR412C | 2.5GbE。ラベル11とのループバックで実証 |
| F1 | pport_l0s0p9 | 0x8900 | SFP | 光モジュールで実証。sfp0 |
| F2 | pport_l0s0p10 | 0x8a00 | SFP | 光モジュールで実証 |

この他に `pport_l0` (タグ 0x0000) と `pport_l0s0p0` (タグ 0x8000、スイッチのアップリンク) が生成され、pport netdev は合計16個になる。ラベル1・8・11・12・F1・F2 は個別の carrier / ループバック実測で同定し、その他は SWITCH_INIT のタグ表の順序と切替時のリンク確認で整合を取った。

## リポジトリ構成

- `package/` — 再セットアップ用パッケージ (ビルド済みモジュール6点、rootfs オーバーレイ、install.sh、network 雛形)。使い方は `package/README.md`。
- `docs/SETUP.md` — ゼロからの再セットアップ手順書 (モジュールビルド → イメージ構築 → SSD 書き込み → 配線 → 初回確認)。
- `docs/XGS136-NPU-PORTING.md` — 移植計画とプロトコル要約、実測による訂正 (設計の原典)。
- `src/` — ポート済みドライバソース (pport / pcie_ep_armada / netagent / rpcprog)。OpenWrt 統合変更は2件のみ。
- `vendor/sfos-oss-22.0.1/` — SFOS_OSS の GPL ソースから抽出した原典 (不変)。
- `boot/` — 無人ブート列 (`boot-seq.sh` v6 と init.d スクリプト `xgs136-npu`)。package/files/ 内の配置分と同一。
- `build/` — OpenWrt SDK によるモジュールビルド環境 (`build/build_modules.sh`)。SDK 本体とビルド成果物は git 管理外。
- `tools/` — 実測・検証用ツール (barprobe、serlog.py、pcapdump、ターゲット操作系)。
- `research/` — ISO 開封成果物等の調査素材 (git 管理外)。

## 再ビルドの要点

モジュールはカーネル 6.12.112 専用 (vermagic `6.12.112 SMP mod_unload`)。カーネルが変わる場合は OpenWrt 25.12.6 SDK のカーネルツリーで `build/build_modules.sh build` を実行して再ビルドする。ビルド順序は pport → pcie_ep_armada → netagent (rpcprog は pcie_ep_armada ツリー外の補助モジュールで、`src/rpcprog/` から単独でビルドする)。

## 運用上の注意 (抜粋)

- **pport を network namespace へ移動しない**。netns を削除すると pport が消失し、復旧は再起動のみ。
- netifd 管理下のインターフェースを `ifdown` すると、その pport は admin-down のまま残る。ブート時は boot-seq が全 pport を up するため通常運用では発生しない。
- PPPoE は carrier が無いと netifd が pppd を起動しない。未結線ポートでの切り分けには `force_link '1'` が要る。
- モジュールの再ロードは、ターゲット (コプロ) を先に再起動してハンドシェイク待ちに戻し、ホストも再起動するのが正順。秩序だった rmmod ではターゲット側スタックはリセットされない。
- mvmgmt0 はファイアウォールのどのゾーンにも入れない (管理経路は信頼しない)。
