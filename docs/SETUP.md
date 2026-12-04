# XGS136 再セットアップ手順書

Sophos XGS 136 に OpenWrt 25.12.6 + CN9131 コプロドライバをゼロから再セットアップする手順。対象は「素の XGS136 (または SSD を交換した機体) に、ルーターとして稼働できる状態まで持っていく」こと。

前提の固定条件:

- OpenWrt **25.12.6 (r33311-981c978eff)**、カーネル **6.12.112**。ドライバモジュールはこのカーネル専用 (vermagic `6.12.112 SMP mod_unload`) で、他の版数では使えない。
- コプロセッサ側は工場出荷ファームウェアのまま変更しない。コプロは単独で起動し、ホストドライバのハンドシェイクを待つ。
- 作業は Linux マシン (以下「作業機」) から行う。シリアル採取や SSD 書き込みも作業機に XGS136 / SSD を接続して行う。

全体の流れ: 1. モジュールの用意 → 2. イメージ構築 → 3. SSD 書き込み → 4. 組み込みと配線 → 5. 初回起動の確認。

---

## 1. ドライバモジュールの用意

カーネル 6.12.112 のまま再セットアップする場合は、`package/modules/6.12.112/` のビルド済み6点をそのまま使う (収納時に md5 一致を検証済み)。再ビルドが必要な場合のみ以下を行う。

### 1.1 SDK の用意

- SDK: `openwrt-sdk-25.12.6-x86-64_gcc-14.3.0_musl.Linux-x86_64.tar.zst` (downloads.openwrt.org 公式、285,832,189 バイト、SHA256 `1864152619092e781fa36a401960c8e9ae42d6a364c44ee5f0b197ca5f3c0fcc`)。
- `build/` 配下に `sdk.tar.zst` と `sdk.sha256` を置き、`build/build_modules.sh extract` で検証・展開する (展開先 `build/sdk/`、カーネルツリーは linux-6.12.112 で Module.symvers 同梱)。

### 1.2 ビルド

```
build/build_modules.sh build
```

- ビルド順序は pport → pcie_ep_armada → netagent (netagent は pport と armada の export シンボルを参照するため最後。コンパイル順の話で、ロード順とは別)。
- rpcprog は `src/rpcprog/` の Makefile で単独ビルドし、成果物は `build/build_modules.sh` の collect が `build/modules/` へ集める。
- ソースは `src/` (vendor/sfos-oss-22.0.1 の pristine + Sophos パッチ列を適用済み)。OpenWrt 統合変更は次の2件のみで、いずれも `src/` 側:
  1. `src/pport/pport.h`: `PPORT_XFRM` を `CONFIG_XFRM_OFFLOAD` 有効時のみ定義 (OpenWrt 6.12.112 は XFRM_OFFLOAD 無効で `struct xfrmdev_ops` が存在しないため)。
  2. `src/netagent/module-host/mv_nwa_host.c`: `nwa_port_state_set` の第2引数を `bool` → `int` に変更し、内部関数3件を static 化。
- 成果物の vermagic が `6.12.112 SMP mod_unload` であることを modinfo で確認する。

成果物 (6点): `mv_pport.ko` / `mv_armada_drv.ko` / `mv_giu_drv.ko` / `mv_pcinet_drv.ko` / `mv_nwa_host.ko` / `rpcprog.ko`。

---

## 2. イメージ構築

イメージ構築は OpenWrt の ImageBuilder で行う。設定バックアップ (§2.1) をベースにした files/ オーバーレイに、本リポジトリ `package/` のモジュールとオーバーレイ (`package/files/` の構成) を重ねてイメージを構築する。

### 2.1 設定バックアップの取得

引き継ぐ設定がある場合は、現行機で公式バックアップを取得する:

```
sysupgrade -b /tmp/xg-backup.tar.gz
```

取得した tar は、イメージ構築時に files/ オーバーレイのベースとして ImageBuilder に渡す。新規構築で引き継ぐ設定が無い場合は、既定のバックアップをベースにし、初回起動後に設定する。

