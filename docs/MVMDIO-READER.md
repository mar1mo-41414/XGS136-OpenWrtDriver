# /dev/mvmdio-uio 直接読みの最小リーダ (mvmdio-reader)

88E6193X のレジスタを、MSD ドライバをロードせずに読むための読み出し専用ツール。実装は `tools/mvmdio-reader/` (ソース、Makefile、自己テスト、ビルド済み aarch64 バイナリ)。

## 1. 背景

- UMSD_MCLI は、正解パラメータ (bus 0 / addr 2 / MultiChip) で初期化が進むとドライバロードがスイッチをリセットし、デーモン停止中は再設定が走らないため LAN 全体の転送が止まる。読み出し手段として失格。
- 本リーダは MSD を経由せず、カーネルの mvmdio-uio ドライバへ mii_data 構造体の read/write だけで SMI 取引を行う。ドライバロードもスイッチリセットも伴わない。
- 読み対象: ① スイッチ ID (内部デバイス 0・レジスタ 3、期待値 0x193x)、② 全ポートの Port Based VLAN Map (各ポートデバイス・レジスタ 0x06)。

## 2. ABI (mvmdio_uio.c、mvmdio_uio_sample.c、libMRegAccess_mvmdio_uio/Wrapper.c で確定)

- デバイス: `/dev/mvmdio-uio` を `O_RDWR` で開く。
- 構造体 (カーネル・サンプル・Wrapper で同一レイアウト):

  ```c
  typedef struct { int busId; int phyId; int reg; unsigned short data; } mii_data;
  ```

  ARM64 では sizeof = 16 (int×3 の後に u16、末尾パディング 2 バイト)。
- 読み: 構造体に (busId, phyId, reg) を入れて `read(fd, buf, sizeof(buf))`。成功時は sizeof が返り、data に読み値が入る。エラー時は -1 が返る (バスが無効な場合は `invalid bus_id`、取引失敗時は `smi read failed at Bus: X, devAddr: Y, regAddr: Z` がカーネルログに残る)。
- 書き: 同構造体に data を入れて `write()`。本リーダでは後述のコマンドレジスタ書き込みにのみ使う。
- バス番号は DT の `marvell,mvmdio-uio` ノードの列挙順 (起動ログの `bus N added`)。XGS136 ではバス 0 がスイッチ側 MDIO (プラットフォームファイルの `mdio22:0:2`)。
- キャラクタドライバ自体はオープンごとの状態もロックも持たない。個々の mii 取引は MDIO コア側 (mdiobus_read / mdiobus_write) で直列化されるが、複数取引からなるマルチチップシーケンス全体はこの層ではアトミックにならない (→ §6)。

## 3. マルチチップ間接読みの取引手順 (src/driver/msdHwAccess.c の msdMultiAddrRead と同一)

SMI ベースアドレス A (= 2)、内部デバイス D、レジスタ R に対する読み:

1. (A, reg 0) = SMI コマンドレジスタを読み、ビット 0x8000 (MSD_SMI_BUSY) が 0 になるまで繰り返す (上限は MSD と同じ 1000 回 = MSD_SMI_ACCESS_LOOP)。
2. コマンドワード `0x8000 | (1 << 12) | (2 << 10) | (D << 5) | R` = `0x9800 | (D << 5) | R` を (A, reg 0) へ書く (定数は include/driver/msdHwAccess.h: MSD_SMI_BUSY=0x8000、MSD_SMI_CLAUSE22=1 << MSD_SMI_MODE_BIT=12、MSD_SMI_READ_22=2 << MSD_SMI_OP_BIT=10、MSD_SMI_DEV_ADDR_BIT=5、MSD_SMI_REG_ADDR_BIT=0)。
3. 再度 BUSY が落ちるまで (A, reg 0) を読む。
4. (A, reg 1) = SMI データレジスタの読み値が結果。

読み取引で書くのはコマンドレジスタへの READ_22 コマンドのみ。データレジスタへの書き込みと WRITE オペコードは使わない。MSD の書き込み取引 (msdMultiAddrWrite) は「データレジスタ書き込み → コマンド書き込み」の順であり、本リーダはその前半を持たない。

## 4. 読み対象とアドレス対応 (dev/amethyst のソースで確定)

