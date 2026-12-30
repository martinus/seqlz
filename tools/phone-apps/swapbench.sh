#!/system/bin/sh
# swapbench.sh <out dir> <rounds> [small]: launches the apps round after round, records every launch and the
# swap counters before and after. Run as root with the screen on and no lock screen.
out=$1; rounds=${2:-4}
mkdir -p $out
APPS="com.android.chrome com.google.android.apps.maps com.google.android.youtube com.google.android.apps.photos com.miui.gallery com.google.android.apps.docs com.google.android.apps.youtube.music com.facebook.katana com.netflix.mediaclient com.android.settings com.android.thememanager com.mi.globalbrowser com.xiaomi.calendar com.miui.notes com.miui.weather2 com.miui.securitycenter com.miui.calculator com.miui.compass com.miui.videoplayer com.android.contacts com.android.mms com.android.deskclock com.miui.player com.google.android.apps.tachyon"
[ "$3" = small ] && APPS="com.android.chrome com.google.android.apps.maps com.google.android.youtube com.google.android.apps.photos com.facebook.katana com.android.settings com.miui.gallery com.google.android.apps.youtube.music com.mi.globalbrowser"
# not com.google.android.videos: am never gives a launch time for it
snap() {
  { echo "== $1 $(date +%s)"; grep -E "^(pswpin|pswpout|pgmajfault|pgsteal_kswapd|pgsteal_direct|pgscan_kswapd|pgscan_direct|allocstall|workingset_refault) " /proc/vmstat
    echo "mm_stat $(cat /sys/block/zram0/mm_stat)"; echo "io_stat $(cat /sys/block/zram0/io_stat)"
    for p in $(ps -A -o PID,NAME | awk '$2 ~ /kswapd0/ {print $1}'); do echo "kswapd $(cut -d' ' -f14,15 /proc/$p/stat)"; done
    # the CPU time of everything, all cores and each: user, nice, system, idle, iowait, irq, softirq in 1/100 s
    grep "^cpu" /proc/stat
    echo "battery_temp $(dumpsys battery | grep temperature | tr -dc 0-9)"
    # what moves launch times besides the codec: the memory's clocks and the temperatures, as the STATE
    # lines of tools/zram-phone/, read with the shell's read so that this costs no processes
    st="STATE $1"
    for d in /sys/class/devfreq/soc:qcom,cpu*; do read -r v < $d/cur_freq; st="$st bus:${d##*qcom,}=$v"; done
    for zt in $zones; do read -r v < ${zt#*=}; st="$st ${zt%%=*}=$v"; done
    echo "$st"; echo "cpus $(cat /sys/devices/system/cpu/online)"
    grep -E "^(MemFree|MemAvailable|Cached|SwapFree):" /proc/meminfo; } >> $out/stats.txt
}
# the temperatures for snap(), found once
zones=""
for z in /sys/class/thermal/thermal_zone*; do
  read -r t < $z/type
  case $t in cpu-0-max-step|cpu-1-max-step|ddr-usr|xo_therm|battery) zones="$zones $t=$z/temp";; esac
done
# what lmkd kills and why, as it happens: at the end the log has lost most of it
logcat -b all -c
logcat -b main,system -v time -s lowmemorykiller:I > $out/lmkd-all.txt & lc=$!
# the time some and all tasks waited for memory since boot, in us, zram's memory and the free swap
mem() { echo $(sed 's/.*total=//' /proc/pressure/memory) $(awk '{print $3}' /sys/block/zram0/mm_stat) $(awk '$1=="SwapFree:" || $1=="MemAvailable:" {print $2}' /proc/meminfo); }
[ -e /sys/module/cap/parameters/on ] && echo 1 > /sys/module/cap/parameters/on
# POWER=1: charging paused, the battery's current and voltage every second into power.txt. Charging is on
# again at the end, at any exit, below 30%, and after a reboot
if [ -n "$POWER" ]; then
  B=/sys/class/power_supply/battery
  trap 'echo 0 > $B/input_suspend' EXIT
  echo 1 > $B/input_suspend; sleep 5
  while :; do
    read -r up x < /proc/uptime; read -r i < $B/current_now; read -r v < $B/voltage_now; read -r c < $B/capacity; read -r s < $B/status
    echo "$up $i $v $c $s"; [ $c -lt 30 ] && echo 0 > $B/input_suspend
    sleep 1
  done > $out/power.txt & pw=$!
