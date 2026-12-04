# XGS136 コプロドライバ セットアップパッケージ

XGS136 の背面ポートを OpenWrt 25.12.6 で使うためのドライバ一式を、「適用するだけ」で導入できる形にまとめたパッケージ。

**対象は OpenWrt 25.12.6 / カーネル 6.12.112 専用**。モジュールの vermagic は `6.12.112 SMP mod_unload` で、カーネル版数が異なるシステムには入らない (install.sh が検査して停止する)。

## 中身

```
package/
├── README.md          この文書
├── install.sh         稼働中システムへの導入スクリプト
├── network.uci        network 設定の完成形雛形 (自動適用はしない)
├── modules/
│   └── 6.12.112/      ビルド済みカーネルモジュール6点 (単体保管用)
│       ├── mv_pport.ko
│       ├── mv_armada_drv.ko
│       ├── mv_giu_drv.ko
│       ├── mv_pcinet_drv.ko
│       ├── mv_nwa_host.ko
│       └── rpcprog.ko
└── files/             rootfs オーバーレイ (そのまま / に重ねる構造)
    ├── lib/modules/6.12.112/          modules/ と同一の6点
    ├── usr/lib/xgs136/
    │   ├── boot-seq.sh    無人ブート列本体 (v6)
    │   ├── barprobe       facility テーブルの読み取りツール
    │   └── serlog.py      ターゲットココンソールの常駐記録
    ├── etc/init.d/xgs136-npu          起動スクリプト (START=99)
    └── etc/rc.d/S99xgs136-npu         ../init.d/xgs136-npu へのリンク
```

`modules/` と `files/lib/modules/` の .ko は同一物。収納時に md5 一致を検証済み (値は本リポジトリの git 履歴を参照)。

モジュールの役割とロード順 (boot-seq.sh が SFOS 順序で insmod する):

1. `mv_pport` — ポートデマルチプレクス
2. `mv_armada_drv` — facility フレームワークとハンドシェイク
3. `mv_giu_drv` (`num_qs_per_tc=4`) — GIU データパス、トランク `mv-pcimux0`
4. `mv_pcinet_drv` — 管理リンク `mvmgmt0`
5. `mv_nwa_host` — NetAgent ホスト側、pport netdev の自動生成
6. `rpcprog` — RPC チャネル開設と LIF/タグ表プログラミング (ユニキャスト受信の成立条件)

## 使い方

### 経路A: ImageBuilder の files/ オーバーレイとして組み込む

イメージ構築時に `files/` の中身を ImageBuilder の `files/` (FILES= で指定するディレクトリ) へそのままコピーする。`etc/rc.d/S99xgs136-npu` のシンボリックリンクも含めてコピーすること (リンクが通常ファイルになると起動しない)。

再セットアップ全体の手順は `docs/SETUP.md`。

### 経路B: 稼働中システムへ install.sh で入れる

素の OpenWrt 25.12.6 が稼働している XGS136 へ後付けする場合:

1. パッケージ一式を対象機へ転送する (例: `scp -r package root@<対象機>:/tmp/xgs136-package`)。
2. 対象機で実行する: `sh /tmp/xgs136-package/install.sh`
   - カーネル版数 (6.12.112) を検査し、不一致なら何もせず停止する。
   - `files/` を `/` へ配置し、権限と rc.d リンクを確認する。
   - 配置後に .ko の md5 をパッケージ側と照合する。
   - **network 設定は上書きしない**。完成形の雛形 `network.uci` を `/etc/config/network.xgs136-sample` として置き、手動適用を促すところで終わる。
3. `network.uci` を実際の環境 (PPPoE 認証情報、LAN アドレス) に合わせて編集し、`/etc/config/network` へ手動で反映する。
4. 再起動する。起動後は `/tmp/xgs136-boot.log` でブート列の完走を確認する (確認項目は `docs/SETUP.md` §5)。

## network.uci の内容

完成形の例:

- br-lan: ラベル1–7 (`pport_l0s0p1` – `pport_l0s0p7`) を束ねる
- lan: br-lan、static、`192.168.1.1/24`
- wan: ラベル8 (`pport_l0s0p8`)、PPPoE (認証情報はプレースホルダ)
- sfp0: F1 (`pport_l0s0p9`)、DHCP、`force_link '1'`、metric 2

firewall は本パッケージの範囲外 (既存の設定を引き継ぐ)。mvmgmt0 はどのゾーンにも入れないこと。

## 注意事項

- **カーネル 6.12.112 専用**。OpenWrt の版数を上げる場合はモジュールの再ビルドが必須。再ビルド方法は `docs/SETUP.md` §1 (ソースは `src/`)。
- **SFP は RJ45 モジュール不可**。スロットの serdes が 1000BASE-X 系で、RJ45 (1000BASE-T) モジュールはベンダー・型番の異なる2個体とも約2–4秒周期でフラップし使用不可と確定している。光モジュールまたは DAC を使うこと。
- **pport を network namespace へ移動しない**。netns を削除すると pport が消失し、復旧は再起動 (ターゲットとホストの双方をクリーン基線に戻す) のみ。
- netifd 管理下のインターフェースを `ifdown` すると、その pport は admin-down のまま残る。通常運用では発生しないが、実験時は `ip link set <pport> up` で戻す。
- **PPPoE は carrier が無いと起動しない**。netifd は link_state が無いデバイスの pppoe proto を起動しない (static には免除があるが pppoe には無い)。未結線ポートでの切り分けには `force_link '1'` を付ける (雛形の sfp0 が持っているのはこのため)。
- ラベルと netdev の対応は README.md (リポジトリ直下) の実測表を参照。特に WAN はラベル8 = `pport_l0s0p8` で実測同定済み。
- モジュールの再ロードは、ターゲットを先に再起動してハンドシェイク待ちに戻し、ホストも再起動するのが正順。rmmod のみではターゲット側スタックはリセットされない。
