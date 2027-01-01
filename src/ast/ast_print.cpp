// Text dump of the AST, used by `pasic --ast` and the golden tests.

module;
module pasic.ast;

import std;

namespace pasic::ast {

namespace {

std::string expr_str(const Expression* e) {
    std::string out;
    if (e) e->print(out);
    return out;
}

std::string join_exprs(const ExprList& list, std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i) out += sep;
        list[i]->print(out);
    }
    return out;
}

std::string name_str(std::string_view name, Suffix suffix) {
    return std::string(name) + std::string(lexer::suffix_text(suffix));
}

void print_call_like(std::string& out, std::string_view head, bool has_parens, const ExprList& args) {
    if (!has_parens) {
        out += head;
        return;
    }
    out += '(';
    out += head;
    if (args.empty()) out += " ()";
    for (const auto& a : args) {
        out += ' ';
        a->print(out);
    }
    out += ')';
}

std::string type_ref_str(const std::optional<TypeRef>& t) {
    if (!t) return {};
    std::string out = " AS " + to_upper(t->name);
    if (t->string_length) out += std::format(" * {}", t->string_length);
    return out;
}

std::string params_str(const std::vector<Param>& params) {
    std::string out = "(";
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i) out += ", ";
        out += name_str(params[i].name, params[i].suffix);
        if (params[i].is_array) out += "()";
        out += type_ref_str(params[i].as_type);
    }
    return out + ")";
}

std::string var_refs_str(const std::vector<VarRef>& vars) {
    std::string out;
    for (std::size_t i = 0; i < vars.size(); ++i) {
        if (i) out += ", ";
        out += name_str(vars[i].name, vars[i].suffix);
        if (vars[i].is_array) out += "()";
    }
    return out;
}

}  // namespace

std::string_view binary_op_text(BinaryOp op) {
    switch (op) {
        case BinaryOp::Pow: return "^";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::IntDiv: return "\\";
        case BinaryOp::Mod: return "MOD";
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Eq: return "=";
        case BinaryOp::Ne: return "<>";
        case BinaryOp::Lt: return "<";
        case BinaryOp::Le: return "<=";
        case BinaryOp::Gt: return ">";
        case BinaryOp::Ge: return ">=";
        case BinaryOp::And: return "AND";
        case BinaryOp::Or: return "OR";
        case BinaryOp::Xor: return "XOR";
        case BinaryOp::Eqv: return "EQV";
        case BinaryOp::Imp: return "IMP";
    }
    return "?";
}

// ---------------------------------------------------------------- expressions

void NumberLiteral::print(std::string& out) const { out += text; }

void StringLiteral::print(std::string& out) const {
    out += '"';
    out += value;
    out += '"';
}

void NameExpr::print(std::string& out) const {
    print_call_like(out, name_str(name, suffix), has_parens, args);
}

void PhpNameExpr::print(std::string& out) const {
    print_call_like(out, "\\" + name_str(name, suffix), has_parens, args);
}

void MemberExpr::print(std::string& out) const {
    out += "(. ";
    base->print(out);
    out += ' ';
    out += name_str(field, suffix);
    out += ')';
}

void ParenExpr::print(std::string& out) const {
    out += "(paren ";
    inner->print(out);
    out += ')';
}

void UnaryExpr::print(std::string& out) const {
    switch (op) {
        case UnaryOp::Negate: out += "(neg "; break;
        case UnaryOp::Plus: out += "(pos "; break;
        case UnaryOp::Not: out += "(NOT "; break;
    }
    operand->print(out);
    out += ')';
}

void BinaryExpr::print(std::string& out) const {
    out += '(';
    out += binary_op_text(op);
    out += ' ';
    left->print(out);
    out += ' ';
    right->print(out);
    out += ')';
}

// ----------------------------------------------------------------- printer

void Printer::line(std::string_view text) {
    out_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    out_ += text;
    out_ += '\n';
}

void Printer::block(const StmtList& body) {
    ++depth_;
    for (const auto& s : body) s->print(*this);
    --depth_;
}

// ----------------------------------------------------------------- statements

void LabelStmt::print(Printer& p) const { p.line(std::format("LABEL {}", name)); }

void RemStmt::print(Printer& p) const { p.line(std::format("REM \"{}\"", text)); }

void AssignStmt::print(Printer& p) const {
    p.line(std::format("LET {} {}", expr_str(target.get()), expr_str(value.get())));
}

