// AST -> IR lowering, including semantic analysis (DESIGN.md roadmap items
// 9-12): name resolution and scopes, DEFtype and suffix typing, records,
// arrays, procedures, QuickBASIC conversion rules, and the checks that go
// with them.
//
// Statements are lowered through a registry keyed by AST node type, so
// modules that add statement types also add their lowering. Anything
// without a lowering is reported as "not supported by the compiler yet"
// rather than silently miscompiled.
//
// Capabilities (DESIGN.md section 3.3): features tied to a host, such as the
// console (CLS, LOCATE, INKEY$, ...), are accepted only when the options say
// the target provides them.

module;
export module pasic.ir:lower;

import std;

export import pasic.ast;
export import pasic.common;
import :ir;

export namespace pasic::ir {

// A PHP constant's value as the compiler sees it.
struct PhpConstantValue {
    std::variant<std::int64_t, double, std::string> value;
};

struct LowerOptions {
    // Console capability: screen, cursor, colors, keyboard, printer, and
    // the emulated DOS memory model. Provided by the PHP CLI host.
    bool console = false;
    // Graphics capability (designs/GRAPHICS.md): SCREEN modes, drawing,
    // IPRINT. The Zend host offers it when the gd extension is loaded.
    bool graphics = false;
    // PHP constants whose value is fixed for the PHP build (`CONST X =
    // \PHP_INT_MAX`): folded at compile time. nullopt: looked up at run time.
    std::function<std::optional<PhpConstantValue>(std::string_view name)> php_constant = {};
};

// The runtime's conversion kind for a PHP value (RuntimeFn::FromPhp, ...).
std::int64_t php_kind(Type t);

// The declared type of a variable, array element, record field, or
// parameter.
struct TypeInfo {
    Type type = Type::Double;  // Integer, Double, String, or Record
    int record = -1;           // index into record types, for Record
    std::int64_t length = 0;   // fixed-length string (STRING * n)
    // Size in files (GET/PUT, LEN): 0 is the natural size (INTEGER 2 bytes,
    // DOUBLE 8); 4 for LONG (&) and SINGLE (!, and untyped variables). The
    // values themselves are always native integers or doubles.
    int bytes = 0;

    // The storage size does not make types different.
    bool operator==(const TypeInfo& o) const { return type == o.type && record == o.record && length == o.length; }
};

struct RecordField {
    std::string name;  // upper case, for lookups
    std::string php;   // as written, '.' as '_': the PHP property and the path key
    TypeInfo type;
};

// A TYPE. Zend makes it a PHP class (designs/RECORDCLASSES.md).
struct RecordType {
    std::string name;    // as written
    std::string php;     // PHP class: "pasic\\" + name, '.' as '_'
    std::vector<RecordField> fields;
    std::string spec;    // value layout for RecordNew: "php=i,php=d,php=s20,php=(nested spec)"
    std::string layout;  // class layout for RecordClass: "php:i2,php:d8,php:s20,php:@Nested"
    SourceLocation loc;
};

// A storage location with its declared type.
struct LValue {
    Place place;
    TypeInfo type;
};

class Lowerer {
public:
    using StatementFn = std::function<Result<void>(Lowerer&, const ast::Statement&)>;

    explicit Lowerer(LowerOptions options = {});

    void register_statement(std::type_index type, StatementFn fn);
    std::expected<Module, std::vector<Diagnostic>> lower(const ast::Program& program);

    // ---- API for statement lowerings ---------------------------------------

    const LowerOptions& options() const { return options_; }
    Result<void> require_console(SourceLocation loc, std::string_view what) const;
    Result<void> require_graphics(SourceLocation loc, std::string_view what) const;
    // CLS, COLOR, SCREEN: the console or the graphics capability.
    Result<void> require_screen(SourceLocation loc, std::string_view what) const;

