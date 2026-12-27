#pragma once
#include <string_view>
#include <memory>
#include <vector>
#include <functional>
#include "../ast/ast.hpp"

namespace pasic::parser {

// Result of parsing a single statement prefix: AST node + the unparsed remainder
struct ParseResult {
    std::unique_ptr<pasic::ast::Statement> stmt;
    std::string_view rest;
    ParseResult(std::unique_ptr<pasic::ast::Statement> s, std::string_view r)
        : stmt(std::move(s)), rest(r) {}
};

struct ParseContext {
    std::string_view line;
    // Optionally more fields: line number, buffer, tokens
};

using ParseFunc = std::function<ParseResult(const ParseContext&)>;

using DebugPrintFunc = std::function<void(const pasic::ast::Statement*)>;

// Describes a statement supported by the language (core or extension).
struct StatementType {
    std::string name;      // e.g. "PRINT", "GOTO"
    ParseFunc parse;
    DebugPrintFunc debug_print;
    // Interpreter and Zend emitter fields can be added here
};

// Registry—controls which statements are recognized at runtime.
class StatementRegistry {
public:
    static StatementRegistry& instance();
    void register_type(const StatementType& type);
    const std::vector<StatementType>& types() const { return types_; }
private:
    std::vector<StatementType> types_;
};

} // namespace pasic::parser