void CallStmt::print(Printer& p) const {
    std::string line = std::format("CALL {}", name);
    if (!args.empty()) line += " " + join_exprs(args, " ");
    p.line(line);
}

void PhpCallStmt::print(Printer& p) const { p.line("PHPCALL " + expr_str(call.get())); }

namespace {
std::string point_str(const GraphicsPoint& pt) {
    return std::format("{}({}, {})", pt.step ? "STEP" : "", expr_str(pt.x.get()), expr_str(pt.y.get()));
}
}  // namespace

void PrintStmt::print(Printer& p) const {
    std::string line = printer ? "LPRINT" : image ? "IPRINT" : "PRINT";
    if (position) line += " " + point_str(*position) + ",";
    if (file) line += " #" + expr_str(file.get()) + ",";
    if (using_format) line += " USING " + expr_str(using_format.get()) + " ;";
    for (const auto& item : items) {
        switch (item.kind) {
            case PrintItem::Kind::Expr: line += " " + expr_str(item.expr.get()); break;
            case PrintItem::Kind::Semicolon: line += " ;"; break;
            case PrintItem::Kind::Comma: line += " ,"; break;
        }
    }
    p.line(line);
}

void WriteStmt::print(Printer& p) const {
    std::string line = "WRITE";
    if (file) line += " #" + expr_str(file.get()) + ",";
    if (!values.empty()) line += " " + join_exprs(values, ", ");
    p.line(line);
}

void InputStmt::print(Printer& p) const {
    std::string line = line_input ? "LINE INPUT" : "INPUT";
    if (file) line += " #" + expr_str(file.get()) + ",";
    if (keep_cursor) line += " [keep-cursor]";
    if (prompt) {
        line += std::format(" PROMPT \"{}\"", *prompt);
        if (!line_input) line += question_mark ? " [?]" : " [no-?]";
    }
    line += " " + join_exprs(targets, ", ");
    p.line(line);
}

void EndStmt::print(Printer& p) const {
    switch (kind) {
        case Kind::End: p.line("END"); break;
        case Kind::Stop: p.line("STOP"); break;
        case Kind::System: p.line("SYSTEM"); break;
    }
}

void IfStmt::print(Printer& p) const {
    for (std::size_t i = 0; i < branches.size(); ++i) {
        std::string head = i == 0 ? "IF " : "ELSEIF ";
        head += expr_str(branches[i].condition.get());
        if (i == 0 && single_line) head += " [single-line]";
        p.line(head);
        p.block(branches[i].body);
    }
    if (else_body) {
        p.line("ELSE");
        p.block(*else_body);
    }
    p.line("END IF");
}

void SelectStmt::print(Printer& p) const {
    p.line("SELECT CASE " + expr_str(selector.get()));
    for (const auto& c : cases) {
        std::string head = "CASE";
        if (c.is_else) {
            head += " ELSE";
        } else {
            for (std::size_t i = 0; i < c.tests.size(); ++i) {
                const auto& t = c.tests[i];
                head += i ? ", " : " ";
                switch (t.kind) {
                    case CaseTest::Kind::Value: head += expr_str(t.first.get()); break;
                    case CaseTest::Kind::Range:
                        head += expr_str(t.first.get()) + " TO " + expr_str(t.last.get());
                        break;
                    case CaseTest::Kind::Is:
                        head += std::format("IS {} {}", binary_op_text(t.relation), expr_str(t.first.get()));
                        break;
                }
            }
        }
        p.line(head);
        p.block(c.body);
    }
    p.line("END SELECT");
}

void ForStmt::print(Printer& p) const {
    std::string head = std::format("FOR {} = {} TO {}", expr_str(counter.get()),
                                   expr_str(start.get()), expr_str(end.get()));
    if (step) head += " STEP " + expr_str(step.get());
    p.line(head);
    p.block(body);
    p.line("NEXT");
}

void ForEachStmt::print(Printer& p) const {
    std::string head = "FOREACH ";
    for (std::size_t i = 0; i < targets.size(); ++i) head += (i ? ", " : "") + expr_str(targets[i].get());
    head += " IN " + expr_str(source.get());
    p.line(head);
    p.block(body);
    p.line("NEXT");
}

void WhileStmt::print(Printer& p) const {
    p.line("WHILE " + expr_str(condition.get()));
    p.block(body);
    p.line("WEND");
}