    Result<void> statements(const ast::StmtList& body);
    Result<Value> expression(const ast::Expression& e);
    // Evaluates `e` and converts it to `t` (Integer, Double, or String).
    Result<Value> expression_as(const ast::Expression& e, Type t);
    Result<LValue> lvalue(const ast::Expression& e);
    Value load(const LValue& lv, SourceLocation loc);
    Result<void> store(const LValue& lv, Value v, SourceLocation loc);
    // Converts `v` to `target` following QuickBASIC assignment rules.
    Result<Value> convert(Value v, Type target, SourceLocation loc);
    Result<Value> to_integer(Value v, SourceLocation loc);
    Result<void> branch_if(const ast::Expression& cond, bool when_true, std::uint32_t label);
    // Comparison of two values of compatible types; result Bool.
    Result<Value> comparison(ast::BinaryOp op, Value a, Value b, SourceLocation loc);

    // A copy of `v` in a hidden variable, so it can be used several times.
    Value keep(Value v, std::string_view purpose);
    Value hidden_variable(Type type, std::string_view purpose);
    std::uint32_t label_ref(std::string_view name, SourceLocation loc);
    Result<void> define_label(std::string_view name, SourceLocation loc);

    std::uint32_t new_label() { return fn_.label_count++; }
    void place(std::uint32_t label);
    Value new_temp(Type type) { return Value::temp(fn_.temp_count++, type); }
    void emit(Instr in);
    void jump(std::uint32_t label);
    // Emits `result = op a, b` into a new temp of type `type`.
    Value emit_op(Op op, Type type, Value a, Value b, SourceLocation loc);
    Value emit_call(RuntimeFn fn, Type type, std::vector<Value> args, SourceLocation loc);
    void emit_call_void(RuntimeFn fn, std::vector<Value> args, SourceLocation loc);
    void emit_call_args(RuntimeFn fn, std::vector<Arg> args, SourceLocation loc);
    Value emit_call_ref(RuntimeFn fn, Type type, std::vector<Arg> args, SourceLocation loc);

    enum class LoopKind { For, Do };
    // `iterator`: the variable of a FOREACH over a PHP value, released on
    // every jump out of the loop.
    void push_loop(LoopKind kind, std::uint32_t exit_label, std::optional<std::uint32_t> iterator = {}) {
        loops_.push_back({kind, exit_label, iterator});
    }
    void pop_loop() { loops_.pop_back(); }
    // Exit label of the innermost loop of `kind`, or nullopt.
    std::optional<std::uint32_t> loop_exit(LoopKind kind) const;
    // EXIT FOR / EXIT DO: releases the iterators of the loops left.
    Result<void> exit_loop(LoopKind kind, SourceLocation loc);
    // GOTO label; ON GOTO / ON GOSUB / GOSUB targets are recorded with
    // note_jump. Jumps out of FOREACH loops release their iterators; jumps
    // into them are errors (finish_function).
    void goto_label(const ast::LabelRef& target, SourceLocation loc);
    void note_jump(std::size_t instr, std::optional<std::size_t> case_index, std::uint32_t label, bool gosub,
                   SourceLocation loc);

    bool is_constant(std::string_view name) const;
    Result<void> define_constant(std::string_view name, lexer::Suffix suffix, Value value, SourceLocation loc);
    // CONST name = \PHP_NAME (DESIGN.md section 6.2).
    Result<void> define_php_constant(std::string_view name, lexer::Suffix suffix, const ast::PhpNameExpr& php,
                                     SourceLocation loc);
    // \NAME(args): a PHP function call; the result is converted to the
    // type its suffix names. Without `want_result`, a statement.
    Result<Value> php_call(const ast::PhpNameExpr& call, bool want_result);
    Result<std::vector<Arg>> php_args(const ast::ExprList& list, std::size_t from);
    Result<Value> php_object_call(bool is_new, const ast::ExprList& list, lexer::Suffix suffix, bool want_result,
                                  SourceLocation loc);
    Result<void> foreach(const ast::ForEachStmt& s);
    // PHP arrays (designs/PHPARRAYS.md, lower_arrays.cpp). ITEM<suffix>(...),
    // HASITEM%(...), ARRAY@(...), MAP@(...), TOARRAY@(a()) are functions
    // only with parentheses, and only where no array of that name exists.
    bool is_php_array_function(const ast::NameExpr& n) const;
    std::optional<Result<Value>> php_array_function(const ast::NameExpr& n);
    Result<void> item_assign(const ast::NameExpr& item, const ast::Expression& value, SourceLocation loc);
    Result<void> php_array_statement(const ast::CommandStmt& s);  // APPEND, REMOVE, FROMARRAY
    // Graphics (designs/GRAPHICS.md, lower_graphics.cpp).
    Result<void> graphics_statement(const ast::GraphicsStmt& s);
    Result<void> graphics_point(const ast::GraphicsPoint& pt, std::vector<Value>& args);
    std::optional<Result<Value>> graphics_function(const ast::NameExpr& n);  // POINT, PMAP, IMAGE@

