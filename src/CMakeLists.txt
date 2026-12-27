# PHP-independent front end: lexer, parser, AST (DESIGN.md section 3.1).
add_library(pasic_frontend STATIC
    common/diagnostic.cpp
    lexer/lexer.cpp
    ast/ast_print.cpp
    parser/parser.cpp
    parser/statement_registry.cpp
    parser/core_statements.cpp
)
target_include_directories(pasic_frontend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(pasic main.cpp)
target_link_libraries(pasic PRIVATE pasic_frontend)
