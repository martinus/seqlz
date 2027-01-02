#!/system/bin/sh
# setup.sh <algo> <hog MiB> [nolmk|psi|-] [disksize bytes]: the phone silent and in flight mode, which stays on after a reboot, zram0
# with algo as the only swap, the modules loaded, the hog started; nolmk switches the kernel's lowmemorykiller off until the next boot
algo=$1; hog=${2:-1536}; disk=${4:-5368709120}
[ "$3" = nolmk ] && echo 0 > /sys/module/lowmemorykiller/parameters/enable_lmk
# psi: the kernel's lowmemorykiller off and hidden, so that lmkd, restarted, kills by memory pressure
# as on current phones; needs su -mm for the mount
if [ "$3" = psi ]; then
  echo 0 > /sys/module/lowmemorykiller/parameters/enable_lmk
  mount -t tmpfs -o ro,size=4k tmpfs /sys/module/lowmemorykiller/parameters
  setprop ctl.restart lmkd; sleep 3
  echo "lmk params: $(ls /sys/module/lowmemorykiller/parameters | wc -l), lmkd $(getprop init.svc.lmkd)"
fi
cd /data/local/tmp/seqlz || exit 1
svc power stayon usb; input keyevent 224; wm dismiss-keyguard
# Android's limit on cached processes, 32 here and half of it for empty ones, kills by count and not by
# memory. This is activity's setProcessLimit() of Android 11, the developer options' limit. The flag
# max_cached_processes is not enough: Android set it back in round 1 of every run and killed 6 of the
# apps each time, before 29 Dec 2026
service call activity 43 i32 200 > /dev/null
# offline: what an app loads from the network differs between runs, and so does its memory
[ -n "$ONLINE" ] || { cmd connectivity airplane-mode enable; svc wifi disable; }
# silent: the media apps of the workload start playing on their own
for s in 1 2 3 4 5; do cmd media_session volume --stream $s --set 0 > /dev/null 2>&1; done
# tm.ko prefetches for every other page itself, so the codec's module does not, but tm-variants leaves it to the modules
case $algo in tm-variants) pf=1;; tm-*) pf=0;; *) pf=1;; esac
for m in lz4_compress lz4 xxhash zstd_compress zstd_decompress zstd zstd_4k zstd_new; do insmod $m.ko 2>/dev/null; done
for m in seqlz_*.ko; do insmod $m pf=$pf 2>/dev/null; done
# the timer around a codec, ../zram-phone/timer/, for the algorithms tm-<codec>
case $algo in tm-*) (echo 777 > /proc/self/oom_score_adj; insmod tm.ko adj=777 ${VARIANTS:+variants=$VARIANTS}); dmesg | grep "tm: insmod" | tail -1;; esac
# a sample of the pages the codec gets, ../zram-phone/cap/, for the algorithms cap-<codec>; its 160 MiB
# are taken from hog, so that the apps have the same RAM
case $algo in cap-*) (echo 777 > /proc/self/oom_score_adj; insmod cap.ko adj=777) || exit 1; dmesg | grep "cap: insmod" | tail -1; hog=$((hog - 160));; esac
swapoff /dev/block/zram0 || exit 1
echo 1 > /sys/block/zram0/reset
echo $algo > /sys/block/zram0/comp_algorithm || exit 1
echo $disk > /sys/block/zram0/disksize
mkswap /dev/block/zram0 > /dev/null && swapon /dev/block/zram0 || exit 1
cat /sys/block/zram0/comp_algorithm; cat /proc/swaps
nohup ./hog $hog > hog.log 2>&1 &
sleep 5; p=$(pidof hog); echo -1000 > /proc/$p/oom_score_adj; cat hog.log
# LITTLE=1: a phone without big cores, the Mi 9T's two A76 off until the next boot. mi_thermald switches them on
# again with every app that starts, so it gets a dummy for the switches; it opens them once, so restart it
if [ -n "$LITTLE" ]; then
  echo 1 > dummy
  for c in 6 7; do echo 0 > /sys/devices/system/cpu/cpu$c/online; mount -o bind /data/local/tmp/seqlz/dummy /sys/devices/system/cpu/cpu$c/online; done
  setprop ctl.restart mi_thermald; sleep 2
fi
sync; echo 3 > /proc/sys/vm/drop_caches; sleep 10
echo "cpus $(cat /sys/devices/system/cpu/online)"
echo "airplane $(cmd connectivity airplane-mode)"; dumpsys activity settings | grep -E "CUR_MAX_CACHED|CUR_MAX_EMPTY" | tr -s " " | tr "\n" " "; echo
