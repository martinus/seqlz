#!/bin/bash
# build.sh <out dir>: cap.ko (cap.c) for the Mi 9T's Linux 4.14. Needs what ../build.sh needs.
set -euo pipefail
[[ $# -eq 1 ]] || { sed -n '2p' "$0" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); out=$(realpath -m "$1")
K=${MI9T_KERNEL:-$HOME/opt/mi9t-kernel}; T=${NDK_R21E:-$HOME/opt/android-ndk-r21e}/toolchains
rm -rf "$out"; mkdir -p "$out"
cp "$here/cap.c" "$out"/
echo 'obj-m += cap.o' >"$out/Kbuild"
export PATH=$T/llvm/prebuilt/linux-x86_64/bin:$T/aarch64-linux-android-4.9/prebuilt/linux-x86_64/bin:$PATH
make -C "$K/src" O="$K/out" ARCH=arm64 CC=clang CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-linux-android- \
    HOSTCFLAGS=-I"$K/hoststub" M="$out" modules 2>&1 | grep -E 'error|warning|WARNING|\*\*\*' || true
python3 "$here/../patch_versions.py" "$K/phone-crcs.txt" "$K/out/Module.symvers" "$out/cap.ko"
ls -l "$out/cap.ko"
