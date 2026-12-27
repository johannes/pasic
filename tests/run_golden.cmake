# Runs one golden test; see tests/CMakeLists.txt.
string(REPLACE "|" ";" command "${RUNNER}")
# <case>.stdin, if present, is the program's standard input.
set(input_args)
if(EXISTS ${DIR}/${CASE}.stdin)
    set(input_args INPUT_FILE ${DIR}/${CASE}.stdin)
endif()
execute_process(
    COMMAND ${command} ${FILE}
    WORKING_DIRECTORY ${DIR}
    ${input_args}
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    RESULT_VARIABLE code)

set(actual "${out}${err}exit: ${code}\n")
# Paths differ between machines; show them relative to the test directory.
string(REPLACE "${DIR}/" "" actual "${actual}")
set(expected_file ${DIR}/${CASE}.expected)

if("$ENV{PASIC_UPDATE_GOLDEN}")
    file(WRITE ${expected_file} "${actual}")
    message(STATUS "updated ${expected_file}")
    return()
endif()

if(NOT EXISTS ${expected_file})
    message(FATAL_ERROR "missing ${expected_file}; actual output:\n${actual}")
endif()
file(READ ${expected_file} expected)
if(NOT actual STREQUAL expected)
    file(WRITE ${DIR}/${CASE}.actual "${actual}")
    message(FATAL_ERROR "output differs from ${CASE}.expected (written to ${CASE}.actual):\n${actual}")
endif()
