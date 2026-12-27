#!/usr/bin/env bash
# Ставит и запускает эмулятор Android без окна и ждёт загрузки. Образ - с сервисами Google: без них AdMob работает
# иначе, чем на телефонах. Нужны ANDROID_HOME, JDK и аппаратное ускорение (на Linux - доступ к /dev/kvm).
#
#   ci/ads_show/android/emulator.sh <файл лога эмулятора>
set -euo pipefail

LOG=$1
IMAGE="system-images;android-34;google_apis;x86_64"
TOOLS="$ANDROID_HOME/cmdline-tools/latest/bin"
export PATH="$ANDROID_HOME/platform-tools:$PATH"

# С ней avdmanager кладёт эмулятор в $XDG_CONFIG_HOME/.android, а сам эмулятор ищет его в ~/.android (так на GitHub)
unset XDG_CONFIG_HOME

(yes || true) | "$TOOLS/sdkmanager" --licenses > /dev/null || true
"$TOOLS/sdkmanager" emulator platform-tools "$IMAGE" > /dev/null
echo no | "$TOOLS/avdmanager" create avd --force --name ads_show --package "$IMAGE" --device pixel_5 > /dev/null

nohup "$ANDROID_HOME/emulator/emulator" -avd ads_show -port 5580 -no-window -no-audio -no-snapshot -no-boot-anim \
    -gpu swiftshader_indirect -memory 3072 > "$LOG" 2>&1 < /dev/null &
emulator=$!

export ANDROID_SERIAL=emulator-5580
for ((i = 0; i < 150; i++)); do
    if [ "$(adb shell getprop sys.boot_completed 2> /dev/null | tr -d '\r')" = 1 ]; then
        adb shell settings put global window_animation_scale 0
        adb shell settings put secure immersive_mode_confirmations confirmed
        adb shell am wait-for-broadcast-idle > /dev/null # первая загрузка ещё донастраивает систему
        sleep 15
        echo "$ANDROID_SERIAL booted in $((i * 2)) s"
        exit 0
    fi
    kill -0 $emulator 2> /dev/null || break
    sleep 2
done
echo "::error::the emulator did not boot: $(grep -E 'FATAL|ERROR|PANIC|Unknown AVD' "$LOG" | head -n 1)"
tail -n 30 "$LOG"
exit 1
