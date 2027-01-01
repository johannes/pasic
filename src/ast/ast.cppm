// PASIC abstract syntax tree. PHP-independent (DESIGN.md section 3.1).
//
// Names and literals are std::string_views into the source buffer, which must
// outlive the tree. Nodes are open for extension: statement types registered
// by modules can define their own Statement subclasses.

module;
export module pasic.ast;

import std;

export import pasic.common;
export import pasic.lexer;

export namespace pasic::ast {

using lexer::Suffix;

class Printer;

struct Node {
    SourceLocation loc;
    virtual ~Node() = default;
};

// ---------------------------------------------------------------- expressions

struct Expression : Node {
    // Prints the expression as an S-expression on one line.
    virtual void print(std::string& out) const = 0;
};
using ExprPtr = std::unique_ptr<Expression>;
using ExprList = std::vector<ExprPtr>;

struct NumberLiteral : Expression {
    bool is_float = false;
    std::int64_t int_value = 0;
    double float_value = 0.0;
    Suffix suffix = Suffix::None;
    std::string_view text;
    void print(std::string& out) const override;
};

struct StringLiteral : Expression {
    std::string_view value;
    void print(std::string& out) const override;
};

// A name with an optional parenthesized argument list. Whether it denotes a
// variable, array element, whole array (`A()`), constant, intrinsic, or
// FUNCTION call is decided by semantic analysis.
struct NameExpr : Expression {
    std::string_view name;
    Suffix suffix = Suffix::None;
    bool has_parens = false;
    ExprList args;
    void print(std::string& out) const override;
};

// A fully qualified PHP name: `\STRLEN%(x)` or `\PHP_INT_MAX`.
// `name` excludes the leading backslash but keeps inner namespace separators.
struct PhpNameExpr : Expression {
    std::string_view name;
    Suffix suffix = Suffix::None;
    bool has_parens = false;
    ExprList args;
    void print(std::string& out) const override;
};

// Record field access on an array element: `a(1).Title`. (`rec.Title` on a
// plain variable lexes as one dotted name; semantic analysis splits it.)
struct MemberExpr : Expression {
    ExprPtr base;
    std::string_view field;
    Suffix suffix = Suffix::None;
    void print(std::string& out) const override;
};

// Kept as a node because a parenthesized variable argument is passed by
// value rather than by reference (DESIGN.md section 7).
struct ParenExpr : Expression {
    ExprPtr inner;
    void print(std::string& out) const override;
};

enum class UnaryOp { Negate, Plus, Not };

struct UnaryExpr : Expression {
    UnaryOp op;
    ExprPtr operand;
    void print(std::string& out) const override;
};

enum class BinaryOp {
    Pow, Mul, Div, IntDiv, Mod, Add, Sub,
    Eq, Ne, Lt, Le, Gt, Ge,
    And, Or, Xor, Eqv, Imp,
};
std::string_view binary_op_text(BinaryOp op);

struct BinaryExpr : Expression {
    BinaryOp op;
    ExprPtr left;
    ExprPtr right;
    void print(std::string& out) const override;
};

// ----------------------------------------------------------------- statements

struct Statement : Node {
    virtual void print(Printer& p) const = 0;
};
using StmtPtr = std::unique_ptr<Statement>;
using StmtList = std::vector<StmtPtr>;

// Indenting printer for statement trees (CLI `--ast` output and tests).
class Printer {
public:
    void line(std::string_view text);
    void block(const StmtList& body);
    const std::string& str() const { return out_; }

private:
    std::string out_;
    int depth_ = 0;
};

struct Program {
    StmtList body;
    void print(Printer& p) const {
        for (const auto& s : body) s->print(p);
    }
};

// A reference to a jump target: an alphanumeric label or a line number.
struct LabelRef {
    std::string_view name;
    SourceLocation loc;
};

struct LabelStmt : Statement {
    std::string_view name;
    bool is_line_number = false;
    void print(Printer& p) const override;
};

struct RemStmt : Statement {
    std::string_view text;
    void print(Printer& p) const override;
};

struct AssignStmt : Statement {
    ExprPtr target;  // NameExpr (variable, array element, or MID$(...))
    ExprPtr value;
    bool explicit_let = false;
    void print(Printer& p) const override;
};

// SUB call: `CALL Name(args)` or `Name args`.
struct CallStmt : Statement {
    std::string_view name;
    ExprList args;
    bool explicit_call = false;
    void print(Printer& p) const override;
};

// PHP function called as a statement: `\DATABASE_CLOSE(conn@)`.
struct PhpCallStmt : Statement {
    ExprPtr call;  // PhpNameExpr
    void print(Printer& p) const override;
};

// A point in a graphics statement: [STEP](x, y) (designs/GRAPHICS.md).
struct GraphicsPoint {
    bool step = false;
    ExprPtr x;
    ExprPtr y;
};

struct PrintItem {
    enum class Kind { Expr, Semicolon, Comma } kind;
    ExprPtr expr;  // for Kind::Expr
};

struct PrintStmt : Statement {
    ExprPtr file;          // PRINT #n, ... (null for the screen)
    bool printer = false;  // LPRINT
    ExprPtr using_format;  // PRINT USING fmt$; ...
    bool image = false;    // IPRINT: drawn into the graphics screen
    std::optional<GraphicsPoint> position;  // IPRINT [STEP](x, y),
    std::vector<PrintItem> items;
    void print(Printer& p) const override;
};

struct WriteStmt : Statement {
    ExprPtr file;  // WRITE #n, ...
    ExprList values;
    void print(Printer& p) const override;
};

struct InputStmt : Statement {
    ExprPtr file;                      // INPUT #n, ... / LINE INPUT #n, ...
    bool line_input = false;           // LINE INPUT
    bool keep_cursor = false;          // INPUT; (no newline after entry)
    std::optional<std::string_view> prompt;
    bool question_mark = true;         // prompt followed by ';' (INPUT only)
    ExprList targets;
    void print(Printer& p) const override;
};

struct EndStmt : Statement {
    enum class Kind { End, Stop, System } kind = Kind::End;
    void print(Printer& p) const override;
};

struct IfBranch {
    ExprPtr condition;
    StmtList body;
};

struct IfStmt : Statement {
    std::vector<IfBranch> branches;  // IF and ELSEIF arms
    std::optional<StmtList> else_body;
    bool single_line = false;
    void print(Printer& p) const override;
};

struct CaseTest {
    enum class Kind { Value, Range, Is } kind = Kind::Value;
    BinaryOp relation = BinaryOp::Eq;  // for Kind::Is
    ExprPtr first;
    ExprPtr last;  // for Kind::Range
};

struct CaseClause {
    SourceLocation loc;
    std::vector<CaseTest> tests;  // empty for CASE ELSE
    bool is_else = false;
    StmtList body;
};

struct SelectStmt : Statement {
    ExprPtr selector;
    std::vector<CaseClause> cases;
    void print(Printer& p) const override;
};

struct ForStmt : Statement {
    std::unique_ptr<NameExpr> counter;
    ExprPtr start;
    ExprPtr end;
    ExprPtr step;  // may be null
    StmtList body;
    void print(Printer& p) const override;
};

// FOREACH [key, ...,] value IN source ... NEXT; `FOR EACH` is the same.
// The source is an opaque value or a whole array `name()`.
struct ForEachStmt : Statement {
    ExprList targets;  // lvalues: the keys, then the value (last)
    ExprPtr source;
    StmtList body;
    void print(Printer& p) const override;
};

struct WhileStmt : Statement {
    ExprPtr condition;
    StmtList body;
    void print(Printer& p) const override;
};

struct DoStmt : Statement {
    enum class Test { None, PreWhile, PreUntil, PostWhile, PostUntil } test = Test::None;
    ExprPtr condition;
    StmtList body;
    void print(Printer& p) const override;
};

struct ExitStmt : Statement {
    enum class Kind { For, Do, Sub, Function } kind;
    void print(Printer& p) const override;
};

struct GotoStmt : Statement {
    LabelRef target;
    bool gosub = false;
    void print(Printer& p) const override;
};

struct ReturnStmt : Statement {
    std::optional<LabelRef> target;  // RETURN label
    void print(Printer& p) const override;
};

struct OnGotoStmt : Statement {
    ExprPtr selector;
    std::vector<LabelRef> targets;
    bool gosub = false;
    void print(Printer& p) const override;
};

struct DataItem {
    std::string_view text;  // contents, without quotes if quoted
    bool quoted = false;
};

struct DataStmt : Statement {
    std::vector<DataItem> items;
    void print(Printer& p) const override;
};

struct ReadStmt : Statement {
    ExprList targets;
    void print(Printer& p) const override;
};

struct RestoreStmt : Statement {
    std::optional<LabelRef> target;
    void print(Printer& p) const override;
};

struct ConstDef {
    std::string_view name;
    Suffix suffix = Suffix::None;
    ExprPtr value;
};

struct ConstStmt : Statement {
    std::vector<ConstDef> defs;
    void print(Printer& p) const override;
};

// `AS INTEGER`, `AS STRING * 20`, `AS AccountType`.
struct TypeRef {
    std::string_view name;
    std::int64_t string_length = 0;  // for STRING * n
    SourceLocation loc;
};

struct TypeField {
    std::string_view name;
    TypeRef type;
    SourceLocation loc;
};

// TYPE name ... END TYPE
struct TypeStmt : Statement {
    std::string_view name;
    std::vector<TypeField> fields;
    void print(Printer& p) const override;
};

struct DimBound {
    ExprPtr lower;  // may be null (OPTION BASE applies)
    ExprPtr upper;
};

struct DimVar {
    std::string_view name;
    Suffix suffix = Suffix::None;
    bool is_array = false;
    std::vector<DimBound> bounds;
    std::optional<TypeRef> as_type;
};

struct DimStmt : Statement {
    bool redim = false;
    bool preserve = false;  // REDIM PRESERVE
    bool shared = false;
    std::vector<DimVar> vars;
    void print(Printer& p) const override;
};

struct VarRef {
    std::string_view name;
    Suffix suffix = Suffix::None;
    bool is_array = false;  // written `name()`
};

// SHARED a, b() / STATIC a, b() inside a procedure.
struct ScopeStmt : Statement {
    enum class Kind { Shared, Static } kind;
    std::vector<VarRef> vars;
    void print(Printer& p) const override;
};

struct OptionBaseStmt : Statement {
    int base = 0;
    void print(Printer& p) const override;
};

// OPTION TYPES QB | PHP: QuickBASIC's INTEGER, LONG, and SINGLE sizes in
// this file, or PASIC's 64-bit integers and doubles (the default).
struct OptionTypesStmt : Statement {
    bool qb = false;
    void print(Printer& p) const override;
};

struct DefTypeStmt : Statement {
    std::string_view keyword;  // DEFINT, DEFDBL, ...
    std::vector<std::pair<char, char>> ranges;
    void print(Printer& p) const override;
};

struct Param {
    std::string_view name;
    Suffix suffix = Suffix::None;
    bool is_array = false;
    std::optional<TypeRef> as_type;
};

struct DeclareStmt : Statement {
    bool is_function = false;
    std::string_view name;
    Suffix suffix = Suffix::None;
    std::vector<Param> params;
    void print(Printer& p) const override;
};

struct ProcedureStmt : Statement {
    bool is_function = false;
    std::string_view name;
    Suffix suffix = Suffix::None;
    std::vector<Param> params;
    bool is_static = false;
    bool def_fn = false;     // DEF FNname: variables other than the parameters are the module's
    StmtList body;
    SourceLocation end_loc;  // END SUB / END FUNCTION / END DEF
    void print(Printer& p) const override;
};

struct SwapStmt : Statement {
    ExprPtr first;
    ExprPtr second;
    void print(Printer& p) const override;
};

struct OnErrorStmt : Statement {
    std::optional<LabelRef> handler;  // nullopt for ON ERROR GOTO 0 and RESUME NEXT
    bool local = false;               // ON LOCAL ERROR
    bool resume_next = false;         // ON ERROR RESUME NEXT
    void print(Printer& p) const override;
};

struct ResumeStmt : Statement {
    enum class Kind { Retry, Next, Label } kind = Kind::Retry;
    std::optional<LabelRef> target;
    void print(Printer& p) const override;
};

struct ErrorStmt : Statement {
    ExprPtr code;
    void print(Printer& p) const override;
};

struct RandomizeStmt : Statement {
    ExprPtr seed;  // may be null
    void print(Printer& p) const override;
};

struct LoadStmt : Statement {
    std::string_view path;
    void print(Printer& p) const override;
};

// OPEN path FOR mode AS [#]n [LEN = reclen]
struct OpenStmt : Statement {
    enum class Mode { Input, Output, Append, Random, Binary } mode = Mode::Random;
    ExprPtr path;
    ExprPtr number;
    ExprPtr record_length;  // may be null
    enum class Access { Default, Read, Write, ReadWrite } access = Access::Default;
    enum class Lock { Default, Shared, Read, Write, ReadWrite } lock = Lock::Default;
    void print(Printer& p) const override;
};

// CLOSE [[#]n, ...]
struct CloseStmt : Statement {
    ExprList numbers;  // empty: all files
    void print(Printer& p) const override;
};

// FIELD [#]n, width AS var$, ...
struct FieldStmt : Statement {
    ExprPtr number;
    std::vector<std::pair<ExprPtr, ExprPtr>> fields;  // width, string variable
    void print(Printer& p) const override;
};

// GET [#]n [, record] / PUT [#]n [, record]
struct RecordIoStmt : Statement {
    bool put = false;
    ExprPtr number;
    ExprPtr record;    // may be null: next record (RANDOM) or current position (BINARY)
    ExprPtr variable;  // may be null: the FIELD buffer
    void print(Printer& p) const override;
};

// LSET var$ = value / RSET var$ = value
struct LsetStmt : Statement {
    bool right = false;
    ExprPtr target;
    ExprPtr value;
    void print(Printer& p) const override;
};

// Statements that take a list of optional numeric or string arguments and
// map directly to a runtime operation: CLS, LOCATE, COLOR, WIDTH, SCREEN,
// BEEP, VIEW PRINT, POKE, DEF SEG, KILL. Omitted arguments are null.
struct CommandStmt : Statement {
    std::string keyword;  // upper case, e.g. "LOCATE", "VIEW PRINT", "DEF SEG"
    ExprList args;
    void print(Printer& p) const override;
};

// Graphics statements (designs/GRAPHICS.md): PSET, PRESET, LINE, CIRCLE,
// PAINT, DRAW, VIEW, WINDOW, PALETTE, PCOPY, GET and PUT (graphics), and
// SCREEN IMAGE. Omitted arguments are null.
struct GraphicsStmt : Statement {
    std::string keyword;                  // upper case: "PSET", "PALETTE USING", ...
    std::optional<GraphicsPoint> first;   // (x1, y1)
    std::optional<GraphicsPoint> second;  // -(x2, y2)
    bool screen = false;                  // VIEW SCREEN, WINDOW SCREEN
    std::string option;                   // LINE: B or BF; PUT: PSET, PRESET, AND, OR, XOR
    ExprList args;                        // further arguments
    ExprPtr array;                        // GET, PUT, PALETTE USING: the array element
    void print(Printer& p) const override;
};

}  // namespace pasic::ast
