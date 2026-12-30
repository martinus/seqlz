#!/system/bin/sh
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# detach.sh <script> <argument>...: the script with its output in bench.log, bench.done once it has ended
sh "$@" > bench.log 2>&1 < /dev/null
touch bench.done