### 2.2 ビルドと同梱内容

ImageBuilder で、§2.1 のバックアップから作る files/ オーバーレイを指定して x86/64 generic のイメージを構築する。

成果物: OpenWrt 25.12.6 x86/64 generic の ext4 combined-efi イメージ (.img.gz)。

同梱内容 (本リポジトリ `package/files/` と同一構成):

- .ko 6点を `lib/modules/6.12.112/` へ
- `boot/boot-seq.sh` (v6)、`tools/serlog.py` 由来の serlog.py、`build/modules/barprobe` を `usr/lib/xgs136/` へ
- `boot/xgs136-npu` を `etc/init.d/` へ、`etc/rc.d/S99xgs136-npu` のシンボリックリンクで有効化
- network 設定の書き換え: br-lan = ラベル1–7 (`pport_l0s0p1`–`p7`)、wan = ラベル8 (`pport_l0s0p8`) で PPPoE、sfp0 = F1 (`pport_l0s0p9`) で DHCP。書き換え対象はデバイス名のみで、PPPoE 認証情報の行には触れない。firewall はバックアップのまま変更しない。

ROOTFS_PARTSIZE は対象 SSD に合わせて選ぶ。実績のある2方式:

- **61000 (MiB) 一括**: SSD 64GB 級向けの既定。イメージ展開後が約64GB になり、書き込みと読み戻し照合に時間がかかる (USB 接続で約50分)。
- **2048 (MiB) 最小ビルド + 書き込み後拡張**: 書き込みを数分で終え、SSD 上でパーティションと ext4 を拡張する (§3.3)。

### 2.3 イメージの検証

書き込み前に次を確認する:

- manifest に全パッケージが収録されている。
- オーバーレイの全ファイルがイメージ内 rootfs とバイト一致する (debugfs 照合)。ドライバ関係は .ko 6点・boot-seq.sh・barprobe の md5 がリポジトリ側と一致すること、S99 シンボリックリンクの向きが一致すること。
- grub.cfg の `root=PARTUUID=...` がイメージ自身の p2 の GUID と一致する。
- e2fsck の指摘は inode bitmap 末尾 padding の既知の無害なもののみであること。

---

## 3. SSD 書き込み

### 3.1 対象の同定

対象 SSD を作業機に接続し、**デバイス名ではなくシリアル / by-id で同定する**。by-id のパスは `/dev/disk/by-id/ata-<型番>_<シリアル>` の形式になるので、接続した SSD の実シリアルと突き合わせて対象を特定する。

書き込み直前に全て一致しなければ中止する:

- by-id のリンク先デバイス
- `/sys/block/<dev>/size` のセクタ数
- シリアル
- 対象のパーティションがどこにもマウントされていないこと

### 3.2 書き込みと読み戻し照合

```
gzip -dc <イメージ>.img.gz | dd of=<by-id パス> bs=4M conv=fsync
```

書き込み後は、SSD の先頭からイメージ展開後と同バイト数を読み戻し、SHA256 が展開後イメージと完全一致することを確認する。一致しない場合は書き込みからやり直す。

### 3.3 最小イメージの場合の拡張 (書き込み後、SSD 上で実施)

1. p2 の PARTUUID を記録する (`sgdisk -i 2`)。
2. `sgdisk -e` でバックアップ GPT をディスク末尾へ移す。
3. p2 を同じ開始セクタ・同じ PARTUUID のままディスク末尾まで拡大する (p128 はセクタ 34–511 にあり、p2 の後方拡張と干渉しない)。
4. パーティションテーブルの再読み込み後、`e2fsck -f` → `resize2fs` → `e2fsck` でクリーンを確認する。ext4 の最終サイズはパーティション全量になる。

---

## 4. 組み込みと配線

