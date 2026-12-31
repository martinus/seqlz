#!/bin/bash
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# init.sh: /init of the VMs of run.sh. The host's root is mounted read-only, the kernel source is on
# /dev/vda, what a job writes on a tmpfs. zram0 is the only swap, with the codec of zb.algo=<name>[:<level>].
# Runs the job zb.job= once and prints RESULT lines. A job has two parts, <job>_setup, which is not timed,
# and <job>_run, which is.
export PATH=/usr/bin:/usr/sbin HOME=/tmp LC_ALL=C TMPDIR=/tmp KBUILD_BUILD_TIMESTAMP=0 KBUILD_BUILD_USER=u KBUILD_BUILD_HOST=h
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev 2>/dev/null
ln -s /proc/self/fd /dev/fd
mount -t tmpfs -o size=16g tmp /tmp; mkdir /tmp/src /tmp/out
mount -t ext4 -o ro,noatime /dev/vda /tmp/src
for w in $(</proc/cmdline); do case $w in zb.*) declare "${w#zb.}";; esac; done
z=/sys/block/zram0
echo "${algo%%:*}" >$z/comp_algorithm
[[ $algo == *:* ]] && echo "algo=${algo%%:*} level=${algo#*:}" >$z/algorithm_params
echo "${disk:-8G}" >$z/disksize
mkswap /dev/zram0 >/dev/null; swapon -d /dev/zram0
# as a phone or a Chromebook sets it up: no readahead, zram costs less than reading a file again
echo 0 >/proc/sys/vm/page-cluster
echo "${swappiness:-100}" >/proc/sys/vm/swappiness
mkdir -p /dev/shm; mount -t tmpfs shm /dev/shm; ip link set lo up 2>/dev/null
here=${0%/*}
go() { : >/tmp/go; wait "$job_pid"; }
# waits until the job in the background is set up, or has ended
ready() { until [[ -e /tmp/ready ]]; do kill -0 "$job_pid" 2>/dev/null || return 1; sleep 0.1; done; }

# build: the kernel, x86-64 defconfig
build_setup() {
    cd /tmp/src || return
    make -s O=/tmp/out defconfig >/dev/null
    # the toolchain into the page cache, so that the first codec does not pay for it
    make -s -j"$(nproc)" O=/tmp/out prepare >/dev/null 2>&1
}
build_run() { make -s -j"$jobs" O=/tmp/out vmlinux; }

# search: a full text index of the kernel source in the memory of $jobs processes, which answer queries
search_setup() { /usr/bin/python3 "$here/search.py" /tmp/src "$jobs" "$size" "$count" & job_pid=$!; ready; }
search_run() { go; }

# tabs: a browser with the pages of /dev/vdb open, one after the other comes to the front
tabs_setup() {
    mkdir /tmp/pages; mount -t ext4 -o ro,noatime /dev/vdb /tmp/pages
    node "$here/tabs.js" /tmp/pages "$count" & job_pid=$!; ready
}
tabs_run() { go; }

job=${job:-build}
"${job}_setup" >/tmp/log 2>&1 || { echo "RESULT $algo FAILED in the setup"; tail -5 /tmp/log; }
stat() { awk '/^cpu /{print $2, $4, $7 + $8, $6}' /proc/stat; }
vm() { awk -v k="$1" '$1 == k {print $2}' /proc/vmstat; }
sample() { while :; do read -r o _ u _ < <(tr -s " " <$z/mm_stat); echo "$o $u"; sleep 1; done >/tmp/mem; }
s0=($(stat)); i0=$(vm pswpin); o0=$(vm pswpout); m0=$(vm pgmajfault); f0=$(vm workingset_refault_file)
sample & sampler=$!; t0=$EPOCHREALTIME
if [[ -n ${dump_at:-} ]]; then
    # the pages in zram while the job runs, to the last disk; what is not in use reads as zeros
    for dump in /dev/vd?; do :; done
    {
        sleep "$dump_at"
        dd if=/dev/zram0 of="$dump" bs=1M conv=sparse,fsync 2>/dev/null || echo "RESULT $algo FAILED the dump was not written"
        [[ ! -e /tmp/ended ]] || echo "RESULT $algo FAILED the job ended before the dump was done, so pages are missing: more work or a smaller DUMP_AT"
    } & dumper=$!
fi
"${job}_run" >>/tmp/log 2>&1; rc=$?
: >/tmp/ended
[[ -z ${dumper:-} ]] || wait "$dumper"
t1=$EPOCHREALTIME; kill $sampler; s1=($(stat))
echo "RESULT $algo rc $rc real $(((${t1/./} - ${t0/./}) / 1000)) ms user $((s1[0] - s0[0])) sys $((s1[1] - s0[1])) iowait $((s1[3] - s0[3])) pswpin $(($(vm pswpin) - i0)) pswpout $(($(vm pswpout) - o0)) majfault $(($(vm pgmajfault) - m0)) refault_file $(($(vm workingset_refault_file) - f0)) oom $(vm oom_kill) $(awk '{o += $1; u += $2; if ($2 > m) m = $2; n++} END {printf "zram_mean_orig %d zram_mean_used %d zram_max_used %d", o / n, u / n, m}' /tmp/mem)"
grep -a "^LATENCY" /tmp/log | sed "s/^/RESULT $algo /"
echo "RESULT $algo mm_stat $(tr -s ' ' <$z/mm_stat)"
[[ $rc == 0 ]] || { echo "RESULT $algo FAILED"; tail -5 /tmp/log | sed "s/^/RESULT $algo log /"; }
sync; echo o >/proc/sysrq-trigger
# builtins only: the power off takes the disk with the programs away first, and init must not end
while :; do :; done
