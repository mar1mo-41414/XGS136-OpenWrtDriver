#!/bin/bash
# OpenWrt 25.12.6 SDK のカーネルツリーでベンダーモジュールをビルドする
# 使い方: build_modules.sh [extract|build|all]
set -u
REPO="$HOME/GitTmp/myClaude/XGS136-OpenWrtDriver"
B="$REPO/build"
mkdir -p "$B/logs" "$B/modules"

do_extract() {
  cd "$B"
  if [ ! -f sdk.sha256.ok ]; then
    sha256sum -c sdk.sha256 && touch sdk.sha256.ok || { echo "SHA256 MISMATCH"; return 1; }
  fi
  if [ ! -d sdk ]; then
    mkdir sdk
    tar --zstd -xf sdk.tar.zst -C sdk --strip-components=1
  fi
  ls "$B/sdk"
}

sdk_env() {
  KDIR=$(ls -d "$B"/sdk/build_dir/target-*/linux-*/linux-6.12.* 2>/dev/null | head -1)
  TC=$(ls -d "$B"/sdk/staging_dir/toolchain-* 2>/dev/null | head -1)
  echo "KDIR=$KDIR"
  echo "TC=$TC"
  [ -n "$KDIR" ] && ls "$KDIR" | head -5
  [ -n "$KDIR" ] && cat "$KDIR/include/config/kernel.release" 2>/dev/null
}

do_build() {
  KDIR=$(ls -d "$B"/sdk/build_dir/target-*/linux-*/linux-6.12.* | head -1)
  TC=$(ls -d "$B"/sdk/staging_dir/toolchain-* | head -1)
  export ARCH=x86
  export CROSS_COMPILE="$TC/bin/x86_64-openwrt-linux-musl-"
  export PATH="$TC/bin:$PATH"
  S="$REPO/src"

  echo "### pport"
  make -C "$S/pport" KDIR="$KDIR" > "$B/logs/pport.log" 2>&1
  echo "pport exit=$?"
  tail -3 "$B/logs/pport.log"

  echo "### pcie_ep_armada"
  PPORT_INC_DIR="$S/pport" MV_PCIE_EP_HOST=m \
  KBUILD_EXTRA_SYMBOLS="$S/pport/Module.symvers" \
    make -C "$S/pcie_ep_armada" KDIR="$KDIR" > "$B/logs/pcie_ep_armada.log" 2>&1
  echo "pcie_ep_armada exit=$?"
  tail -3 "$B/logs/pcie_ep_armada.log"

  echo "### netagent"
  # netagent は mv_pport と mv_armada_drv の両方の export を参照するため最後にビルドする
  # (コンパイル順の話であり、ロード順は pport → armada → giu → pcinet → nwa のまま)
  PPORT_INC_DIR="$S/pport" FACILITY_INC_DIR="$S/pcie_ep_armada/include" \
  KBUILD_EXTRA_SYMBOLS="$S/pport/Module.symvers $S/pcie_ep_armada/Module.symvers" \
    make -C "$S/netagent/module-host" KDIR="$KDIR" > "$B/logs/netagent.log" 2>&1
  echo "netagent exit=$?"
  tail -3 "$B/logs/netagent.log"

  echo "### collect"
  find "$S" -name "*.ko" -exec ls -la {} \;
  find "$S" -name "*.ko" -exec cp {} "$B/modules/" \;
  for f in "$B"/modules/*.ko; do
    echo "--- $(basename $f)"
    modinfo "$f" | grep -E "^(vermagic|depends)"
  done
}

case "${1:-all}" in
  extract) do_extract ;;
  env) sdk_env ;;
  build) do_build ;;
  all) do_extract && sdk_env ;;
esac