- スイッチ ID: Amethyst_msdDrvSwRegs.h の AMETHYST_QD_REG_SWITCH_ID = 0x03。msdSysConfig.c のドライバロードは baseRegAddr = 0 で (0, 0x03) を読み、88E6193X は numOfPorts = 11。
- ポート → 内部デバイス: Amethyst_msdApiInternal.h の AMETHYST_MSD_CALC_SMI_DEV_ADDR = baseRegAddr + ポート番号。baseRegAddr = 0 のため、ポート p のデバイスアドレスは p (0..10)。
- Port Based VLAN Map: AMETHYST_QD_REG_PORT_VLAN_MAP = 0x06。Amethyst_msdPortCtrl.c の Amethyst_gprtGetVlanPorts は msdGetAnyRegField(dev, phyAddr, 0x06, 0, 11) で読み、ビット 0..10 がそのポートの所属可能ポート (メンバポート) を表す。

## 5. リーダの設計

- CLI: `mvmdio-reader [--bus N] [--addr A] [--dev PATH] [--sem|--sem-required|--no-sem] [--sem-name NAME] <id|vlanmap|reg DEV REG>`。既定は bus 0 / addr 2。
- 一致確認: 各レジスタ読みは「2 回連続で同じ値が返るまで繰り返す」(上限 8 試行)。共有バス上の他者の取引でデータレジスタが差し替わっても、単発の化けはここで落ちる。
- ID インタロック: `vlanmap` は先に ID を読み、0x193x でなければ掃引しない (バス・アドレス誤りでの誤読防止)。
- セマフォ参加: MSD は msdGetAnyReg / msdSetAnyReg ごとに名前付きセマフォ `/mvmdio-uio-genRdWr` (MDIO_SEM_REG_RD_WR、/dev/shm/sem.mvmdio-uio-genRdWr) を取り、マルチチップ取引全体を囲む (msdHwAccess.c、Wrapper.c、mdio_sem.h)。xgs-bsp の xgs_mdio も同じ名前を個々の取引の前後で使う。本リーダは既定でこのセマフォが存在すれば (O_CREAT なしで開く。作らない・unlink しない) 1 回の間接読みの間だけ timed wait (3 秒) で取り、全経路で解放する。存在しなければ警告して素通りする。`--sem-required` で不在をエラーにできる。
- 出力は標準出力のみ (ターゲット内にファイルを作らない。結果はホスト側へ逐次転送できる形にする)。診断は標準エラー。
- 読み出し専用の担保: raw write の呼び出しは smi_command_write() の 1 箇所だけで、コマンドレジスタ宛・BUSY/CLAUSE22/READ_22 ビットを満たすワード以外は実行時にも弾く。

## 6. デーモン稼働中のまま実行できるか (設計評価)

### バスの利用者

- UMSD_NPU (MSD): 全レジスタアクセスを genRdWr セマフォで囲む。ポーリングで継続的に読みを行う。
- NetAgent: 同じバスをポーリングする (外部実測で読みの約 1 割が他取引と混ざる)。
- xgs-bsp のツール群: 同じセマフォを使うが、起動・初期化時のみ。

### セマフォを使わない場合の最悪形

個々の mii 取引はカーネル側で直列化されるため、ワイヤ上で取引同士が壊し合うことはない。壊れるのはマルチチップシーケンスの途中への割り込みで、次の形がある。

1. **デーモンの書き込み取引への割り込み (最も重い)**: デーモンが「データレジスタ (A,1) = V を書く → コマンドレジスタへ WRITE コマンド」の途中、本リーダの読みコマンドが割り込むと、読み結果が (A,1) を上書きし、デーモンの書き込みは V ではなく読み結果の値で実行される。結果は「デーモンが意図した 1 レジスタへの誤値書き込み」。定常時にデーモンの書き込みは稀 (設定変更・ATU/VTU 操作等) で、割り込み窓はデータ書き込みからコマンド書き込みまでの数 µs〜数十 µs。リーダ側はコマンド発行前に BUSY = 0 を確認するため、窓は「確認直後にデーモンが書き込みを始めた」場合に限られる。
2. **リーダの読みの化け**: デーモンの取引が割り込むとデータレジスタが差し替わり、誤値を読む。一致確認 (2 回連続一致) と ID インタロックで実質的に排除できる。
3. **デーモンの読みの化け**: 対称に、デーモンのポーリング読みが 1 回だけ誤値を返すことがある。デーモン側の読みは繰り返し行われるため自己回復する。
4. **起き得ないこと**: スイッチのリセット、設定の一括消失、ドライバの再ロード。本リーダは WRITE オペコードもデータレジスタ書き込みも発行しないため、その種の障害 (ドライバロードに伴うリセット) は構造的に存在しない。

