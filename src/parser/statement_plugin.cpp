#include "statement_plugin.hpp"

namespace pasic::parser {

StatementPluginRegistry& StatementPluginRegistry::instance() {
    static StatementPluginRegistry inst;
    return inst;
}

void StatementPluginRegistry::register_plugin(const StatementPlugin& plugin) {
    plugins_.push_back(plugin);
}

} // namespace pasic::parser