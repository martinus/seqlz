#!/usr/bin/env bash
# SPDX-License-Identifier: MIT OR GPL-2.0-only
# pages.sh <dir>: fetches the pages of JOB=tabs of run.sh, 24 long articles of the English Wikipedia, text only
# (no images or style sheets). The articles change, so compare codecs with the pages of one fetch.
set -euo pipefail
[[ $# -eq 1 ]] || { sed -n '3,4p' "$0" >&2; exit 2; }
mkdir -p "$1"
n=0
while read -r t; do
    n=$((n + 1))
    curl -sSfL -A "zram-bench/1.0" -o "$(printf '%s/%02d.html' "$1" $n)" "https://en.wikipedia.org/wiki/$t"
    sleep 1
done <<'L'
Linux
Android_(operating_system)
World_War_II
United_States
Austria
Vienna
Europe
Albert_Einstein
Computer
Chess
Bird
Earth
Moon
Wolfgang_Amadeus_Mozart
History_of_science
Mathematics
Physics
Association_football
Olympic_Games
Roman_Empire
Climate_change
Internet
Periodic_table
List_of_sovereign_states
L
