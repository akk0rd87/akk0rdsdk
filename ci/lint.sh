#!/usr/bin/env bash
# Статический анализ C++ SDK: только framework/ (SDL и остальное из libraries/ не проверяется). Любое замечание роняет.
#
# Общий код (то, что собирается на Linux) - clang-tidy (framework/.clang-tidy) и cppcheck по базе компиляции
# ci/proj.lint:
#   cmake -S ci/proj.lint -B build-lint
#   ci/lint.sh build-lint                      (CLANG_TIDY=... / CPPCHECK=... - другие программы)
# Android-код (JNI, обёртка платформы, реклама, GDPR) - clang-tidy из NDK по базе компиляции CI-проекта
# ci/proj.android (Gradle пишет её в ci/proj.android/app/.cxx/<тип>/<хэш>/<abi>/; собирать не нужно, достаточно
# настройки CMake - задача configureCMake<Вариант>[<abi>]):
#   ci/lint.sh --android ci/proj.android/app/.cxx/.../arm64-v8a  (clang-tidy - того же NDK, рядом с его clang++)
# Только clang-tidy: cppcheck флагов NDK не понимает. Код iOS, macOS и Windows здесь не компилируется.
# Предупреждения компилятора в framework/ (-Wall -Wextra, ci/proj.lint) - сборка этого проекта, по разу на gcc и clang:
#   cmake -S ci/proj.lint -B build-gcc -DCMAKE_CXX_COMPILER=g++ && ci/lint.sh --warnings build-gcc
#
# Замечание, которое не ошибка: NOLINT(проверка): причина / cppcheck-suppress на строке, с причиной; проверку
# целиком - только в framework/.clang-tidy, тоже с причиной.
set -euo pipefail
android=false
warnings=false
case "${1:-}" in
    --android) android=true; shift ;;
    --warnings) warnings=true; shift ;;
esac
build=${1:?usage: ci/lint.sh [--android | --warnings] BUILD_DIR (with compile_commands.json)}
root=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$build" && pwd)

if $warnings; then
    # Сборка заново (clean-first): иначе собранные раньше файлы молчат. Ошибка сборки - тоже провал
    echo "compiler warnings in framework/ ($(grep -m1 -o 'CMAKE_CXX_COMPILER:[A-Z]*=.*' "$build/CMakeCache.txt" | sed 's/.*=//')):"
    status=0
    cmake --build "$build" --clean-first -- -k 0 >"$build/warnings.txt" 2>&1 || { cat "$build/warnings.txt"; status=1; }
    python3 "$root/ci/lint_filter.py" "$root" <"$build/warnings.txt" || status=1
    [ $status -eq 0 ] && echo "warnings: none"
    exit $status
fi
db="$build/compile_commands.json"
[ -f "$db" ] || { echo "no $db" >&2; exit 2; }
tidy=${CLANG_TIDY:-clang-tidy}
if $android && [ -z "${CLANG_TIDY:-}" ]; then
    # clang-tidy того NDK, которым настроена сборка: рядом с его clang++ из базы компиляции (он знает флаги NDK)
    # Компилятор первой записи базы ("arguments" - список, "command" - строка). Python, а не grep | head: при
    # pipefail head, закрыв канал раньше grep, ронял скрипт («grep: write error: Broken pipe», код 2 в CI)
    cxx=$(python3 -c 'import json, shlex, sys
e = json.load(open(sys.argv[1]))[0]
print((e.get("arguments") or shlex.split(e["command"], posix=False))[0].strip(chr(34)).replace(chr(92), "/"))' "$db")
    tidy="$(dirname "$cxx")/clang-tidy"
    [ -x "$tidy" ] || [ -x "$tidy.exe" ] || { echo "no clang-tidy next to $cxx: set CLANG_TIDY" >&2; exit 2; }
fi
cppcheck=${CPPCHECK:-cppcheck}
jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)

# Файлы framework/ из базы компиляции (пути как их записала сборка: / или \)
mapfile -t files < <(grep -o '"file": *"[^"]*"' "$db" | sed 's/^"file": *"//; s/"$//; s#\\\\#/#g' |
    grep -E '/framework/.*\.cpp$' | sort -u)
[ ${#files[@]} -gt 0 ] || { echo "no framework/ sources in $db" >&2; exit 2; }

# Оставляет замечания (с их пояснениями ниже) только по файлам framework/: путь приводится к настоящему, так что
# framework/../libraries/... (заголовки библиотек, включённые из framework/) отсекается. Повторы одного места из
# разных единиц компиляции - один раз.
only_framework() {
    python3 "$root/ci/lint_filter.py" "$root"
}

echo "clang-tidy ($("$tidy" --version | grep -o 'version [0-9.]*' | head -1)): ${#files[@]} files of framework/"
status=0
printf '%s\n' "${files[@]}" | xargs -P "$jobs" -n 1 "$tidy" -p "$build" --quiet 2>/dev/null >"$build/clang-tidy.txt" || true
only_framework <"$build/clang-tidy.txt" || status=1

if ! $android; then
    echo "cppcheck ($("$cppcheck" --version)):"
    { "$cppcheck" --project="$db" --enable=warning,performance,portability --inline-suppr --error-exitcode=1 \
        --suppress=missingIncludeSystem --suppress='*:*/libraries/*' -i"$root/libraries" \
        -j "$jobs" --quiet --template='{file}:{line}:{column}: warning: {message} [{id}]' 2>&1 || true; } |
        only_framework || status=1
fi

[ $status -eq 0 ] && echo "lint: clean"
exit $status
