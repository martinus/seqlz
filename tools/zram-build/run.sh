#!/usr/bin/env bash
# SPDX-License-Identifier: MIT OR GPL-2.0-only
#
# run.sh <linux tree> <out dir>: runs a job in a VM that is short of memory, with zram as its only
# swap, once per codec and round. Public sources only, no page dump needed. The kernel has seqlz as
# tools/kernel-port/port.py writes it. What zram stores takes its memory from the job.
#
#   JOB=build   the default: x86-64 defconfig of the same tree into a tmpfs, so the compilers' memory and the
#               objects are swapped
#   JOB=search  JOBS processes, each with a full text index (SQLite's FTS5) of SIZE MB of the kernel source in
#               its memory, answer COUNT queries each. The time of the queries counts, not of the indexing
#   JOB=tabs    Chrome, headless, with the pages of PAGES open (pages.sh fetches some). Each comes to the front
#               in turn, COUNT rounds, without a pause. The time from the switch to the next picture counts
#
#   ALGOS    zram's codecs, a level after a colon, default lzo-rle,lz4,zstd:3,seqlz:1,seqlz:2,seqlz:3
#   ROUNDS   default 6; the codecs take turns, each round starts at the next one
#   MEM      of the VM, default 1280M; with 2G there is too little swapping to tell codecs apart
#   CPUS     of the VM, default 16, pinned to the host's CPUs 0 to CPUS - 1
#   JOBS     of make, default 24; the processes of search, default 4
#   SIZE     MB of source per process of search, default 60
#   COUNT    queries per process of search, default 1500; rounds of tabs, default 6
#   PAGES    the directory with the pages of tabs
#   LLVM=1   the VM's kernel built with clang
#   DUMP     a file: what is in zram DUMP_AT seconds (default 10) after the job started goes there, raw as from
#            /dev/zram0, for seqlz-import-raw. With one codec and ROUNDS=1; the job's time is no measurement then
#   WORK     a directory that keeps the VM's kernel for the next run with the same tree, default a temporary one
#
# Writes <out dir>/log.txt and prints summary.py's table. Fix the clock before, e.g. cputune lock.
# Needs qemu with KVM, mke2fs and what a kernel build needs, about 10 GB in $TMPDIR; search needs python3, tabs
# google-chrome and node. The VM sees the host's root read-only and has no network.
set -euo pipefail
[[ $# -eq 2 ]] || { sed -n '4,/^set /{/^#/p}' "$0" >&2; exit 2; }
tree=$1
out=$(realpath -m "$2")
here=$(cd "$(dirname "$0")" && pwd)
job=${JOB:-build}
case $job in
build) jobs=${JOBS:-24} count=0 ;;
search) jobs=${JOBS:-4} count=${COUNT:-1500} ;;
tabs) jobs=1 count=${COUNT:-6}; [[ -d ${PAGES:-} ]] || { echo "JOB=tabs needs PAGES=<directory>, see pages.sh" >&2; exit 2; } ;;
*) echo "no job $job" >&2; exit 2 ;;
esac
[[ -z ${DUMP:-} ]] || { [[ ${ROUNDS:-6} == 1 && ${ALGOS:-,} != *,* ]] || { echo "DUMP needs ROUNDS=1 and one codec in ALGOS" >&2; exit 2; }; }
mkdir -p "$out"
work=${WORK:-$(mktemp -d)}
[[ -n ${WORK:-} ]] || trap 'rm -rf "$work"' EXIT
mkdir -p "$work"
pages=()
if [[ $job == tabs ]]; then
    rm -f "$work/pages.img"
    mke2fs -q -t ext4 -d "$PAGES" "$work/pages.img" 512M
    pages=(-drive "file=$work/pages.img,if=virtio,format=raw,readonly=on")
fi
dump=()
if [[ -n ${DUMP:-} ]]; then
    (umask 077; rm -f "$DUMP"; truncate -s 8G "$DUMP")
    dump=(-drive "file=$DUMP,if=virtio,format=raw")
fi
if [[ ! -e $work/done ]]; then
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
    touch "$work/done"
fi
{
    echo "SETUP $(git -C "$tree" rev-parse --short=12 HEAD) mem ${MEM:-1280M} cpus ${CPUS:-16} job $job jobs $jobs size ${SIZE:-60} count $count"
    grep -h "^CONFIG_CC_VERSION_TEXT" "$work/build/.config"
} >"$out/log.txt"
algos=${ALGOS:-lzo-rle,lz4,zstd:3,seqlz:1,seqlz:2,seqlz:3}
for ((r = 1; r <= ${ROUNDS:-6}; r++)); do
    for a in ${algos//,/ }; do
        echo "RUN round $r $a $(date +%T)" >>"$out/log.txt"
        timeout 1800 taskset -c "0-$((${CPUS:-16} - 1))" qemu-system-x86_64 -enable-kvm -cpu host -smp "${CPUS:-16}" -m "${MEM:-1280M}" \
            -kernel "$work/build/arch/x86/boot/bzImage" -nographic -no-reboot -nic none \
            -drive "file=$work/src.img,if=virtio,format=raw,readonly=on" "${pages[@]}" "${dump[@]}" \
            -virtfs local,id=root,path=/,mount_tag=hostroot,security_model=none,readonly=on,multidevs=remap \
            -append "console=ttyS0 quiet panic=-1 root=hostroot rootfstype=9p rootflags=trans=virtio,version=9p2000.L,cache=loose,msize=1048576 ro init=$here/init.sh zram.num_devices=1 zb.algo=$a zb.job=$job zb.jobs=$jobs zb.size=${SIZE:-60} zb.count=$count${DUMP:+ zb.dump_at=${DUMP_AT:-10}}" </dev/null |
            tr -d '\r' | grep -a -E "RESULT|panic|Out of memory" >>"$out/log.txt" || echo "RESULT $a FAILED, the VM did not end" >>"$out/log.txt"
    done
    [[ $algos != *,* ]] || algos=${algos#*,},${algos%%,*}
done
python3 "$here/summary.py" "$out/log.txt"
