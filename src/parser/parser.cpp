#include "statement_type.hpp"
#include "parser.hpp"
#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace pasic::parser {

// -- omitted: unchanged parse_line and line flattening code --

std::vector<std::unique_ptr<pasic::ast::Statement>> nest_for_blocks(std::vector<std::unique_ptr<pasic::ast::Statement>>& stmts) {
    using namespace pasic::ast;
    std::vector<std::unique_ptr<Statement>> out;
    size_t n = stmts.size();
    for (size_t i = 0; i < n;) {
        // FOR block: look ahead for matching NEXT
        if (auto* fs = dynamic_cast<ForStatement*>(stmts[i].get())) {
            size_t j = i + 1, depth = 1;
            // Gather the FOR body until matching NEXT (with optional var match)
            std::vector<std::unique_ptr<Statement>> body;
            for (; j < n; ++j) {
                auto* nested_for = dynamic_cast<ForStatement*>(stmts[j].get());
                auto* next = dynamic_cast<NextStatement*>(stmts[j].get());
                if (nested_for)
                    ++depth;
                else if (next && --depth == 0 && (next->counter.name.empty() || next->counter.name == fs->counter.name)) {
                    ++j;
                    break;
                }
                body.push_back(std::move(stmts[j]));
            }
            fs->body = nest_for_blocks(body); // recursively nest blocks
            out.push_back(std::move(stmts[i]));
            i = j;
        } else {
            out.push_back(std::move(stmts[i]));
            ++i;
        }
    }
    return out;
}

std::vector<std::unique_ptr<pasic::ast::Statement>> Parser::parse_program(std::string_view buffer) {
    // 1. Flatten continuations with '_'
    std::vector<std::string_view> logical_lines;
    size_t start = 0, i = 0;
    while (i < buffer.size()) {
        size_t end = i;
        while (end < buffer.size() && buffer[end] != '\n' && buffer[end] != '\r') ++end;
        std::string_view raw = buffer.substr(start, end - start);
        bool continuation = false;
        size_t n = raw.find_last_not_of(" \t");
        if (n != std::string_view::npos && n + 1 == raw.size() - 1 && raw[n] == '_' && raw[n + 1] == ' ') {
            continuation = true;
        } else if (n != std::string_view::npos && raw[n] == '_') {
            continuation = true;
        }
        if (continuation) {
            size_t next_start = end + 1;
            while (next_start < buffer.size() && (buffer[next_start] == '\n' || buffer[next_start] == '\r')) ++next_start;
            size_t next_end = next_start;
            while (next_end < buffer.size() && buffer[next_end] != '\n' && buffer[next_end] != '\r') ++next_end;
            if (next_start < buffer.size()) {
                std::string_view joined = buffer.substr(start, next_end - start);
                logical_lines.push_back(joined);
                i = next_end;
                start = next_end + 1;
                continue;
            }
        }
        logical_lines.push_back(raw);
        i = end;
        while (i < buffer.size() && (buffer[i] == '\n' || buffer[i] == '\r')) ++i;
        start = i;
    }

    std::vector<std::unique_ptr<pasic::ast::Statement>> flat_list;
    auto& reg = pasic::parser::StatementRegistry::instance();
    for (const auto& logical_line : logical_lines) {
        std::string_view line = logical_line;
        {
            size_t nonws = line.find_first_not_of(" \t");
            if (nonws == std::string_view::npos) line = {};
            else line = line.substr(nonws);
        }
        std::string_view label;
        size_t colon_pos = line.find(':');
        if (colon_pos != std::string_view::npos &&
            colon_pos > 0 &&
            line.substr(0, colon_pos).find_first_of(" \t") == std::string_view::npos)
        {
            label = line.substr(0, colon_pos);
            line = line.substr(colon_pos + 1);
            {
                size_t nonws = line.find_first_not_of(" \t");
                if (nonws == std::string_view::npos) line = {};
                else line = line.substr(nonws);
            }
        }
        size_t rem_pos = std::string_view::npos;
        {
            size_t search_pos = 0;
            while (search_pos + 3 <= line.size()) {
                if ((search_pos == 0 || std::isspace((unsigned char)line[search_pos - 1]) || line[search_pos - 1] == ':') &&
                    std::equal(line.begin() + search_pos, line.begin() + search_pos + 3, "REM",
                               [](char a, char b) { return std::toupper((unsigned char)a) == b; }))
                {
                    rem_pos = search_pos;
                    break;
                }
                ++search_pos;
            }
        }
        std::string_view nonrem = (rem_pos == std::string_view::npos) ? line : line.substr(0, rem_pos);

        size_t pos = 0;
        bool is_first = true;
        while (pos < nonrem.size()) {
            size_t next_colon = nonrem.find(':', pos);
            std::string_view chunk = (next_colon == std::string_view::npos)
                ? nonrem.substr(pos)
                : nonrem.substr(pos, next_colon - pos);
            {
                size_t nonws = chunk.find_first_not_of(" \t");
                if (nonws == std::string_view::npos) chunk = {};
                else chunk = chunk.substr(nonws);
            }
            if (!chunk.empty()) {
                bool matched = false;
                for (const auto& type : reg.types()) {
                    auto parsed = type.parse({chunk});
                    if (parsed.stmt) {
                        if (is_first && !label.empty()) {
                            parsed.stmt->label = label;
                            label = {};
                        }
                        flat_list.push_back(std::move(parsed.stmt));
                        matched = true;
                        break;
                    }
                }
            }
            if (next_colon == std::string_view::npos) break;
            pos = next_colon + 1;
            is_first = false;
        }
    }
    return nest_for_blocks(flat_list);
}

} // namespace pasic::parser