### セマフォ参加時の残存リスク

- UMSD_NPU との間では (1) (3) が消える (双方が取引全体をセマフォで囲むため)。セマフォを取らない利用者 (NetAgent の経路が取るかは未確認) に対しては (2) の一致確認が引き続き必要。
- 逆方向のリスク: リーダがセマフォを保持したまま死ぬと、Sophos パッチ 0002 (sem_wait 無期限化) を適用したデーモンは次のレジスタアクセスで止まり得る。保持時間は 1 回の間接読みの間 (MDIO 取引数回分、ミリ秒未満〜数ミリ秒) で、保持中のブロッキング呼び出しはデバイス読み書きのみ。このリスクは (1) の誤書き込みより小さいと判断する。

### 結論

**デーモン稼働中の実行は可能**。条件は次のとおり。

1. ターゲット上で `/dev/shm/sem.mvmdio-uio-genRdWr` の存在を確認し、既定 (auto) または `--sem-required` で実行する。セマフォが無い場合は結果を参考値扱いとし、掃引全体を 2 回行って全ビット一致を取ること。
2. 一致確認付き読み (実装済み) を前提とする。
3. 初回のターゲット実行は保守窓内で行う: デッドマン設置、まず `id` のみ実行、直後に LAN 健全性確認、問題なければ `vlanmap` 掃引、再度健全性確認。
4. スイッチのリンク変更・設定変更が走っている最中は実行しない。

## 7. ビルドと検証

- ホストビルド (gcc) とモックビルドが警告なしで通る。
- モック自己テスト (selftest.sh) 全件パス: ID 読み (0x1930)、vlanmap 11 ポート分 (ベンダー参考形: ポート 0 = 0x07ff、他 = 0x0001)、reg 読み、初回化け注入時の一致確認での回復、BUSY 固着時のタイムアウト終了 (rc=2)、不正サブコマンド (rc=1)。モックは「コマンドレジスタへの READ_22 以外の書き込み」で即時異常終了する作りで、全ケースを通じて発火しなかった = 読み出し専用の規律を模擬スイッチ相手に検証済み。
- aarch64 静的バイナリを 開発機の Docker (Debian 12 builder、gcc-aarch64-linux-gnu 12.2.0) でクロスビルドし、qemu-aarch64-static でモック版の ID / vlanmap / BUSY 固着を再検証した。実バイナリは開発機上ではデバイスが無いためオープン失敗で正常終了する (rc=1) ことを確認。
- 成果物: `tools/mvmdio-reader/mvmdio-reader.aarch64` (ELF 64-bit ARM aarch64、静的リンク、707,544 バイト、SHA-256 `8367bb070f8762902e7bd17bb8d2e5ac6836c0df31c39866e0990433ec38b297`)。
- ターゲット実機での実行はまだ行っていない。次回保守窓で §6 の条件に沿って実施する。

## 8. 次回保守窓の実施手順案

1. デッドマン設置と基線確認 (従来どおり)。
2. バイナリをターゲットへ配置する (mvmgmt0 経由など従来の経路)。出力はコンソール経由でホスト側へ逐次転送し、ターゲット内ファイルへのリダイレクトだけに頼らない。
3. ターゲットで `ls /dev/shm/sem.mvmdio-uio-*` を確認し、セマフォ名が想定と一致するか見る。
4. デーモン稼働のまま `./mvmdio-reader id` を実行。期待: `switch-id: ... = 0x1930`。直後に LAN 健全性 (ホストからの ping 群) を確認。
5. `./mvmdio-reader vlanmap` を実行し、全ポートのマップを取得。直後に再度健全性確認。
6. マップをベンダー参考形 (ポート 0 = 全ポート、パネルポート = ポート 0 のみ) と照合し、差分があればそのまま記録する。この段では書き込みは行わない。
7. デッドマン解除、結果を記録。
