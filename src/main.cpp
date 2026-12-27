#include <iostream>
#include <fstream>
#include <string>
#include "parser/parser.hpp"
#include "parser/builtin_statements.cpp"
#include "parser/statement_type.hpp"
#include "ast/ast.hpp"

int main(int argc, char* argv[]) {
    pasic::parser::register_builtin_statements();
    pasic::parser::Parser parser;

    std::string buffer;
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::cerr << "Error: Could not open file: " << argv[1] << std::endl;
            return 1;
        }
        buffer.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    } else {
        std::cerr << "Please provide a .bas file as an argument for full-program parsing.\n";
        return 1;
    }

    // Pass buffer as string_view to parser; parser splits lines internally, zero-copy.
    std::string_view buf_view(buffer);
    auto stmts = parser.parse_program(buf_view);

    // Recursively print statement tree, showing blocks.
    std::function<void(const pasic::ast::Statement*, int)> print_tree;
    print_tree = [&](const pasic::ast::Statement* stmt, int depth) {
        for (int d = 0; d < depth; ++d) std::cout << "  ";
        bool is_block = false;
        for (const auto& type : pasic::parser::StatementRegistry::instance().types()) {
            type.debug_print(stmt);
        }
        // Recursively print block statements, if any
        if (auto* for_s = dynamic_cast<const pasic::ast::ForStatement*>(stmt)) {
            for (const auto& s : for_s->body) {
                print_tree(s.get(), depth + 1);
            }
        }
    };
    for (const auto& stmt : stmts) {
        print_tree(stmt.get(), 0);
    }

    return 0;
}
