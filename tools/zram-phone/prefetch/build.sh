#!/bin/bash
# build.sh <out dir>: the phone's zram 4.14 and zsmalloc as one module of its own, zrampf.ko, devices
# /dev/block/zrampf<n>, class zrampf-control, with prefetches of the compressed data before a page is
# decompressed (parameter pf, see pf.c). Needs what ../build.sh needs. change.py makes the changes.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); out=$(realpath -m "$1")
K=${MI9T_KERNEL:-$HOME/opt/mi9t-kernel}; T=${NDK_R21E:-$HOME/opt/android-ndk-r21e}/toolchains
rm -rf "$out"; mkdir -p "$out"
cp "$K"/src/drivers/block/zram/{zcomp.c,zcomp.h,zram_drv.c,zram_drv.h,zram_dedup.h} "$out"/
cp "$K/src/mm/zsmalloc.c" "$out"/
python3 -I "$here/change.py" "$out"
# the kernel has zsmalloc too: every function of its interface gets a name of its own
for f in create_pool destroy_pool malloc free huge_class_size map_object unmap_object get_total_pages compact pool_stats; do
    echo "#define zs_$f zrampf_zs_$f"
done > "$out/names.h"
printf 'obj-m += zrampf.o\nzrampf-y := zcomp.o zram_drv.o zsmalloc.o\nccflags-y += -include $(src)/names.h\n' > "$out/Kbuild"
export PATH=$T/llvm/prebuilt/linux-x86_64/bin:$T/aarch64-linux-android-4.9/prebuilt/linux-x86_64/bin:$PATH
make -C "$K/src" O="$K/out" ARCH=arm64 CC=clang CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-linux-android- \
    HOSTCFLAGS=-I"$K/hoststub" M="$out" modules 2>&1 | grep -E 'error|warning|WARNING|\*\*\*' || true
python3 "$here/../patch_versions.py" "$K/phone-crcs.txt" "$K/out/Module.symvers" "$out/zrampf.ko" | awk '{c[$3" "$4" "$5]++} END{for(k in c) print c[k], k}'
ls -l "$out/zrampf.ko"
