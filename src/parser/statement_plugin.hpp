#pragma once
#include <string_view>
#include <memory>
#include <vector>
#include <functional>
#include "../ast/ast.hpp"

// Interface and registry for statement plugins.
// Each statement plugin provides:
//   - Parser logic (parse a buffer starting at a line)
//   - Debug print logic for its AST nodes
//   - (Optional) Interpreter/PHP emitter registration (implemented separately)
// Plugins may be statically or dynamically registered.

namespace pasic::parser {

// The context may be expanded in future: line number, tokens, etc.
struct ParseContext {
    std::string_view line;
    // Optionally more fields: line number, buffer, tokens
};

// Functor for parsing: returns AST node if recognized, or nullptr otherwise
using ParseFunc = std::function<std::unique_ptr<pasic::ast::Statement>(const ParseContext&)>;

// Functor for debug printing: non-owning pointer to Statement
using DebugPrintFunc = std::function<void(const pasic::ast::Statement*)>;

// Registration struct for each statement type/plugin
struct StatementPlugin {
    std::string name;          // "PRINT", "GOTO", ...
    ParseFunc parse;
    DebugPrintFunc debug_print;
    // Interpreter and PHP emitter hooks (nullptr in test builds)
    // std::function<...> interpreter;
    // std::function<...> zend_emitter;
};

// Singleton registry for plugins
class StatementPluginRegistry {
public:
    static StatementPluginRegistry& instance();
    void register_plugin(const StatementPlugin& plugin);
    const std::vector<StatementPlugin>& plugins() const { return plugins_; }
private:
    std::vector<StatementPlugin> plugins_;
};

} // namespace pasic::parser