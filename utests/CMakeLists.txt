cmake_minimum_required(VERSION 3.14)
project(akk0rdsdk_utests)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_PROGRESS   TRUE
  GIT_TAG        04ee1b4f2aefdffb0135d7cf2a2c519fe50dabe4
)
# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()

add_executable(
  akk0rdsdk_utests
  ../framework/configmanager.cpp
  src/test.cpp
)

target_link_libraries(
  akk0rdsdk_utests
  GTest::gtest_main
)

include_directories(
  ../framework
  ../libraries/SDL/SDL/include # заголовки SDL3 для touchtracker.h (без библиотеки: Sync в тестах не вызывается)
  src
)

target_compile_options(akk0rdsdk_utests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-funsigned-char>)  # как в приложениях на SDK

# Санитайзеры (задача sanitizers в .github/workflows/actions.yml): код framework/ и тесты под ASan (с поиском
# утечек) и UBSan; любая находка роняет тест. Только clang и gcc; gtest - без них (не наш код):
#   cmake -S utests -B build-asan -DCMAKE_CXX_COMPILER=clang++ -DAKKORD_SANITIZE=ON
option(AKKORD_SANITIZE "ASan + UBSan for the tests and the framework/ code they run" OFF)
if(AKKORD_SANITIZE)
  set(AKKORD_SANITIZERS -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  target_compile_options(akk0rdsdk_utests PRIVATE ${AKKORD_SANITIZERS} -g)
  target_link_options(akk0rdsdk_utests PRIVATE ${AKKORD_SANITIZERS})
endif()

include(GoogleTest)
gtest_discover_tests(akk0rdsdk_utests)
