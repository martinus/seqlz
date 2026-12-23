#!/usr/bin/env bash
# SPDX-License-Identifier: MIT OR GPL-2.0-only
#
# run.sh <linux tree> <out dir>: builds the kernel in a VM that is short of memory, with zram as its only
# swap, once per codec and round. Public sources only, no page dump needed. The kernel has seqlz as
# tools/kernel-port/port.py writes it. The VM builds x86-64 defconfig of the same tree into a tmpfs, so
# the compilers' memory and the objects are swapped, and what zram stores takes its memory from the build.
#
#   ALGOS    zram's codecs, a level after a colon, default lzo-rle,lz4,zstd:3,seqlz:1,seqlz:2,seqlz:3
#   ROUNDS   default 6; the codecs take turns, each round starts at the next one
#   MEM      of the VM, default 1280M; with 2G there is too little swapping to tell codecs apart
#   CPUS     of the VM, default 16, pinned to the host's CPUs 0 to CPUS - 1
#   JOBS     of make, default 24
#   LLVM=1   the VM's kernel built with clang
#
# Writes <out dir>/log.txt and prints summary.py's table. Fix the clock before, e.g. cputune lock.
# Needs qemu with KVM, mke2fs and what a kernel build needs, about 10 GB in $TMPDIR. The VM sees the host's
# root read-only and has no network.
set -euo pipefail
[[ $# -eq 2 ]] || { sed -n '4,/^set /{/^#/p}' "$0" >&2; exit 2; }
tree=$1
out=$(realpath -m "$2")
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git -C "$tree" archive HEAD | tar -x -C "$work" --one-top-level=src
mke2fs -q -t ext4 -d "$work/src" "$work/src.img" 4G
python3 "$here/../kernel-port/port.py" "$work/src" >/dev/null
kmake=(make ${LLVM:+LLVM=$LLVM} -C "$work/src" O="$work/build")
"${kmake[@]}" defconfig >/dev/null
"$work/src/scripts/config" --file "$work/build/.config" --enable SWAP --enable ZRAM --enable ZSMALLOC \
    --enable ZRAM_BACKEND_LZ4 --enable ZRAM_BACKEND_LZO --enable ZRAM_BACKEND_ZSTD --enable ZRAM_BACKEND_SEQLZ \
    --enable SEQLZ --enable ZRAM_MULTI_COMP --enable DEVTMPFS --enable EXT4_FS --enable VIRTIO_BLK \
    --enable NET_9P --enable NET_9P_VIRTIO --enable 9P_FS --disable ZSWAP
"${kmake[@]}" olddefconfig >/dev/null
"${kmake[@]}" -j"$(nproc)" bzImage >/dev/null
{
    echo "SETUP $(git -C "$tree" rev-parse --short=12 HEAD) mem ${MEM:-1280M} cpus ${CPUS:-16} jobs ${JOBS:-24}"
    grep -h "^CONFIG_CC_VERSION_TEXT" "$work/build/.config"
} >"$out/log.txt"
algos=${ALGOS:-lzo-rle,lz4,zstd:3,seqlz:1,seqlz:2,seqlz:3}
for ((r = 1; r <= ${ROUNDS:-6}; r++)); do
    for a in ${algos//,/ }; do
        echo "RUN round $r $a $(date +%T)" >>"$out/log.txt"
        timeout 1800 taskset -c "0-$((${CPUS:-16} - 1))" qemu-system-x86_64 -enable-kvm -cpu host -smp "${CPUS:-16}" -m "${MEM:-1280M}" \
            -kernel "$work/build/arch/x86/boot/bzImage" -nographic -no-reboot -nic none \
            -drive "file=$work/src.img,if=virtio,format=raw,readonly=on" \
            -virtfs local,id=root,path=/,mount_tag=hostroot,security_model=none,readonly=on,multidevs=remap \
            -append "console=ttyS0 quiet panic=-1 root=hostroot rootfstype=9p rootflags=trans=virtio,version=9p2000.L,cache=loose,msize=1048576 ro init=$here/init.sh zram.num_devices=1 zb.algo=$a zb.jobs=${JOBS:-24}" </dev/null |
            tr -d '\r' | grep -a -E "RESULT|panic|Out of memory" >>"$out/log.txt" || echo "RESULT $a FAILED, the VM did not end" >>"$out/log.txt"
    done
    algos=${algos#*,},${algos%%,*}
done
python3 "$here/summary.py" "$out/log.txt"
