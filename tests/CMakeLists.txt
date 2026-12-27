# Golden-file tests. Each tests/<suite>/<name>.bas is run through
#   pasic --<mode> <name>.bas
# and its combined stdout/stderr plus exit code is compared with
# <name>.expected. Suites: lexer (--tokens), parser (--ast).
#
# To regenerate expected files after an intended change, run ctest with
# PASIC_UPDATE_GOLDEN=1 in the environment (`./build.sh --update-golden`).

set(PASIC_GOLDEN_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/run_golden.cmake)

function(pasic_golden_suite suite mode)
    file(GLOB cases CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${suite}/*.bas)
    foreach(case ${cases})
        get_filename_component(name ${case} NAME_WE)
        add_test(NAME ${suite}/${name}
            COMMAND ${CMAKE_COMMAND}
                -DPASIC=$<TARGET_FILE:pasic>
                -DMODE=${mode}
                -DCASE=${name}
                -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/${suite}
                -P ${PASIC_GOLDEN_SCRIPT})
    endforeach()
endfunction()

pasic_golden_suite(lexer --tokens)
pasic_golden_suite(parser --ast)

add_executable(registry_test unit/registry_test.cpp)
target_link_libraries(registry_test PRIVATE pasic_frontend)
add_test(NAME unit/registry COMMAND registry_test)
