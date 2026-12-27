#!/system/bin/sh
# phone.sh: zram reads with and without the prefetches of zrampf.ko (pf.c), on the Mi 9T, as root. The
# steps, with the codecs' modules already in /data/local/tmp/seqlz (../../phone-apps/run.sh needs them too):
#
#   build.sh <out>                                       zrampf.ko
#   aarch64-linux-android30-clang -O2 -static -o <out>/pfread pfread.c -lm
#   adb push <out>/zrampf.ko <out>/pfread phone.sh /data/local/tmp/zram-phone/
#   adb push <corpus> /data/local/tmp/zram-phone/pages   private data, deleted at the end
#   adb shell "su -c 'sh /data/local/tmp/zram-phone/phone.sh'" | tee log.txt; summary.py log.txt
#
# ROUNDS (2), PASSES (5) and CODECS from the environment. MODULE=seqlz_<name> for a codec's own prefetch: its
# module, built by ../build.sh, goes next to this file. Each core at a fixed clock, a run
# waits up to 5 minutes for 45 C. The clocks are set back at the end, also after an error.
cd "$(dirname "$0")" || exit 1
Q=/data/local/tmp/seqlz; saved=""
own_pf() { for p in /sys/module/seqlz_*/parameters/pf; do [ -e $p ] && echo $1 > $p; done; }
restore() {
  for x in $saved; do set -- $(echo $x | tr , ' '); echo $2 > $1/scaling_governor; echo $4 > $1/scaling_max_freq; echo $3 > $1/scaling_min_freq; echo $4 > $1/scaling_max_freq; done
  echo 1 > /sys/block/zrampf0/reset 2>/dev/null; rmmod zrampf; [ -z "$MODULE" ] || rmmod $MODULE; own_pf 1; rm -f pages; echo RESTORED
}
trap restore EXIT
for m in lz4_compress lz4 seqlz_crypto xxhash zstd_compress zstd_decompress zstd; do insmod $Q/$m.ko 2>/dev/null; done
[ -z "$MODULE" ] || insmod ./$MODULE.ko || exit 1
# the codecs' own prefetch off, else "off" would have it; pfread switches $MODULE's
own_pf 0
insmod ./zrampf.ko || { dmesg | tail -5; exit 1; }
cat /sys/block/zrampf0/comp_algorithm
for cc in 7:2208000 2:1804800; do
  f=/sys/devices/system/cpu/cpu${cc%%:*}/cpufreq
  saved="$f,$(cat $f/scaling_governor),$(cat $f/cpuinfo_min_freq),$(cat $f/cpuinfo_max_freq) $saved"
  echo performance > $f/scaling_governor; echo ${cc#*:} > $f/scaling_max_freq; echo ${cc#*:} > $f/scaling_min_freq; echo ${cc#*:} > $f/scaling_max_freq
done
for r in $(seq ${ROUNDS:-2}); do for cc in 7:2208000 2:1804800; do for a in ${CODECS:-lz4 seqlz-main-2 seqlz-main-3 zstd}; do
  c=${cc%%:*}; w=0
  while [ $w -lt 60 ]; do hot=0; for z in /sys/class/thermal/thermal_zone*; do case $(cat $z/type) in cpu-0-max-step|cpu-1-max-step) [ $(cat $z/temp) -gt 45000 ] && hot=1;; esac; done; [ $hot = 0 ] && break; sleep 5; w=$((w+1)); done
  echo "RUN round $r cpu $c $a clock $(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq) waited $((w*5)) s"
  taskset $(printf %x $((1 << c))) ./pfread pages $a ${PASSES:-5} $MODULE
  echo "END clock $(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq)"
done; done; done
echo "PF ALL DONE"
