#!/bin/sh
# Run with sh from any directory. No ADB or Android device required.
set -eu
script=$(dirname "$0")/../res/prepare-refresh.sh
getprop() { echo "${rom-V17}"; }
dumpsys() { echo "${period-16666667}"; }
am() { echo 0; }
settings() {
    if [ "$1" = get ]; then echo "${saver-0}"; return; fi
    [ "$1" = --user ] && [ "$2" = 0 ] && [ "$4" = system ] || exit 2
    case "$3:$5" in
        get:peak_refresh_rate) echo "${peak-120.00001}" ;;
        get:min_refresh_rate) echo "${value-null}" ;;
        put:min_refresh_rate) value=$6; echo "put $6" ;;
        delete:min_refresh_rate) value=null; echo delete ;;
        *) exit 2 ;;
    esac
}
sleep() {
    case "${scenario-normal}" in
        preference) value=90 ;;
        interrupted) exit 0 ;;
    esac
}
check() {
    actual=$( . "$script" )
    [ "$actual" = "$1" ] || { echo "Unexpected writes: $actual" >&2; exit 1; }
}
normal='put 120.0000
delete'
check "$normal"
scenario=interrupted check "$normal"
scenario=preference check 'put 120.0000'
value=60 check ''
value=0 check ''
saver=1 check ''
rom='' check ''
period=8333333 check ''
period=unknown check ''
peak=90 check ''
peak=null check ''