    // ---- procedures, scopes, declarations ----------------------------------

    enum class Mode { Main, Procedure, Handler };
    Mode mode() const { return mode_; }
    Function& function() { return fn_; }
    bool traps_errors() const { return fn_.traps_errors; }
    // Re-emits the current statement's StmtMark (loop conditions are
    // evaluated again after the body ran other statements).
    void remark();

    Result<void> call_procedure(std::string_view name, const ast::ExprList& args, SourceLocation loc);
    Result<void> exit_procedure(bool function, SourceLocation loc);
    Result<void> declare(const ast::DimStmt& s);
    Result<void> declare_shared(const ast::ScopeStmt& s);
    Result<void> gosub(const ast::LabelRef& target, SourceLocation loc);
    void gosub_return(SourceLocation loc);
    Result<void> on_error(const ast::OnErrorStmt& s);
    Result<void> resume(const ast::ResumeStmt& s);
    Result<void> end_program(SourceLocation loc);
    Result<std::int64_t> data_index(const ast::LabelRef& label) const;
    std::string_view source_name(const ast::Expression& e) const;
    // A file number argument as integer; `#` already consumed by the parser.
    Result<Value> channel(const ast::Expression& e);

    // ---- binary layout (GET/PUT with a variable, LEN) ----------------------

    // Bytes a value of `t` takes in a file; nullopt for variable-length
    // strings (their current length).
    std::optional<std::int64_t> byte_size(const TypeInfo& t) const;
    // Type of `e` if it names a variable, array element, or record field;
    // emits no code.
    std::optional<TypeInfo> variable_type(const ast::Expression& e) const;
    // The lvalue with its subscripts in hidden variables, so it can be read
    // and written several times.
    LValue stable(LValue lv);
    Result<Value> storage_size(const LValue& lv, SourceLocation loc);
    // MKI$/MKL$/MKS$/MKD$ image of a variable or record, and back.
    Result<Value> encode_bytes(const LValue& lv, SourceLocation loc);
    Result<void> decode_bytes(const LValue& lv, Value data, std::int64_t offset, SourceLocation loc);
    Result<void> erase(const ast::Expression& e);

    // OPTION TYPES QB (DESIGN.md section 5.3): is the current file using
    // QuickBASIC's sizes; the width (ir::Value::width) of a declared type;
    // a value checked into a width (error 6 / a compile error for
    // constants), SINGLEs rounded.
    Result<Value> qb_literal(const ast::NumberLiteral& n);
    Result<Value> qb_arithmetic(ast::BinaryOp op, Value a, Value b, SourceLocation loc);
    Result<Value> arithmetic(ast::BinaryOp op, Value a, Value b, SourceLocation loc);
    bool qb_types() const { return qb_files_.contains(current_loc_.file); }
    static std::uint8_t width_of(const TypeInfo& t);
    Result<Value> narrow(Value v, std::uint8_t width, SourceLocation loc);
    // CLEAR: module level only. Calls a block at the end of the function
    // that resets every variable of the module code (emit_clear_block).
    Result<void> clear(SourceLocation loc);
    Result<LValue> whole_array(const ast::Expression& e);

private:
    struct LabelInfo {
        std::uint32_t id;
        bool defined = false;
        SourceLocation first_ref;
        std::string spelling;  // as first written, for diagnostics
    };
    struct Loop {
        LoopKind kind;
        std::uint32_t exit;
        std::optional<std::uint32_t> iterator;
    };
    struct PendingJump {
        std::size_t instr;                     // index in fn_.code: Jump, Switch, or Gosub
        std::optional<std::size_t> case_index; // Switch case
        std::uint32_t label;
        bool gosub;
        std::vector<std::uint32_t> iterators;  // FOREACH iterators active at the jump
        SourceLocation loc;
    };
    std::vector<std::uint32_t> active_iterators() const;
    void release_iterators(std::size_t from_loop);
    Result<void> resolve_jumps();
    struct ParamInfo {
        TypeInfo type;
        bool is_array = false;
    };
    struct ProcInfo {
        std::uint32_t index;
        bool is_function;
        std::string name;  // as written in the definition
        TypeInfo result;
        std::vector<ParamInfo> params;
        const ast::ProcedureStmt* def;
    };
    struct ArrayInfo {
        TypeInfo element;
        int dims = -1;  // -1: unknown (parameter or dynamic)
        bool dynamic = false;  // REDIM or non-constant bounds: ERASE frees it
    };

