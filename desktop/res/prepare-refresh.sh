# Some OPlus devices keep the last physical vsync period while the panel is off.
# Run entirely on the phone. Never leave cleanup to a second ADB connection.
[ -n "$(getprop ro.build.version.oplusrom)" ] || exit 0
period=$(dumpsys SurfaceFlinger --latency | head -n 1)
[ "$period" -gt 9000000 ] 2>/dev/null || exit 0
[ "$(settings get global low_power)" = 0 ] || exit 0
user=$(am get-current-user)
case "$user" in ''|*[!0-9]*) exit 0 ;; esac
peak=$(settings --user "$user" get system peak_refresh_rate)
[ "${peak%%.*}" -ge 120 ] 2>/dev/null || exit 0
minimum() { settings --user "$user" get system min_refresh_rate; }
[ "$(minimum)" = null ] || exit 0

# Use a distinct decimal spelling so a concurrent preference change wins.
request=120.0000
restore() {
    if [ "$(minimum)" = "$request" ]; then
        settings --user "$user" delete system min_refresh_rate
    fi
}
trap restore EXIT
trap 'exit 1' HUP INT TERM
settings --user "$user" put system min_refresh_rate "$request" || exit 1
sleep 0.25
restore
# EXIT retries a failed cleanup. The controller only turns off the panel
# after this shell has exited, so the normal refresh policy is back in effect.
