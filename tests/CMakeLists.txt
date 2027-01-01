# Golden-file tests. Each case file in tests/<suite>/ is run through the
# suite's runner, and its combined stdout/stderr plus exit code is compared
# with <name>.expected:
#   lexer/*.bas   pasic --tokens
#   parser/*.bas  pasic --ast
#   ir/*.bas      pasic --ir
#   zend/*.bas, zend/*.php   php with the pasic extension (if PHP was found)
#   plain_php/*.bas  php without the extension: the PHP guard header stops
#                   PHP and the BASIC source is not printed
#   examples/*.bas  php with the pasic extension and the system's ini files
#                   (PDO SQLite), if pdo_sqlite is available
#   graphics/*.bas  php with the gd and pasic extensions (designs/GRAPHICS.md)
#   interp/<case>   zend/*.bas again, run by the IR interpreter (pasic --run)
#                   and compared with the same expected output: both
#                   backends must behave alike. Cases that need PHP or the
#                   console are excluded.
#
# To regenerate expected files after an intended change, run ctest with
# PASIC_UPDATE_GOLDEN=1 in the environment (`make update-golden`).

set(PASIC_GOLDEN_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/run_golden.cmake)

# runner: command and arguments, separated by '|'
# Options: DIR <directory of the cases> (default: the suite name),
# BAS_ONLY (skip *.php cases), EXCLUDE <case names>.
function(pasic_golden_suite suite runner)
    cmake_parse_arguments(PARSE_ARGV 2 opt "BAS_ONLY" "DIR" "EXCLUDE")
    if(NOT opt_DIR)
        set(opt_DIR ${suite})
    endif()
    set(patterns ${CMAKE_CURRENT_SOURCE_DIR}/${opt_DIR}/*.bas)
    if(NOT opt_BAS_ONLY)
        list(APPEND patterns ${CMAKE_CURRENT_SOURCE_DIR}/${opt_DIR}/*.php)
    endif()
    file(GLOB cases CONFIGURE_DEPENDS ${patterns})
    foreach(case ${cases})
        get_filename_component(name ${case} NAME_WE)
        get_filename_component(file ${case} NAME)
        # *.inc.bas files are only included by other cases.
        if(file MATCHES "\\.inc\\." OR name IN_LIST opt_EXCLUDE)
            continue()
        endif()
        add_test(NAME ${suite}/${name}
            COMMAND ${CMAKE_COMMAND}
                "-DRUNNER=${runner}"
                -DCASE=${name}
                -DFILE=${file}
                -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/${opt_DIR}
                -P ${PASIC_GOLDEN_SCRIPT})
    endforeach()
endfunction()

pasic_golden_suite(lexer "$<TARGET_FILE:pasic>|--tokens")
pasic_golden_suite(parser "$<TARGET_FILE:pasic>|--ast")
pasic_golden_suite(ir "$<TARGET_FILE:pasic>|--ir")
# Cross-backend: PHP's error messages, php:// streams, PHP interop, and the
# console make these Zend-only.
pasic_golden_suite(interp "$<TARGET_FILE:pasic>|--run" DIR zend BAS_ONLY
    EXCLUDE compile_error runtime_error on_error files interop console play foreach_php foreach_native objects record_objects php_arrays print_php write_using_php
            graphics_without_gd)
# The graphics suite in the interpreter, which draws into memory; GD images
# need PHP.
pasic_golden_suite(interp_graphics "$<TARGET_FILE:pasic>|--run" DIR graphics BAS_ONLY EXCLUDE image)

if(PASIC_HAVE_PHP)
    find_program(PHP_EXECUTABLE NAMES php8.4 php REQUIRED)
    pasic_golden_suite(zend "${PHP_EXECUTABLE}|-n|-d|extension=${PASIC_PHP_EXTENSION}")
    pasic_golden_suite(plain_php "${PHP_EXECUTABLE}|-n" BAS_ONLY)
    pasic_golden_suite(graphics "${PHP_EXECUTABLE}|-n|-d|extension=gd|-d|extension=${PASIC_PHP_EXTENSION}")
    # The website example's guard header, without PASIC: the message only.
    add_test(NAME plain_php/website COMMAND ${PHP_EXECUTABLE} -n ${PROJECT_SOURCE_DIR}/examples/website/app.bas)
    set_tests_properties(plain_php/website PROPERTIES
        PASS_REGULAR_EXPRESSION "^This program requires PASIC"
        FAIL_REGULAR_EXPRESSION "DEFINT|PRINT")
    # examples/: skipped unless PHP has PDO's SQLite driver (DEPENDENCIES.md).
    execute_process(COMMAND ${PHP_EXECUTABLE} -m OUTPUT_VARIABLE php_modules ERROR_QUIET)
    if(php_modules MATCHES "pdo_sqlite")
        pasic_golden_suite(examples "${PHP_EXECUTABLE}|-d|extension=${PASIC_PHP_EXTENSION}" DIR ../examples)
    else()
        message(STATUS "pdo_sqlite not found: examples/ tests skipped")
    endif()
endif()

add_executable(registry_test unit/registry_test.cpp)
target_link_libraries(registry_test PRIVATE pasic_frontend)
add_test(NAME unit/registry COMMAND registry_test)

# QBasic's MONEY.BAS end to end (console capability). The program is not in
# the repository: tests/money/fetch.sh downloads it; without it the test is
# skipped.
if(PASIC_HAVE_PHP)
    add_test(NAME money/MONEY.BAS
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/money/money_test.sh ${PHP_EXECUTABLE} ${PASIC_PHP_EXTENSION})
    set_tests_properties(money/MONEY.BAS PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
endif()

add_executable(sound_test unit/sound_test.cpp)
target_link_libraries(sound_test PRIVATE pasic_frontend)
add_test(NAME unit/sound COMMAND sound_test)

# Vendored third-party code matches the SBOM (DEPENDENCIES.md).
add_test(NAME deps/sbom COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_sbom.cmake)

# QBasic's NIBBLES.BAS end to end (console capability, PLAY, STATIC). Not in
# the repository: tests/nibbles/fetch.sh downloads it; without it the test is
# skipped.
if(PASIC_HAVE_PHP)
    add_test(NAME nibbles/NIBBLES.BAS
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/nibbles/nibbles_test.sh ${PHP_EXECUTABLE} ${PASIC_PHP_EXTENSION})
    set_tests_properties(nibbles/NIBBLES.BAS PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
endif()
