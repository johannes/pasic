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
    ir/pipeline.cpp
    runtime/runtime.cpp
)
target_include_directories(pasic_frontend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Linked into the PHP extension, a shared object.
set_target_properties(pasic_frontend PROPERTIES POSITION_INDEPENDENT_CODE ON)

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
    target_link_libraries(pasic_php PRIVATE pasic_frontend)
    set_target_properties(pasic_php PROPERTIES PREFIX "" OUTPUT_NAME pasic)
    set(PASIC_PHP_EXTENSION $<TARGET_FILE:pasic_php> PARENT_SCOPE)
    set(PASIC_HAVE_PHP ON PARENT_SCOPE)
else()
    message(STATUS "php-config not found: skipping the pasic extension")
endif()
