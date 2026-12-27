add_executable(pasic
    main.cpp
    parser/parser.cpp
    parser/statement_type.cpp
    parser/expression_parser.cpp
)

target_include_directories(pasic PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/parser
    ${CMAKE_CURRENT_SOURCE_DIR}/ast
)