1. SSD を XGS136 に組み込む。
2. 配線 (対応表は README.md の「ラベルと netdev の対応」):
   - LAN 側のケーブルは背面ラベル **1–7** へ (br-lan)。
   - WAN 回線は背面ラベル **8** へ (PPPoE)。
   - ラベル9・10 は 1GbE、ラベル11・12 は 2.5GbE の予備 / 追加用。
   - SFP (F1/F2) を使う場合は**光モジュールまたは DAC のみ**。RJ45 モジュールは使用不可 (確定事項、README.md 参照)。
3. 電源を入れる。以後は無人で起動する。

---

## 5. 初回起動の確認

### 5.1 ブート列の完走確認

起動後、ホストに SSH (ポート 22222) または LuCI で入り、`/tmp/xgs136-boot.log` を確認する。完走の目安:

- `facility table: found=1`
- モジュール5点の insmod が全て rc=0
- `trunk mv-pcimux0 up on try 1` (ロード完了の約3秒後に open するのが正しい順序。NMP 待ち窓は GIU ロード完了と同時に開き30秒で閉じるため、信号待ちをしてはいけない)
- `nwa_pports/status=1`
- `pports brought up: 16`
- rpcprog ロード後、再検証 (+30秒 / +90秒) が `14 present, 0 missing` で終わる (ハンドシェイク後約13秒に usfp が LIF 表を初期化する競合を、読み戻し検証と再プログラミングで通過する)
- `netifd lan up=1`、`ping via br-lan -> rc=0`

シリアルコンソールでも採取できる: 前面 COM (Micro-B) がホストのコンソール、ターゲットのコンソールはホストの `/dev/ttyS2` (root、パスワードなし)。boot-seq は ttyS2 のログを `/tmp/ttyS2.log` に常駐記録する。

### 5.2 ネットワーク確認

- `ip -br link` で pport 16個と `mv-pcimux0`、`mvmgmt0`、`br-lan` が見える。
- `ifstatus wan` で PPPoE セッションが up で、公IP が付いている。
- LAN 側クライアントから外向き通信ができる。
- 再起動を1回挟み、同じ状態に無人で戻ることを確認する。

### 5.3 うまくいかない場合の切り分け

- **pport が生成されない**: `/tmp/xgs136-boot.log` でトランク open の成否を見る。mgmt echo (cmd 9) タイムアウトが続く場合はターゲット側スタックが wedge している可能性がある。復旧はクリーン基線へのリセット: ターゲットのコンソール (`/dev/ttyS2`) から `busybox reboot` でターゲットをハンドシェイク待ちに戻し、ホストも再起動して双方クリーンな状態から起動し直す。モジュールの rmmod だけではターゲット側はリセットされない。
- **netifd が pport を `available: false` とする**: config 未参照の pport は netifd に device オブジェクト自体が無いのが正常。pport 生成後に config を (再) ロードすれば受け入れられる。ブート時は pport 出現時の NEWLINK で自動的に上がる。
- **PPPoE が起動しない**: carrier が無いポートでは netifd は pppd を起動しない。結線を確認する。未結線での切り分けには wan へ `force_link '1'` を一時的に付ける。
- **片方向だけ通らない**: RPC の LIF 表が usfp の初期化で消えた可能性がある。boot log の rpcprog 再検証結果を確認する。

---

## 6. 運用上の注意事項

- **pport を network namespace へ移動しない**。netns を削除すると pport が root ns へ戻らず消失し、復旧はクリーン基線リブートのみになる。ループバック検証は AF_PACKET 方式で行う。
- netifd 管理下のインターフェースを `ifdown` すると、その pport は admin-down のまま残る。実験時は `ip link set <pport> up` で戻す。
- モジュールの再ロードは §5.3 のクリーン基線手順で行う。逆順 rmmod 自体は成功しても、ターゲットが解放済み DMA へ書き続ける異常状態が残る。
- mvmgmt0 はファイアウォールのどのゾーンにも入れない。firewall は mvmgmt0 を含まない構成にする。
- SFP は光 / DAC のみ。RJ45 モジュールは個体を問わずフラップして使えない。
- sysupgrade でイメージを差し替える場合は、ドライバ同梱済みイメージを使う。素の OpenWrt イメージで上書きすると背面ポートが全て消える。
