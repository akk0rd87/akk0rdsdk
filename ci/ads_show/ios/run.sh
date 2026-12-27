#!/usr/bin/env bash
# Показы рекламы на симуляторе iOS (ci/ads_show/scenario.h). Симулятор запускает сам.
#
#   ci/ads_show/ios/run.sh <CiAdsShow.app> <udid симулятора> <каталог логов>
set -euo pipefail

APP=$1
UDID=$2
LOGS=$3
BUNDLE=org.akkord.citest.adsshow
mkdir -p "$LOGS"
# shellcheck source=ci/ads_show/scenarios.sh
. "$(dirname "$0")/../scenarios.sh"

xcrun simctl bootstatus "$UDID" -b > /dev/null
# Только что загруженный симулятор ещё минуты занят своими делами, и события рекламы опаздывают на десятки секунд
for ((i = 0; i < 36; i++)); do
    sysctl -n vm.loadavg | awk -v cpus="$(sysctl -n hw.ncpu)" '{ exit !($2 + 0 < cpus * 2) }' && break
    sleep 5
done
echo "waited $((i * 5)) s for the simulator, load $(sysctl -n vm.loadavg)"
xcrun simctl install "$UDID" "$APP"

run_scenario() {
    xcrun simctl launch --console-pty --terminate-running-process "$UDID" $BUNDLE "$1" > "$2" 2>&1 &
    local launch=$! i
    for ((i = 0; i < 180; i++)); do # первый запуск на только что загруженном симуляторе бывает долгим
        grep -q 'ADS ' "$2" && break
        kill -0 $launch 2> /dev/null || break
        sleep 1
    done
    echo "started in $i s"
    if ! grep -q 'ADS ' "$2" && kill -0 $launch 2> /dev/null; then
        echo "ADS RESULT NOAD the application did not start in $i s" >> "$2"
    fi
    for ((i = 0; i < 270; i++)); do # сценарий заканчивает себя сам за 220 секунд
        grep -q 'ADS RESULT' "$2" && break
        kill -0 $launch 2> /dev/null || break
        sleep 1
    done
    xcrun simctl io "$UDID" screenshot "${2%.log}.png" > /dev/null 2>&1 || true
    xcrun simctl terminate "$UDID" $BUNDLE > /dev/null 2>&1 || true
    kill $launch 2> /dev/null || true
    wait $launch 2> /dev/null || true
}

run_scenarios
