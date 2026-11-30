#!/bin/bash
# A read-only macOS test. Optional argument: the shared display's EDID text serial for m1ddc.
set -u
export LC_ALL=C
if [[ $(uname -s) != Darwin ]]; then
    echo "Run this probe in Terminal on the Mac connected to the shared monitor." >&2
    exit 1
fi
case ${1:-} in
    -h|--help) echo "Usage: bash probe.command [monitor-serial]"; exit 0 ;;
esac
if (( $# > 1 )); then echo "Usage: bash probe.command [monitor-serial]" >&2; exit 2; fi
serial=${1:-}
reader=$(command -v m1ddc || true)
report=$(mktemp "${TMPDIR:-/tmp}/g9-mac-probe.XXXXXXXX") || exit 1
exec > >(tee "$report") 2>&1
printf 'Mac %s, macOS %s, %s\n' "$(sysctl -n hw.model)" "$(sw_vers -productVersion)" "$(uname -m)"
printf 'Report: %s\n' "$report"
if [[ -n $reader ]]; then
    "$reader" display list all
    if [[ -z $serial && -t 0 ]]; then
        printf 'Enter the shared monitor serial shown above, or Return for display layout only: '
        IFS= read -r serial || serial=
    fi
fi
if [[ -z $reader || -z $serial ]]; then
    printf '%s\n' "Recording macOS display layout only. Input readback requires m1ddc and a selected monitor serial."
fi
printf '%s\n' "Start with the shared display showing the Mac. After the first sample, select the other computer for 15 seconds, then switch back. Recording ends after about a minute."
layout_before=
input_before=
end_time=$((SECONDS + 65))
while (( SECONDS < end_time )); do
    stamp=$(date '+%H:%M:%S')
    if layout=$(system_profiler -detailLevel mini SPDisplaysDataType 2>&1); then
        if [[ $layout != "$layout_before" ]]; then
            printf '\n[%s] macOS display inventory\n%s\n' "$stamp" "$layout"
            layout_before=$layout
        fi
    else
        printf '[%s] Display query failed: %s\n' "$stamp" "$layout"
    fi
    if [[ -n $reader && -n $serial ]]; then
        if input=$("$reader" display "serial=$serial" get input 2>&1); then
            state="input $input"
        else
            state="input unreadable: $input"
        fi
        if [[ $state != "$input_before" ]]; then printf '[%s] %s\n' "$(date '+%H:%M:%S')" "$state"; fi
        input_before=$state
    fi
    sleep 1
done
printf 'Done. Report: %s\n' "$report"
