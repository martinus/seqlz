#!/system/bin/sh
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# energy.sh <rounds> <seconds> <codec>...: the battery's current and voltage every 0.5 s into power-raw.txt, while zram
# writes or reads the same pages in a loop (zloop) on one core at its highest clock, an A55 and an A76 of the Mi 9T in
# turn. Before every loop 12 s of rest. Charging is paused, and on again at any exit. As root in /data/local/tmp/seqlz,
# with the modules of ../../phone-apps/, zloop and e.pages, 4000 pages or more, which it deletes. Its output is the log
# for energy.py.
cd /data/local/tmp/seqlz || exit 1
rounds=$1 sec=$2; shift 2
B=/sys/class/power_supply/battery; F=/sys/devices/system/cpu
dev=; pw=
end() { echo 0 > $B/input_suspend; kill $pw 2>/dev/null; for c in 2 7; do echo schedutil > $F/cpu$c/cpufreq/scaling_governor; done; [ -n "$dev" ] && { echo 1 > /sys/block/zram$dev/reset; echo $dev > /sys/class/zram-control/hot_remove; }; rm -f e.pages; echo RESTORED; }
trap end EXIT
svc power stayon usb; input keyevent 224; wm dismiss-keyguard; cmd connectivity airplane-mode enable
for m in lz4_compress lz4 xxhash zstd_compress zstd_decompress zstd; do insmod $m.ko 2>/dev/null; done
for m in seqlz_*.ko; do insmod $m pf=1 2>/dev/null; done; insmod zstd_new.ko 2>/dev/null
for c in 2 7; do echo performance > $F/cpu$c/cpufreq/scaling_governor; done
for d in /sys/class/devfreq/soc:qcom,cpu*; do echo performance > $d/governor; done
read -r dev < /sys/class/zram-control/hot_add
echo 1 > $B/input_suspend; sleep 10
while :; do read -r u x < /proc/uptime; read -r i < $B/current_now; read -r v < $B/voltage_now; echo "P $u $i $v"; sleep 0.5; done > power-raw.txt & pw=$!
t() { read -r u x < /proc/uptime; echo $u; }
r=1
while [ $r -le $rounds ]; do for c in 2 7; do
  for a in "$@"; do
    echo 1 > /sys/block/zram$dev/reset; echo $a > /sys/block/zram$dev/comp_algorithm || exit 1; echo 67108864 > /sys/block/zram$dev/disksize
    for m in w r; do
      input keyevent 224 # keeps the screen on
      sleep 3; b=$(t); sleep 12; echo "IDLE $r $c $a $m $b $(t)"
      echo "RUN $r $c $a $m $(read -r f < $F/cpu$c/cpufreq/scaling_cur_freq; echo $f)"; taskset $(printf %x $((1 << c))) ./zloop e.pages /dev/block/zram$dev $m $sec || echo "FAILED $?"
      read -r cap < $B/capacity; [ $cap -lt 30 ] && exit 2
    done
  done; first=$1; shift; set -- "$@" "$first"
done; r=$((r + 1)); done
