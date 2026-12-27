# Golden-file tests. Each case file in tests/<suite>/ is run through the
# suite's runner, and its combined stdout/stderr plus exit code is compared
# with <name>.expected:
#   lexer/*.bas   pasic --tokens
#   parser/*.bas  pasic --ast
#   ir/*.bas      pasic --ir
#   zend/*.bas, zend/*.php   php with the pasic extension (if PHP was found)
#
# To regenerate expected files after an intended change, run ctest with
# PASIC_UPDATE_GOLDEN=1 in the environment (`make update-golden`).

set(PASIC_GOLDEN_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/run_golden.cmake)

# runner: command and arguments, separated by '|'
function(pasic_golden_suite suite runner)
    file(GLOB cases CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.bas
                                      ${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.php)
    foreach(case ${cases})
        get_filename_component(name ${case} NAME_WE)
        get_filename_component(file ${case} NAME)
        # *.inc.bas files are only included by other cases.
        if(file MATCHES "\\.inc\\.")
            continue()
        endif()
        add_test(NAME ${suite}/${name}
            COMMAND ${CMAKE_COMMAND}
                "-DRUNNER=${runner}"
                -DCASE=${name}
                -DFILE=${file}
                -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/${suite}
                -P ${PASIC_GOLDEN_SCRIPT})
    endforeach()
endfunction()

pasic_golden_suite(lexer "$<TARGET_FILE:pasic>|--tokens")
pasic_golden_suite(parser "$<TARGET_FILE:pasic>|--ast")
pasic_golden_suite(ir "$<TARGET_FILE:pasic>|--ir")

if(PASIC_HAVE_PHP)
    find_program(PHP_EXECUTABLE NAMES php8.4 php REQUIRED)
    pasic_golden_suite(zend "${PHP_EXECUTABLE}|-n|-d|extension=${PASIC_PHP_EXTENSION}")
endif()

add_executable(registry_test unit/registry_test.cpp)
target_link_libraries(registry_test PRIVATE pasic_frontend)
add_test(NAME unit/registry COMMAND registry_test)
