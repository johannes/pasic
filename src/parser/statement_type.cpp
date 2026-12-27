#include "statement_type.hpp"

namespace pasic::parser {

StatementRegistry& StatementRegistry::instance() {
    static StatementRegistry inst;
    return inst;
}

void StatementRegistry::register_type(const StatementType& type) {
    types_.push_back(type);
}

} // namespace pasic::parser