fi
mark() { read -r up x < /proc/uptime; echo "$1 $up" >> $out/marks.txt; }
mark start
snap start
: > $out/launches.txt
r=1
while [ $r -le $rounds ]; do
  for a in $APPS; do
    comp=$(cmd package resolve-activity --brief $a | tail -1)
    # which pages are in swap now, and which came back when am returns and again when the app is left
    np=
    if [ -n "$NBR" ] && [ $r -gt 1 ]; then
      rm -f $out/nbr.txt.ready; echo "LAUNCH $r $a" >> $out/nbr.txt
      ./nbr $out/nbr.txt $(stat -c %u /data/data/$a) & np=$!
      k=0; while [ ! -f $out/nbr.txt.ready ] && kill -0 $np 2>/dev/null && [ $k -lt 300 ]; do sleep 0.1; k=$((k + 1)); done
    fi
    # the pages swapped in and the major faults while the launch runs, columns 5 and 6
    v0=$(awk '$1=="pswpin" || $1=="pgmajfault" {printf "%s ", $2}' /proc/vmstat)
    # am's output to a file and not to a pipe: system_server holds the output open while the launch
    # waits, so a launch stuck on a dialog (a Google sign-in) blocked a pipe for good, timeout or not
    m0=$(mem)
    [ -n "$TM" ] && echo 1 > /sys/module/tm/parameters/phase
    am start -W -n $comp > $out/am.txt 2>&1 &
    k=0; while kill -0 $! 2>/dev/null && [ $k -lt 300 ]; do sleep 0.1; k=$((k + 1)); done
    if kill -0 $! 2>/dev/null; then
      # what hung: the window in front, the threads that sleep in the kernel, the logs. It can name accounts
      # and files of the phone, so it stays out of the repository
      { date; dumpsys window | grep -E "mCurrentFocus|mFocusedApp"; dumpsys activity activities | grep -E "ResumedActivity|topResumed" | head -5
        ps -A -T -o PID,TID,S,WCHAN,CMD,NAME | awk '$3=="D" || /youtube|apps.maps/' | head -150
        for p in $(pidof $a); do echo "pid $p"; cat /proc/$p/stack /proc/$p/status; done
        dmesg | grep -vi audit | tail -80; logcat -d -t 1500 -v time ActivityTaskManager:V ActivityManager:V WindowManager:V AndroidRuntime:E '*:S'; } > $out/hang-$r-$a.txt 2>&1
      kill -9 $!; echo "$r $a hung" >> $out/limit.txt; input keyevent 4; sleep 1; input keyevent 3; sleep 1
    fi
    [ -n "$TM" ] && echo 0 > /sys/module/tm/parameters/phase
    res=$(cat $out/am.txt)
    v1=$(awk '$1=="pswpin" || $1=="pgmajfault" {printf "%s ", $2}' /proc/vmstat)
    [ -n "$np" ] && kill -USR1 $np
    st=$(echo "$res" | grep LaunchState | cut -d' ' -f2); tt=$(echo "$res" | grep TotalTime | cut -d' ' -f2)
    echo "$r $a ${st:-NONE} ${tt:--1} $(echo $v0 $v1 | awk '{print $3-$1, $4-$2}')" >> $out/launches.txt
    echo "$r $a $m0 $(mem)" >> $out/mem.txt
    if [ $a = com.android.chrome ] && [ $r = 1 ]; then
      for u in https://en.wikipedia.org/wiki/Linux_kernel https://www.bbc.com/news https://github.com/torvalds/linux https://www.theverge.com; do
        am start -a android.intent.action.VIEW -d $u com.android.chrome > /dev/null 2>&1; sleep 4
      done
    fi
    sleep 3
    input swipe 540 1700 540 600 300; sleep 1; input swipe 540 1700 540 600 300; sleep 1
    if [ -n "$np" ]; then kill -USR1 $np 2>/dev/null; wait $np; echo "STATE $r $a ${st:-NONE}" >> $out/nbr.txt; fi
    input keyevent 3; sleep 1
  done
  snap round$r; mark round$r
  # still the limit of setup.sh? If not, it is the next round that is spoiled
  dumpsys activity settings | grep -q CUR_MAX_CACHED_PROCESSES=200 || echo "$((r + 1)) - limit reset" >> $out/limit.txt
  [ -n "$TM" ] && cat /proc/tm > $out/tm-$r.txt
  r=$((r + 1))
done
[ -e /sys/module/cap/parameters/on ] && echo 0 > /sys/module/cap/parameters/on
kill $lc; grep "Kill" $out/lmkd-all.txt > $out/lmkd.txt; rm $out/lmkd-all.txt
logcat -b events -d | grep -cE "am_kill|am_proc_died" > $out/kills.txt
logcat -b events -d | grep -E "am_kill" > $out/am_kill.txt
snap end
[ -n "$POWER" ] && { kill $pw; echo 0 > $B/input_suspend; }
# the same app versions in every run, or the launch times compare different apps; after the run, so
# that 25 dumpsys calls do not come right before the first launch
for a in $APPS; do echo "$a $(dumpsys package $a | grep -m1 versionName | cut -d= -f2)"; done > $out/versions.txt
echo "done"
