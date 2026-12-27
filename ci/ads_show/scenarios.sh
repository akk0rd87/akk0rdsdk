# shellcheck shell=bash
# Общее для android/run.sh и ios/run.sh: прогоняет сценарии (scenario.h) по очереди.
# Вызывающий скрипт определяет run_scenario <имя> <файл лога>: запускает приложение и ждёт строку «ADS RESULT».
# Ошибка SDK не повторяется. Проверить нечего (NOAD, см. scenario.h) - ещё две попытки: это сбой не кода.

# ход сценария одной строкой: %0A в сообщении GitHub - перевод строки
story() {
    grep -oE 'ADS .*' "$1" | tail -n 25 | tr -d '\r' | awk '{printf "%%0A%s", $0}'
}

run_scenarios() {
    local failed=0 name attempt result log
    for name in admob yandex broken; do
        for attempt in 1 2 3; do
            log="$LOGS/$name-$attempt.log"
            echo "::group::$name, attempt $attempt"
            run_scenario "$name" "$log"
            grep -oE 'ADS .*' "$log" || true
            echo "::endgroup::"
            result=$(grep -oE 'ADS RESULT .*' "$log" | head -n 1 || true)
            case "$result" in
                "ADS RESULT NOAD"*) echo "$name: $result" ;;
                *) break ;;
            esac
        done
        case "$result" in
            "ADS RESULT OK"*) echo "$name: OK" ;;
            "ADS RESULT NOAD"*) echo "::error::$name: nothing to check in 3 attempts, no ads, an ad of an unknown kind or no application on the screen (not a failure of the code): $result$(story "$log")"; failed=1 ;;
            "") echo "::error::$name: the application gave no result (crash?), see $log$(story "$log")"; failed=1 ;;
            *) echo "::error::$name: $result$(story "$log")"; failed=1 ;;
        esac
    done
    return $failed
}