    // Pre-pass over the whole program: DEFtype, OPTION BASE, TYPEs,
    // procedure signatures, DIM SHARED, DATA, ON ERROR use.
    Result<void> collect(const ast::StmtList& body, bool module_level);
    Result<TypeInfo> type_ref(const ast::TypeRef& ref);
    Result<TypeInfo> type_of(std::string_view name, lexer::Suffix suffix, SourceLocation loc) const;
    std::string record_spec(const RecordType& r) const;

    void begin_function(Function::Kind kind, std::string name, Mode mode);
    Function finish_function();
    Result<void> lower_procedure(const ProcInfo& proc);
    Result<void> lower_handler(const ast::Program& program);
    void report(Diagnostic d);

    std::string scalar_key(std::string_view name, const TypeInfo& t) const;
    std::string array_key(std::string_view name, const TypeInfo& t) const;
    Value variable_by_key(const std::string& key, Type type, Type element = Type::Integer);
    Result<LValue> scalar_variable(std::string_view name, lexer::Suffix suffix, SourceLocation loc);
    Result<LValue> array_element(const ast::NameExpr& n);
    Result<LValue> array_variable(std::string_view name, lexer::Suffix suffix, SourceLocation loc, int dims);
    std::optional<ArrayInfo> find_array(const std::string& key) const;
    Result<Value> default_value(const TypeInfo& t, SourceLocation loc);
    Result<Value> call_user(const ProcInfo& proc, const ast::ExprList& args, SourceLocation loc, bool want_result);
    const ProcInfo* find_procedure(std::string_view name) const;

    Result<Value> name_expression(const ast::NameExpr& n);
    std::optional<Result<Value>> intrinsic(const ast::NameExpr& n);
    bool is_intrinsic(const ast::NameExpr& n) const;
    Result<Value> varptr(const ast::NameExpr& n, bool segment);
    Result<Value> item_key(const ast::Expression& e);
    Result<Value> item_value(const ast::Expression& e, lexer::Suffix suffix);
    Result<Value> item_container(const ast::Expression& e, std::string_view what);
    Result<Place> item_place(const ast::Expression& e, std::string_view what);
    Result<std::vector<Arg>> item_keys(const ast::ExprList& list, std::size_t from, std::string_view what,
                                       SourceLocation loc);
    Result<Value> binary(const ast::BinaryExpr& e);
    Result<Value> unary(const ast::UnaryExpr& e);

    LowerOptions options_;
    std::unordered_map<std::type_index, StatementFn> lowerings_;

