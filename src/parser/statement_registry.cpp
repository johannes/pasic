module;
module pasic.parser;

import std;

import :registry;

namespace pasic::parser {

namespace {
// Operator words are reserved independently of any statement.
constexpr std::string_view kOperatorWords[] = {"AND", "OR", "XOR", "EQV", "IMP", "NOT", "MOD"};
}  // namespace

StatementRegistry::StatementRegistry() { rebuild_reserved(); }

void StatementRegistry::add(StatementType type) {
    type.keyword = to_upper(type.keyword);
    for (auto& word : type.reserved) word = to_upper(word);
    std::string key = type.keyword;
    types_.insert_or_assign(std::move(key), std::move(type));
    rebuild_reserved();
}

bool StatementRegistry::remove(std::string_view keyword) {
    auto it = types_.find(to_upper(keyword));
    if (it == types_.end()) return false;
    types_.erase(it);
    rebuild_reserved();
    return true;
}

const StatementType* StatementRegistry::find(std::string_view keyword) const {
    auto it = types_.find(to_upper(keyword));
    return it == types_.end() ? nullptr : &it->second;
}

bool StatementRegistry::is_reserved(std::string_view word) const {
    return reserved_.contains(to_upper(word));
}

void StatementRegistry::rebuild_reserved() {
    reserved_.clear();
    for (auto w : kOperatorWords) reserved_.emplace(w);
    for (const auto& [kw, type] : types_) {
        if (!type.soft) reserved_.insert(kw);
        reserved_.insert(type.reserved.begin(), type.reserved.end());
    }
}

}  // namespace pasic::parser