void DoStmt::print(Printer& p) const {
    std::string cond = expr_str(condition.get());
    p.line(test == Test::PreWhile ? "DO WHILE " + cond : test == Test::PreUntil ? "DO UNTIL " + cond : "DO");
    p.block(body);
    p.line(test == Test::PostWhile ? "LOOP WHILE " + cond : test == Test::PostUntil ? "LOOP UNTIL " + cond : "LOOP");
}

void ExitStmt::print(Printer& p) const {
    switch (kind) {
        case Kind::For: p.line("EXIT FOR"); break;
        case Kind::Do: p.line("EXIT DO"); break;
        case Kind::Sub: p.line("EXIT SUB"); break;
        case Kind::Function: p.line("EXIT FUNCTION"); break;
    }
}

void GotoStmt::print(Printer& p) const {
    p.line(std::format("{} {}", gosub ? "GOSUB" : "GOTO", target.name));
}

void ReturnStmt::print(Printer& p) const { p.line(target ? "RETURN " + std::string(target->name) : std::string("RETURN")); }

void OnGotoStmt::print(Printer& p) const {
    std::string line = std::format("ON {} {}", expr_str(selector.get()), gosub ? "GOSUB" : "GOTO");
    for (std::size_t i = 0; i < targets.size(); ++i) {
        line += i ? ", " : " ";
        line += targets[i].name;
    }
    p.line(line);
}

void DataStmt::print(Printer& p) const {
    std::string line = "DATA";
    for (std::size_t i = 0; i < items.size(); ++i) {
        line += i ? ", " : " ";
        line += items[i].quoted ? std::format("\"{}\"", items[i].text) : std::format("[{}]", items[i].text);
    }
    p.line(line);
}

void ReadStmt::print(Printer& p) const { p.line("READ " + join_exprs(targets, ", ")); }

void RestoreStmt::print(Printer& p) const {
    p.line(target ? std::format("RESTORE {}", target->name) : std::string("RESTORE"));
}

void ConstStmt::print(Printer& p) const {
    std::string line = "CONST";
    for (std::size_t i = 0; i < defs.size(); ++i) {
        line += i ? ", " : " ";
        line += name_str(defs[i].name, defs[i].suffix) + " = " + expr_str(defs[i].value.get());
    }
    p.line(line);
}

void DimStmt::print(Printer& p) const {
    std::string line = redim ? (preserve ? "REDIM PRESERVE" : "REDIM") : "DIM";
    if (shared) line += " SHARED";
    for (std::size_t i = 0; i < vars.size(); ++i) {
        const auto& v = vars[i];
        line += i ? ", " : " ";
        line += name_str(v.name, v.suffix);
        if (v.is_array) {
            line += '(';
            for (std::size_t b = 0; b < v.bounds.size(); ++b) {
                if (b) line += ", ";
                if (v.bounds[b].lower) line += expr_str(v.bounds[b].lower.get()) + " TO ";
                line += expr_str(v.bounds[b].upper.get());
            }
            line += ')';
        }
        line += type_ref_str(v.as_type);
    }
    p.line(line);
}

void ScopeStmt::print(Printer& p) const {
    p.line(std::format("{} {}", kind == Kind::Shared ? "SHARED" : "STATIC", var_refs_str(vars)));
}

void OptionBaseStmt::print(Printer& p) const { p.line(std::format("OPTION BASE {}", base)); }
void OptionTypesStmt::print(Printer& p) const { p.line(qb ? "OPTION TYPES QB" : "OPTION TYPES PHP"); }

void DefTypeStmt::print(Printer& p) const {
    std::string line = to_upper(keyword);
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        line += i ? ", " : " ";
        line += ranges[i].first;
        if (ranges[i].second != ranges[i].first) {
            line += '-';
            line += ranges[i].second;
        }
    }
    p.line(line);
}

void DeclareStmt::print(Printer& p) const {
    p.line(std::format("DECLARE {} {}{}", is_function ? "FUNCTION" : "SUB",
                       name_str(name, suffix), params_str(params)));
}

void ProcedureStmt::print(Printer& p) const {
    std::string_view kind = def_fn ? "DEF" : is_function ? "FUNCTION" : "SUB";
    p.line(std::format("{} {}{}{}", kind, name_str(name, suffix), params_str(params),
                       is_static ? " STATIC" : ""));
    p.block(body);
    p.line(std::format("END {}", kind));
}

