cmake_minimum_required(VERSION 3.20)
project(Breakout LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$" AND
   NOT CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    add_compile_options(-Wall -Wextra -pedantic-errors)
endif()

set(BREAKOUT_CORE_SOURCES
    src/core/core.c
    src/vm/vm.c
)

add_library(breakout_core STATIC ${BREAKOUT_CORE_SOURCES})
target_include_directories(breakout_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

if(UNIX)
    add_executable(breakout platform/unix/main.c)
    target_link_libraries(breakout PRIVATE breakout_core)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(test_vm tests/test_vm.c)
    target_link_libraries(test_vm PRIVATE breakout_core)
    add_test(NAME test_vm COMMAND test_vm)
endif()

option(BREAKOUT_ENABLE_FUZZER "Собрать фаззер LibFuzzer с AddressSanitizer" OFF)
if(BREAKOUT_ENABLE_FUZZER)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "^(Clang|AppleClang)$" OR
       CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        message(FATAL_ERROR "Для фаззера выберите Clang с драйвером clang и доступными LibFuzzer и AddressSanitizer.")
    endif()

    include(CMakePushCheckState)
    include(CheckCSourceCompiles)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer,address")
    set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=fuzzer,address")
    check_c_source_compiles([=[
        #include <stddef.h>
        #include <stdint.h>
        int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
        {
            (void)data;
            (void)size;
            return 0;
        }
    ]=] BREAKOUT_HAS_FUZZER_RUNTIME)
    cmake_pop_check_state()
    if(NOT BREAKOUT_HAS_FUZZER_RUNTIME)
        message(FATAL_ERROR "Clang не смог собрать программу с -fsanitize=fuzzer,address. Проверьте поддержку флагов и наличие библиотек compiler-rt для целевой платформы.")
    endif()

    # Компилируем саму ВМ с санитайзером и счётчиками покрытия.
    add_executable(fuzz_vm tests/fuzz_vm.c ${BREAKOUT_CORE_SOURCES})
    target_include_directories(fuzz_vm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(fuzz_vm PRIVATE -fsanitize=fuzzer,address -fno-omit-frame-pointer)
    target_link_options(fuzz_vm PRIVATE -fsanitize=fuzzer,address)

    if(BUILD_TESTING)
        add_test(NAME fuzz_vm_smoke COMMAND fuzz_vm -runs=256 -seed=1977 -max_len=4098)
    endif()
endif()
