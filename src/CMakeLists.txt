# PHP-independent front end, IR, and runtime library (DESIGN.md section 3.1).
add_library(pasic_frontend STATIC
    common/diagnostic.cpp
    lexer/lexer.cpp
    ast/ast_print.cpp
    parser/parser.cpp
    parser/statement_registry.cpp
    parser/core_statements.cpp
    ir/ir_print.cpp
    ir/lower.cpp
    ir/lower_intrinsics.cpp
    ir/lower_statements.cpp
    ir/pipeline.cpp
    runtime/runtime.cpp
    runtime/files.cpp
    runtime/console.cpp
    runtime/terminal.cpp
    runtime/sound.cpp
)
target_include_directories(pasic_frontend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Linked into the PHP extension, a shared object.
set_target_properties(pasic_frontend PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Audio device output (miniaudio). miniaudio loads the platform's audio
# libraries at runtime, so only threads and dlopen are linked.
find_package(Threads REQUIRED)
add_library(pasic_audio STATIC
    runtime/audio_device.cpp
    runtime/miniaudio_impl.cpp
)
target_include_directories(pasic_audio PRIVATE ${PROJECT_SOURCE_DIR}/third_party/miniaudio)
target_link_libraries(pasic_audio PUBLIC pasic_frontend Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(pasic_audio PUBLIC m)
endif()
set_target_properties(pasic_audio PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_source_files_properties(runtime/miniaudio_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")

add_executable(pasic main.cpp)
target_link_libraries(pasic PRIVATE pasic_frontend)

# PHP extension with the Zend backend (DESIGN.md sections 3.4, 3.5).
find_program(PHP_CONFIG NAMES php-config8.4 php-config)
if(PHP_CONFIG)
    execute_process(COMMAND ${PHP_CONFIG} --includes OUTPUT_VARIABLE PHP_INCLUDES OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND ${PHP_CONFIG} --version OUTPUT_VARIABLE PHP_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
    separate_arguments(PHP_INCLUDES)
    message(STATUS "PHP ${PHP_VERSION} found: building the pasic extension")

    add_library(pasic_php MODULE
        zend/php_pasic.cpp
        zend/zend_backend.cpp
    )
    target_compile_options(pasic_php PRIVATE ${PHP_INCLUDES}
        # PHP headers are C; silence warnings that only apply to C++ users.
        -Wno-pedantic -Wno-unused-parameter -Wno-missing-field-initializers
        -Wno-c99-designator -Wno-deprecated-enum-enum-conversion)
    target_compile_definitions(pasic_php PRIVATE COMPILE_DL_PASIC HAVE_CONFIG_H)
    target_link_libraries(pasic_php PRIVATE pasic_frontend pasic_audio)
    set_target_properties(pasic_php PROPERTIES PREFIX "" OUTPUT_NAME pasic)
    set(PASIC_PHP_EXTENSION $<TARGET_FILE:pasic_php> PARENT_SCOPE)
    set(PASIC_HAVE_PHP ON PARENT_SCOPE)
else()
    message(STATUS "php-config not found: skipping the pasic extension")
endif()