void SwapStmt::print(Printer& p) const {
    p.line(std::format("SWAP {}, {}", expr_str(first.get()), expr_str(second.get())));
}

void OnErrorStmt::print(Printer& p) const {
    std::string on = local ? "ON LOCAL ERROR " : "ON ERROR ";
    if (resume_next) {
        p.line(on + "RESUME NEXT");
    } else {
        p.line(on + (handler ? std::format("GOTO {}", handler->name) : std::string("GOTO 0")));
    }
}

void ResumeStmt::print(Printer& p) const {
    switch (kind) {
        case Kind::Retry: p.line("RESUME"); break;
        case Kind::Next: p.line("RESUME NEXT"); break;
        case Kind::Label: p.line(std::format("RESUME {}", target->name)); break;
    }
}

void ErrorStmt::print(Printer& p) const { p.line("ERROR " + expr_str(code.get())); }

void RandomizeStmt::print(Printer& p) const {
    p.line(seed ? "RANDOMIZE " + expr_str(seed.get()) : std::string("RANDOMIZE"));
}

void TypeStmt::print(Printer& p) const {
    p.line(std::format("TYPE {}", name));
    for (const auto& f : fields) {
        std::string t = "  " + std::string(f.name) + type_ref_str(f.type);
        p.line(t);
    }
    p.line("END TYPE");
}

void OpenStmt::print(Printer& p) const {
    static constexpr std::string_view modes[] = {"INPUT", "OUTPUT", "APPEND", "RANDOM", "BINARY"};
    static constexpr std::string_view accesses[] = {"", " ACCESS READ", " ACCESS WRITE", " ACCESS READ WRITE"};
    static constexpr std::string_view locks[] = {"", " SHARED", " LOCK READ", " LOCK WRITE", " LOCK READ WRITE"};
    std::string line = std::format("OPEN {} FOR {}{}{} AS #{}", expr_str(path.get()), modes[static_cast<int>(mode)],
                                   accesses[static_cast<int>(access)], locks[static_cast<int>(lock)],
                                   expr_str(number.get()));
    if (record_length) line += " LEN = " + expr_str(record_length.get());
    p.line(line);
}

void CloseStmt::print(Printer& p) const {
    p.line(numbers.empty() ? std::string("CLOSE") : "CLOSE " + join_exprs(numbers, ", "));
}

void FieldStmt::print(Printer& p) const {
    std::string line = "FIELD #" + expr_str(number.get());
    for (const auto& [width, var] : fields) line += ", " + expr_str(width.get()) + " AS " + expr_str(var.get());
    p.line(line);
}

void RecordIoStmt::print(Printer& p) const {
    std::string line = std::format("{} #{}", put ? "PUT" : "GET", expr_str(number.get()));
    if (record || variable) line += ", " + (record ? expr_str(record.get()) : std::string());
    if (variable) line += ", " + expr_str(variable.get());
    p.line(line);
}

void LsetStmt::print(Printer& p) const {
    p.line(std::format("{} {} {}", right ? "RSET" : "LSET", expr_str(target.get()), expr_str(value.get())));
}

void CommandStmt::print(Printer& p) const {
    std::string line = keyword;
    for (std::size_t i = 0; i < args.size(); ++i) {
        line += i ? ", " : " ";
        line += args[i] ? expr_str(args[i].get()) : "_";
    }
    p.line(line);
}

void GraphicsStmt::print(Printer& p) const {
    std::string line = keyword;
    if (screen) line += " SCREEN";
    if (first) line += " " + point_str(*first);
    if (second) line += (first ? "-" : " -") + point_str(*second);
    bool any = first || second;
    if (keyword == "LINE") {
        // LINE ..., colour, B|BF, style
        auto arg = [&](std::size_t i) { return i < args.size() && args[i] ? expr_str(args[i].get()) : std::string(); };
        std::string tail = ", " + arg(0) + ", " + option + ", " + arg(1);
        while (tail.ends_with(", ")) tail.resize(tail.size() - 2);
        p.line(line + tail);
        return;
    }
    for (const auto& a : args) {
        line += any ? ", " : " ";
        line += a ? expr_str(a.get()) : "_";
        any = true;
    }
    if (array) {
        line += any ? ", " : " ";
        line += expr_str(array.get());
    }
    if (!option.empty()) line += ", " + option;
    p.line(line);
}

void LoadStmt::print(Printer& p) const { p.line(std::format("LOAD \"{}\"", path)); }

}  // namespace pasic::ast
