#!/bin/bash
# run.sh: the app switching workload on a rooted Android phone over adb, zram0 on each algorithm in
# turn, a reboot before every run. The phone needs setup.sh, swapbench.sh, detach.sh, hog (hog.c built with the
# NDK's clang, --target=aarch64-linux-android30 -static) and the compressor modules in
# /data/local/tmp/seqlz, the lock screen off, Magisk's su allowed for the shell, and the Play Store's
# auto update off, so that every run has the same app versions (each run writes them to versions.txt).
#
#   ALGOS="lzo lz4 seqlz"  the algorithms, each repetition starts at another one
#   REPS="1 2 3"                the repetitions
#   DISK=5368709120             zram's disksize in bytes, one for all algorithms: the codec is the only thing that
#                               differs. Large enough not to fill up, since lmkd kills once less than 10% of
#                               the swap is free. Until 28 Dec 2026 it was scaled per algorithm to the same RAM
#   HOG=1536                    MiB that hog locks, so the apps fit in less RAM
#   LMK=psi                     the kernel's lowmemorykiller off and hidden, lmkd kills by pressure
#   ROUNDS=4                    rounds over all apps
#   NBR=1                       nbr (nbr.c, built as hog.c) around every launch from round 2 on: which
#                               neighbouring pages come back from swap together, nbr.py results. The
#                               launch times of such a run are not to be used
#   TM=1                        with algorithms tm-<codec>: how long the codec takes per page, on which cores
#                               and for whom, into tm-<round>.txt, ../zram-phone/timer/summary.py results.
#                               The launch times of such a run are not to be used
#   VARIANTS=seqlz-a,seqlz-b    with ALGOS=tm-variants TM=1: up to 4 builds of the codec in turns of 67 ms within
#                               one run, by their crypto names, ../zram-phone/timer/variants.py results
#   LITTLE=1                    the Mi 9T without its two big cores, a slower phone
#   POWER=1                     charging paused during the test, the battery's power into power.txt, power.py results
#   ONLINE=1                    with the network. Without it the phone is in flight mode, also after the runs
#   CAP=<dir>                   with algorithms cap-<codec>: 20 000 of the pages the codec compressed and 20 000 of those
#                               it decompressed, as <rep>-<algo>-{w,r}.{pages,info}, for ../zram-phone/cap/corpus.py.
#                               The launch times of such a run are not to be used. The pages can hold passwords
#   RESULTS=results             the directory for the results, one subdirectory per run
#   END=05:55                   start no run that would end after this time (a run takes about 23 min)
#
# A run where Android set its limit on cached processes back, or where a launch hung, is spoiled: both
# kill or restart apps for reasons other than the codec. It is kept as
# <rep>-<algo>-spoiled and run once more.
#
# python3 analyze.py results, python3 perlaunch.py results: the summary
OUT=${RESULTS:-results}; mkdir -p "$OUT"
read -r -a algos <<< "${ALGOS:-lzo lz4 seqlz}"
n=${#algos[@]}
case " ${algos[*]} " in *" cap-"*) mkdir -p "${CAP:?needs a directory for the pages}";; esac
# one run of algo on a freshly booted phone, into $OUT/$rep-$algo
one() {
  adb wait-for-device; adb reboot; sleep 20; adb wait-for-device
  until [ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ]; do sleep 5; done
  # the phone is busy for a while after boot: until 80% of the CPU time is idle over 10 s, at least 90 s
  # and at most 5 minutes
  sleep 90
  adb shell 'k=0; while [ $k -lt 21 ]; do read -r x a b c d e < /proc/stat; sleep 10; read -r x A B C D E < /proc/stat
    i=$((D - d)); t=$((A - a + B - b + C - c + i)); [ $((i * 100)) -ge $((t * 80)) ] && break; k=$((k + 1)); done; echo "idle after $((90 + k * 10 + 10)) s"'
  adb shell "su -mm -c 'VARIANTS=${VARIANTS:-} LITTLE=${LITTLE:-} ONLINE=${ONLINE:-} sh /data/local/tmp/seqlz/setup.sh $algo ${HOG:-1536} ${LMK:--} ${DISK:-}'" 2>&1 | tail -8 | tee "$OUT/setup.log"
  # not the last line: the USB connection was lost, or a module is missing
  grep -q ^airplane "$OUT/setup.log" || return 1
  # detached, so that it goes on when the USB connection is lost for a moment
  adb shell "su -c 'cd /data/local/tmp/seqlz && rm -rf run bench.done && POWER=${POWER:-} NBR=${NBR:-} TM=${TM:-} setsid sh detach.sh swapbench.sh run ${ROUNDS:-4} ${SET:-} > /dev/null 2>&1 < /dev/null &'"
  local stop=$(($(date +%s) + 3600))
  until timeout 600 adb shell 'until [ -e /data/local/tmp/seqlz/bench.done ]; do sleep 5; done; echo ok' 2>/dev/null | grep -q ok; do
    [ "$(date +%s)" -lt $stop ] || { echo "no end after an hour"; return 1; }
    sleep 2; timeout 60 adb wait-for-device
  done
  adb shell tail -1 /data/local/tmp/seqlz/bench.log
  rm -rf -- "${run:?}"
  adb pull /data/local/tmp/seqlz/run "$run" > /dev/null || { sleep 10; adb wait-for-device; adb pull /data/local/tmp/seqlz/run "$run" > /dev/null; }
  case $algo in cap-*) for s in w r; do
    adb exec-out "su -c 'cat /proc/cap_$s'" > "$CAP/$rep-$algo-$s.pages"
    adb exec-out "su -c 'cat /proc/cap_${s}_info'" > "$CAP/$rep-$algo-$s.info"
  done;; esac
}
spoiled() { awk '($NF == "reset" && $1 > 1) || $NF == "hung"' "$1/limit.txt" 2>/dev/null | grep -q .; }
end=$([ -n "${END:-}" ] && date -d "$END" +%s || echo 0)
# before midnight, an END after midnight is tomorrow
[ "$end" -gt 0 ] && [ "$end" -lt "$(date +%s)" ] && end=$((end + 86400))
for rep in ${REPS:-1 2 3}; do for k in $(seq 0 $((n - 1))); do
  algo=${algos[$(( (k + (rep - 1) * (n + 1) / 2) % n ))]}
  # a name of its own with NBR, so that no table mixes its launch times with a normal run's
  run="$OUT/$rep-$algo${NBR:+-nbr}"
  for try in 1 2; do
    if [ "$end" -gt 0 ] && [ $(( $(date +%s) + 25 * 60 )) -gt "$end" ]; then
      echo "=== END reached $(date +%T), not starting rep $rep $algo"; break 3
    fi
    echo "=== rep $rep $algo $(date +%T)$([ $try = 2 ] && echo ' again')"
    one || { echo "FAILED rep $rep $algo, USB or setup"; [ $try = 1 ] && continue; break; }
    echo "RESULT rep $rep $algo: $(awk '$3=="COLD" && $1>1' "$run/launches.txt" | wc -l) cold launches after round 1"
    spoiled "$run" || break
    # a second spoiled run stays where it is, analyze.py does not count it
    [ $try = 2 ] && break
    echo "SPOILED rep $rep $algo: $(awk '($NF == "reset" && $1 > 1) || $NF == "hung"' "$run/limit.txt" | tr '\n' ';')"
    rm -rf -- "$run-spoiled"; mv "$run" "$run-spoiled"
  done
done; done
echo "=== all done $(date +%T)"
