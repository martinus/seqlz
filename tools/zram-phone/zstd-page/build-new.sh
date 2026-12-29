#!/bin/bash
# build-new.sh <kernel tree> <out dir>: zstd_new.ko (zstd-new.c) for the Mi 9T's Linux 4.14 with the lib/zstd
# of <kernel tree>, a current one, built with -O3 as the codecs it is compared with. Needs what ../build.sh needs.
set -euo pipefail
[[ $# -eq 2 ]] || { sed -n '2,3p' "$0" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); tree=$(realpath "$1"); out=$(realpath -m "$2")
K=${MI9T_KERNEL:-$HOME/opt/mi9t-kernel}; T=${NDK_R21E:-$HOME/opt/android-ndk-r21e}/toolchains
rm -rf "$out"; mkdir -p "$out"
cp -r "$tree"/lib/zstd/{common,compress,decompress,*.c} "$out"/
cp "$here/zstd-new.c" "$out/zstd_new_glue.c"
cp "$tree/include/linux/zstd.h" "$out/zstd_new.h"
cp "$tree/include/linux/zstd_lib.h" "$out/zstd_new_lib.h"
cp "$tree/include/linux/zstd_errors.h" "$out/zstd_new_errors.h"
cp "$K/src/lib/xxhash.c" "$out/xxhash_new.c"
# the headers under names that 4.14 does not have, and no exports: the phone's own library is loaded too
find "$out" -name '*.[ch]' -print0 | xargs -0 sed -i -E \
    -e 's|<linux/zstd\.h>|"zstd_new.h"|; s|<linux/zstd_lib\.h>|"zstd_new_lib.h"|; s|<linux/zstd_errors\.h>|"zstd_new_errors.h"|' \
    -e 's|<linux/unaligned\.h>|<asm/unaligned.h>|; /^EXPORT_SYMBOL/d'
sed -i '/^MODULE_/d' "$out"/zstd_*_module.c "$out/xxhash_new.c"
cat >"$out/compat_new.h" <<'H'
#include <linux/compiler.h>
#include <linux/kernel.h>
#ifndef fallthrough
#define fallthrough do {} while (0)
#endif
H
objs=$(cd "$out" && find . -name '*.c' | sed 's|^\./||; s/\.c$/.o/' | sort | tr '\n' ' ')
{ echo 'obj-m += zstd_new.o'; echo "zstd_new-y := $objs"
  echo 'ccflags-y += -O3 -I$(src) -include $(src)/compat_new.h -Wno-unused-function'; } >"$out/Kbuild"
export PATH=$T/llvm/prebuilt/linux-x86_64/bin:$T/aarch64-linux-android-4.9/prebuilt/linux-x86_64/bin:$PATH
make -j8 -C "$K/src" O="$K/out" ARCH=arm64 CC=clang CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-linux-android- \
    HOSTCFLAGS=-I"$K/hoststub" M="$out" modules 2>&1 | grep -E 'error|WARNING|\*\*\*' || true
python3 "$here/../patch_versions.py" "$K/phone-crcs.txt" "$K/out/Module.symvers" "$out/zstd_new.ko"
ls -l "$out/zstd_new.ko"
