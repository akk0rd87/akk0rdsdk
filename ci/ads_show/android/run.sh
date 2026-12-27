#!/usr/bin/env bash
# Показы рекламы на запущенном эмуляторе или устройстве Android (ci/ads_show/scenario.h).
#
#   gradlew -p ci/proj.android app:assembleGooglePlayDebug -PadsShow=x86_64
#   ci/ads_show/android/run.sh <apk> <каталог логов>
#
# Несколько устройств - выбрать переменной ANDROID_SERIAL (её читает adb)
set -euo pipefail

APK=$1
LOGS=$2
PACKAGE=org.popapp.citest
mkdir -p "$LOGS"
# shellcheck source=ci/ads_show/scenarios.sh
. "$(dirname "$0")/../scenarios.sh"

adb install -r -t "$APK"

run_scenario() {
    adb shell am force-stop $PACKAGE
    adb logcat -c || true
    adb logcat -v time > "$2" &
    local logcat=$! i
    adb shell am start -n $PACKAGE/.AdsShowActivity --es scenario "$1"
    for ((i = 0; i < 200; i++)); do # сценарий заканчивает себя сам за 150 секунд
        grep -q 'ADS RESULT' "$2" && break
        if [ $i -gt 5 ] && ! adb shell pidof $PACKAGE > /dev/null; then # процесса нет, а результата не было
            sleep 1
            break
        fi
        sleep 1
    done
    adb exec-out screencap -p > "${2%.log}.png" || true
    adb shell am force-stop $PACKAGE
    kill $logcat
    wait $logcat 2> /dev/null || true
    grep -A 12 -E 'FATAL EXCEPTION|Fatal signal' "$2" || true
    # Система пересоздала активность (меняются настройки экрана нового эмулятора), а SDL при этом завершает процесс сам,
    # без падения: сценарий надо повторить
    if ! grep -q 'ADS RESULT' "$2" && grep -q 'System.exit called, status: 0' "$2"; then
        echo "ADS RESULT NOAD the system has closed the activity" >> "$2"
    fi
}

run_scenarios
