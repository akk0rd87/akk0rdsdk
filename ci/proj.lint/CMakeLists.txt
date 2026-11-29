cmake_minimum_required(VERSION 3.16)

# Статический анализ C++ SDK на Linux (ci/lint.sh, задача lint в .github/workflows/actions.yml): база компиляции
# (compile_commands.json) для общего кода framework/, который собирается на Linux (для clang-tidy и cppcheck собирать не
# нужно, только настроить: cmake -S ci/proj.lint -B build-lint), и сборка его же для предупреждений компилятора
# Проверяется только framework/; SDL и остальное из libraries/ - лишь заголовки для компиляции.
# Платформенный код Android проверяет ci/lint.sh --android по базе компиляции NDK (ci/proj.android), iOS / macOS /
# Windows здесь не компилируются.
project(akk0rdsdk_lint CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(SDK "${CMAKE_CURRENT_LIST_DIR}/../..")
get_filename_component(SDK "${SDK}" ABSOLUTE)

add_library(akk0rdsdk_lint OBJECT
    ${SDK}/framework/adrandomizer.cpp
    ${SDK}/framework/atlasmanager.cpp
    ${SDK}/framework/basewrapper.cpp
    ${SDK}/framework/billing.cpp
    ${SDK}/framework/configmanager.cpp
    ${SDK}/framework/videodriver.cpp
    ${SDK}/framework/core/platformwrapper/linux/linux_wrapper.cpp
    ${SDK}/framework/ads/admob/windows/admobfactory.cpp
    ${SDK}/framework/ads/yandex/windows/yandexadsfactory.cpp
    ${SDK}/framework/ads/vk/windows/vkadsfactory.cpp
    ${SDK}/framework/gdpr/windows/gdpr_consentpolicymanager_windows.cpp
)
target_compile_features(akk0rdsdk_lint PRIVATE cxx_std_17)
# SDK требует беззнаковый char. Предупреждения - все, кроме неиспользуемых параметров: заглушки платформ (реклама,
# сервисы на ПК) принимают параметры интерфейса и ничего с ними не делают. Сборка этого проекта (ci/lint.sh --warnings)
# проверяет предупреждения в framework/ на gcc и clang; заголовки из libraries/ отсекает фильтр.
target_compile_options(akk0rdsdk_lint PRIVATE -funsigned-char -Wall -Wextra -Wno-unused-parameter)
target_include_directories(akk0rdsdk_lint PRIVATE ${SDK}/framework)
target_include_directories(akk0rdsdk_lint SYSTEM PRIVATE ${SDK}/libraries/SDL/SDL/include ${SDK}/libraries)