    // Module-wide information.
    // DEFtype letters, per source file (each LOADed .bas has its own).
    struct DefTypes {
        std::array<Type, 26> type;
        std::array<int, 26> bytes;  // TypeInfo::bytes
    };
    std::vector<DefTypes> deftypes_;
    DefTypes& deftypes(std::uint32_t file);
    const DefTypes& deftypes(std::uint32_t file) const;
    // CONST aliases of PHP constants not known at compile time: looked up
    // at run time on each use.
    struct PhpConstant {
        std::string name;  // without the leading backslash
        Type type;
    };
    std::map<std::string, PhpConstant, std::less<>> php_constants_;
    std::map<std::string, PhpConstant, std::less<>> module_php_constants_;
    int option_base_ = 0;
    std::vector<RecordType> records_;
    std::map<std::string, int, std::less<>> record_index_;
    std::map<std::string, ProcInfo, std::less<>> procedures_;
    std::vector<const ProcInfo*> procedure_order_;
    std::map<std::string, ArrayInfo, std::less<>> shared_arrays_;   // DIM SHARED arrays by key
    std::map<std::string, ArrayInfo, std::less<>> module_arrays_;   // all module-level arrays
    const std::map<std::string, std::uint32_t, std::less<>>* main_labels_ = nullptr;
    Function* main_fn_ = nullptr;
    std::map<std::string, TypeInfo, std::less<>> shared_scalars_;   // DIM SHARED scalars by key
    std::map<std::string, TypeInfo, std::less<>> module_declared_;  // DIM x AS type (module level), by UPPER(x)
    std::map<std::string, Value, std::less<>> module_constants_;
    std::map<std::string, std::uint32_t, std::less<>> handler_entries_;  // label -> entry number
    std::vector<std::pair<std::string, SourceLocation>> handler_entry_refs_;
    std::map<std::string, std::int64_t, std::less<>> data_labels_;      // label -> DATA index
    std::string data_;
    std::int64_t data_count_ = 0;
    bool uses_on_error_ = false;
    bool uses_tron_ = false;
    std::set<std::uint32_t> qb_files_;  // files with OPTION TYPES QB
    bool def_fn_ = false;  // lowering a DEF FN: its variables are the module's
    // ON LOCAL ERROR / ON ERROR RESUME NEXT inside procedures (by UPPER name).
    std::set<std::string, std::less<>> local_error_procs_;
    // The current procedure's local error handler (fn_.local_trap).
    struct LocalTrap {
        std::uint32_t entry_var;     // .local_entry: 0 off, -1 RESUME NEXT, k handler label k
        std::uint32_t trapping_var;  // .trapping: -1 inside the handler
        std::uint32_t stmt_var;      // .resume_stmt: the failing statement
        std::map<std::string, std::pair<std::int64_t, ast::LabelRef>, std::less<>> handlers;  // UPPER label
    };
    std::optional<LocalTrap> local_;
    void emit_local_trap();  // TRON anywhere: every statement reports its line
    std::optional<std::uint32_t> clear_label_;  // this function's CLEAR block
    void emit_clear_block();
    std::vector<Diagnostic> diagnostics_;
    std::set<std::pair<std::uint64_t, std::string>> reported_;

    // Current function.
    Mode mode_ = Mode::Main;
    const ProcInfo* proc_ = nullptr;
    Function fn_;
    std::vector<Instr> prologue_;
    bool in_prologue_ = false;
    // STATIC variables: their prologue code runs only on the first call.
    std::vector<Instr> static_prologue_;
    bool to_static_prologue_ = false;
    bool static_procedure_ = false;                     // SUB ... STATIC
    std::set<std::string, std::less<>> local_static_;  // STATIC statement
    std::map<std::string, std::uint32_t, std::less<>> var_index_;
    std::map<std::string, ArrayInfo, std::less<>> arrays_;
    std::map<std::string, TypeInfo, std::less<>> declared_;  // DIM x AS type in this function
    std::map<std::string, std::int64_t, std::less<>> fixed_length_;  // scalar key -> STRING * n
    std::set<std::string, std::less<>> local_shared_;  // SHARED statement in a procedure
    std::map<std::string, Value, std::less<>> constants_;  // procedure-level CONST
    std::map<std::string, LabelInfo, std::less<>> labels_;
    std::vector<Loop> loops_;
    std::vector<PendingJump> pending_jumps_;
    std::map<std::uint32_t, std::vector<std::uint32_t>> label_iterators_;  // label id -> iterators at the label
    std::uint32_t end_label_ = 0;
    std::optional<std::uint32_t> current_stmt_;
    SourceLocation current_loc_;
};

// The PASIC type a suffix denotes, or an error for unsupported suffixes.
Result<Type> type_of_suffix(lexer::Suffix suffix, SourceLocation loc);

}  // namespace pasic::ir
