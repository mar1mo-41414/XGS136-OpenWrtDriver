# /dev/mvmdio-uio 経由の MIB カウンタ読み (mvmdio-stats)

88E6193X のポート別 MIB (RMON) カウンタを、MSD ドライバをロードせずに読むためのツール。実装は `tools/mvmdio-stats/` (ソース、Makefile、自己テスト、ビルド済み aarch64 バイナリ)。

## 1. 読み手順 (MSD の Amethyst_msdPortRmon.c で確認)

MIB カウンタは素のレジスタではなく、Global 1 (内部デバイス 0x1B) の Stats Operation レジスタ (0x1D) を介したキャプチャで読む。

1. Stats Operation の StatsBusy (bit 15) が 0 になるまでポーリングする。
2. Stats Operation へ READ_COUNTER コマンドワードを書く: `0x8000 | (4 << 12) | ((port + 1) << 5) | (bank 1 なら 1 << 10) | (counter & 0x1f)` (op = 4 が Amethyst_STATS_READ_COUNTER)。
3. StatsBusy が 0 になるまで再度ポーリングする。
4. Stats Counter レジスタ 0x1E (上位 16 ビット) と 0x1F (下位) を読み、32 ビット値に組み立てる。

READ_COUNTER はキャプチャ+読みであり、カウンタ自体は変更しない。クリアは FLUSH 系 (op = 1 / 2) のみで、本ツールからは到達できない (§2)。

## 2. 書き込みの規律

- 間接書き込みの対象は (デバイス 0x1B、レジスタ 0x1D) だけにコード上で限定し、値は READ_COUNTER コマンドワードの形 (busy ビットあり、op フィールド = 4、bit 11 = 0、ポートフィールド = (port + 1) で port は 0〜10) を満たすものだけを許可する。不一致はバス交通を出す前に拒否する。
- 転送・設定系レジスタ (Port VLAN Map を含む) への書き込み経路は存在しない。
- セマフォは MSD と同じ規約: マルチチップ取引ごとに `/mvmdio-uio-genRdWr`、キャプチャ列全体に `/mvmdio-uio-stats` (MSD の statsRegsSem) を取る。どちらも作らない・unlink しない。
- 化け対策: 各キャプチャを 2 回行い、不一致なら 3 回目を取って中央値を採用する。レジスタ読みは mvmdio-reader と同じ「2 回連続一致」確認付き。
- モック自己テスト (selftest.sh) は全件パス。モックは規律外の書き込みで即時異常終了する作りで、全ケースを通じて無発火。

## 3. CLI

```
mvmdio-stats [--bus N] [--addr A] [--dev PATH] [--sem|--sem-required|--no-sem]
             <counter PORT COUNTER | mib PORT | mib-all>
```

- COUNTER は 0〜31 (bank 0) または 0x400〜0x41f (bank 1) で指定する。カウンタ名と番号の対応は Amethyst_msdPortRmon.h の AMETHYST_MSD_STATS_COUNTERS による。
- `mib` / `mib-all` は観測用サブセット 13 種 (InGoodOctetsLo、InUnicasts、InBroadcasts、InMulticasts、OutOctetsLo、OutUnicasts、OutMulticasts、OutBroadcasts、InFCSErr、InDiscards、InFiltered、InAccepted、OutDiscards) を読む。
- 実行前にスイッチ ID (デバイス 0、レジスタ 0x03) が 0x193x であることを確認するインタロックがある。

## 4. ビルドと成果物

- `make test` (モック自己テスト)、`make cross-docker` (開発機の Debian 12 builder で aarch64 静的ビルド)。
- 成果物: `tools/mvmdio-stats/mvmdio-stats.aarch64` (707,888 バイト、SHA-256 `2ed2ac9bd07334a79777fdff19f39a48aff698262b4bb087d933d9b8f15c3fba`)。
- ターゲットへの配置は ttyS2 コンソール経由の base64 分割転送 + SHA-256 照合。
