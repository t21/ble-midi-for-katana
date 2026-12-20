cmake_minimum_required(VERSION 3.16)
project(midi_core_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CORE ${CMAKE_CURRENT_LIST_DIR}/../../components/midi_core)

add_executable(midi_core_tests
    test_main.c
    ${CORE}/src/midi_stream.c
    ${CORE}/src/blemidi.c
    ${CORE}/src/roland_sysex.c
    ${CORE}/src/katana_params.c
    ${CORE}/src/katana_patch.c
    ${CORE}/src/status_pattern.c
)
target_include_directories(midi_core_tests PRIVATE ${CORE}/include)
target_compile_options(midi_core_tests PRIVATE -Wall -Wextra -Werror -fsanitize=address,undefined)
target_link_options(midi_core_tests PRIVATE -fsanitize=address,undefined)

enable_testing()
add_test(NAME midi_core_tests COMMAND midi_core_tests)
