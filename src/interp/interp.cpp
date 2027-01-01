// IR interpreter; see interp.cppm. Values follow the Zend backend's
// representation closely, so both backends behave alike: arrays carry
// their bounds and store elements at key 1 + row-major offset, records
// are maps of field names (their PHP spelling), and arrays and records are values
// (copied on write).

module;
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

module pasic.interp;

import std;
import pasic.ir;
import pasic.runtime;

extern "C" char** environ;

namespace pasic::interp {

namespace {

namespace rt = pasic::runtime;
using ir::Function;
using ir::Instr;
using ir::Op;
using ir::RuntimeFn;
using ir::Type;

struct Array;
struct Record;

struct Val {
    enum class K : std::uint8_t { Null, Int, Dbl, Str, Arr, Rec } k = K::Null;
    std::int64_t i = 0;
    double d = 0.0;
    std::string s;
    std::shared_ptr<Array> a;
    std::shared_ptr<Record> r;

    static Val of_int(std::int64_t v) {
        Val x;
        x.k = K::Int;
        x.i = v;
        return x;
    }
    static Val of_dbl(double v) {
        Val x;
        x.k = K::Dbl;
        x.d = v;
        return x;
    }
    static Val of_str(std::string v) {
        Val x;
        x.k = K::Str;
        x.s = std::move(v);
        return x;
    }
};

struct Array {
    std::vector<std::int64_t> bounds;  // lower1, upper1, ...
    std::vector<Val> elems;            // key k at elems[k - 1]
};

struct Record {
    std::vector<std::pair<std::string, Val>> fields;
};

using Cell = std::shared_ptr<Val>;

// Thrown by END and SYSTEM.
struct ProgramEnd {};

std::int64_t as_int(const Val& v) {
    switch (v.k) {
        case Val::K::Int: return v.i;
        case Val::K::Dbl: return std::isfinite(v.d) ? static_cast<std::int64_t>(v.d) : 0;
        case Val::K::Str: return static_cast<std::int64_t>(rt::val(v.s));
        default: return 0;
    }
}

double as_dbl(const Val& v) {
    switch (v.k) {
        case Val::K::Int: return static_cast<double>(v.i);
        case Val::K::Dbl: return v.d;
        case Val::K::Str: return rt::val(v.s);
        default: return 0.0;
    }
}

const std::string& as_str(const Val& v) {
    static const std::string empty;
    return v.k == Val::K::Str ? v.s : empty;
}

bool truthy(const Val& v) {
    switch (v.k) {
        case Val::K::Int: return v.i != 0;
        case Val::K::Dbl: return v.d != 0.0;
        case Val::K::Str: return !v.s.empty() && v.s != "0";
        case Val::K::Null: return false;
        default: return true;
    }
}

Val default_of(Type t) {
    switch (t) {
        case Type::Integer: return Val::of_int(0);
        case Type::Double: return Val::of_dbl(0.0);
        case Type::String: return Val::of_str("");
        default: return {};
    }
}

// Copy-on-write access to an array or record held by `v`.
Array& own_array(Val& v) {
    if (v.k != Val::K::Arr || !v.a) rt::raise(9);
    if (v.a.use_count() > 1) v.a = std::make_shared<Array>(*v.a);
    return *v.a;
}

Record& own_record(Val& v) {
    if (v.k != Val::K::Rec || !v.r) rt::raise(13);
    if (v.r.use_count() > 1) v.r = std::make_shared<Record>(*v.r);
    return *v.r;
}

Val* element(Val& container, const Val& key, bool write) {
    if (container.k == Val::K::Arr) {
        Array& a = write ? own_array(container) : *container.a;
        std::int64_t k = as_int(key);
        if (k < 1 || static_cast<std::size_t>(k) > a.elems.size()) rt::raise(9);
        return &a.elems[static_cast<std::size_t>(k - 1)];
    }
    if (container.k == Val::K::Rec) {
        Record& r = write ? own_record(container) : *container.r;
        for (auto& [name, v] : r.fields) {
            if (name == as_str(key)) return &v;
        }
    }
    rt::raise(13);
}

// "NAME=s20,N=i,R=(...)" (lower.cpp: RecordType::spec).
Val build_record(std::string_view spec) {
    auto rec = std::make_shared<Record>();
    std::size_t i = 0;
    while (i < spec.size()) {
        std::size_t eq = spec.find('=', i);
        std::string name(spec.substr(i, eq - i));
        i = eq + 1;
        Val v;
        if (spec[i] == '(') {
            int depth = 0;
            std::size_t j = i;
            for (; j < spec.size(); ++j) {
                if (spec[j] == '(') ++depth;
                if (spec[j] == ')' && --depth == 0) break;
            }
            v = build_record(spec.substr(i + 1, j - i - 1));
            i = j + 1;
        } else {
            std::size_t end = spec.find(',', i);
            if (end == std::string_view::npos) end = spec.size();
            std::string_view t = spec.substr(i, end - i);
            if (t == "i") v = Val::of_int(0);
            else if (t == "d") v = Val::of_dbl(0.0);
            else v = Val::of_str(std::string(std::stoul(std::string(t.substr(1))), '\0'));
            i = end;
        }
        rec->fields.emplace_back(std::move(name), std::move(v));
        if (i < spec.size() && spec[i] == ',') ++i;
    }
    Val out;
    out.k = Val::K::Rec;
    out.r = std::move(rec);
    return out;
}

// ------------------------------------------------------------------ host I/O

class StdoutSink final : public rt::OutputSink {
public:
    void write(std::string_view bytes) override { std::fwrite(bytes.data(), 1, bytes.size(), stdout); }
};

class FileStream final : public rt::Stream {
public:
    explicit FileStream(FILE* f) : f_(f) {}
    ~FileStream() override { std::fclose(f_); }
    std::size_t read(char* buf, std::size_t n) override { return std::fread(buf, 1, n, f_); }
    void write(std::string_view bytes) override {
        if (std::fwrite(bytes.data(), 1, bytes.size(), f_) != bytes.size()) rt::raise(57);
    }
    void seek(std::int64_t pos) override {
        if (fseeko(f_, static_cast<off_t>(pos), SEEK_SET) != 0) rt::raise(57);
    }
    std::int64_t tell() override { return ftello(f_); }
    bool lock(bool exclusive) override { return flock(fileno(f_), (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0; }
    void unlock() override { flock(fileno(f_), LOCK_UN); }
    std::int64_t handle() override { return fileno(f_); }
    std::int64_t size() override {
        std::fflush(f_);
        struct stat st;
        if (fstat(fileno(f_), &st) == 0) return st.st_size;
        return 0;
    }

private:
    FILE* f_;
};

std::unique_ptr<rt::Stream> open_file(const std::string& path, rt::FileMode mode, rt::FileAccess access) {
    FILE* f = nullptr;
    switch (mode) {
        case rt::FileMode::Input: f = std::fopen(path.c_str(), "rb"); break;
        case rt::FileMode::Output: f = std::fopen(path.c_str(), "wb"); break;
        case rt::FileMode::Append: f = std::fopen(path.c_str(), "ab"); break;
        case rt::FileMode::Random:
        case rt::FileMode::Binary:
            if (access == rt::FileAccess::Read) {
                f = std::fopen(path.c_str(), "rb");
            } else if (access == rt::FileAccess::Write) {  // PHP's "cb": created if missing, not truncated
                int fd = ::open(path.c_str(), O_WRONLY | O_CREAT, 0666);
                if (fd >= 0 && !(f = fdopen(fd, "wb"))) ::close(fd);
            } else {  // "c+b": read/write, created if missing
                f = std::fopen(path.c_str(), "r+b");
                if (!f) f = std::fopen(path.c_str(), "w+b");
            }
            break;
    }
    if (!f) rt::raise(mode == rt::FileMode::Input || access == rt::FileAccess::Read ? 53 : 75, path);
    return std::make_unique<FileStream>(f);
}

struct FieldBinding {
    Cell cell;
    std::int64_t offset;
    std::int64_t width;
};

struct Frame {
    const Function* fn = nullptr;
    std::vector<Cell> vars;
    std::vector<Val> temps;
    std::vector<std::int64_t> gosubs;
    std::int64_t stmt = -1;
    // ON LOCAL ERROR: the caught error, and whether it is on its way out.
    std::optional<rt::BasicError> caught;
    bool rethrowing = false;
};

class Interpreter {
public:
    Interpreter(const ir::Module& module, const RunOptions& options) : module_(module), options_(options) {
        index_labels(module_.main);
        for (const auto& f : module_.procedures) index_labels(f);
        if (module_.handler) index_labels(*module_.handler);
        data_.load(module_.data);
    }

    int run() {
        try {
            try {
                call(module_.main, {});
            } catch (const ProgramEnd&) {
            }
        } catch (const rt::BasicError& e) {
            files_.close(0);
            std::fflush(stdout);
            std::printf("\nRuntime error %d: %s in %s on line %u\n", e.code, describe(e).c_str(), options_.path.c_str(),
                        line_);
            return 255;
        }
        files_.close(0);
        return 0;
    }

private:
    static std::string describe(const rt::BasicError& e) {
        std::string message(rt::error_message(e.code));
        if (!e.detail.empty()) message += ": " + e.detail;
        return message;
    }

    void index_labels(const Function& f) {
        auto& pos = labels_[&f];
        pos.assign(f.label_count, 0);
        for (std::size_t i = 0; i < f.code.size(); ++i) {
            if (f.code[i].op == Op::Label) pos[f.code[i].label] = i;
        }
    }

    Cell global(const std::string& name, Type type) {
        auto it = globals_.find(name);
        if (it != globals_.end()) return it->second;
        Cell c = std::make_shared<Val>(default_of(type));
        globals_.emplace(name, c);
        return c;
    }

    // ---- calls

    Val call(const Function& fn, std::vector<Cell> args) {
        Frame f;
        f.fn = &fn;
        f.temps.resize(fn.temp_count);
        f.vars.resize(fn.vars.size());
        bool main = fn.kind == Function::Kind::Main;
        for (std::size_t i = 0; i < fn.vars.size(); ++i) {
            const ir::Variable& v = fn.vars[i];
            if (i < args.size()) {
                f.vars[i] = std::move(args[i]);
            } else if (v.is_static) {
                f.vars[i] = global(fn.name + "\\" + v.name, v.type);
            } else if (main || v.global) {
                f.vars[i] = global(v.name, v.type);
            } else {
                f.vars[i] = std::make_shared<Val>(default_of(v.type));
            }
        }
        return execute(f);
    }

    Val execute(Frame& f) {
        const Function& fn = *f.fn;
        const std::vector<std::size_t>& labels = labels_[&fn];
        std::size_t pc = 0;
        for (;;) {
            try {
                while (pc < fn.code.size()) {
                    const Instr& in = fn.code[pc++];
                    if (in.loc.line) line_ = in.loc.line;
                    switch (in.op) {
                        case Op::Label: break;
                        case Op::Jump: pc = labels[in.label]; break;
                        case Op::JumpIfFalse:
                            if (!truthy(value(f, in.a))) pc = labels[in.label];
                            break;
                        case Op::JumpIfTrue:
                            if (truthy(value(f, in.a))) pc = labels[in.label];
                            break;
                        case Op::Switch: {
                            Val v = value(f, in.a);
                            std::uint32_t target = in.label;
                            if (v.k == Val::K::Int) {
                                for (const auto& [key, label] : in.cases) {
                                    if (key == v.i) target = label;
                                }
                            }
                            pc = labels[target];
                            break;
                        }
                        case Op::Gosub:
                            f.gosubs.push_back(value(f, in.a).i);
                            pc = labels[in.label];
                            break;
                        case Op::GosubReturn: {
                            if (f.gosubs.empty()) rt::raise(3);
                            std::int64_t site = f.gosubs.back();
                            f.gosubs.pop_back();
                            if (site < 0 || static_cast<std::size_t>(site) >= fn.gosub_returns.size()) rt::raise(3);
                            pc = labels[fn.gosub_returns[static_cast<std::size_t>(site)]];
                            break;
                        }
                        case Op::GosubDrop:
                            if (f.gosubs.empty()) rt::raise(3);
                            f.gosubs.pop_back();
                            break;
                        case Op::StmtMark: f.stmt = in.a.int_value; break;
                        case Op::GlobalTrap: {
                            f.rethrowing = true;  // errors from here leave the function
                            std::size_t target = trap(f, *f.caught);
                            f.rethrowing = false;
                            pc = target;
                            break;
                        }
                        case Op::Rethrow:
                            f.rethrowing = true;
                            throw *f.caught;
                        case Op::ResumeAt: {
                            std::int64_t s = as_int(value(f, in.a));
                            if (s < 0 || static_cast<std::size_t>(s) >= fn.resume_points.size()) {
                                f.rethrowing = true;
                                throw *f.caught;
                            }
                            const auto& point = fn.resume_points[static_cast<std::size_t>(s)];
                            pc = labels[in.b.int_value ? point.next : point.start];
                            break;
                        }
                        case Op::Return: return in.a.is_none() ? Val{} : value(f, in.a);
                        case Op::End: return {};
                        default: step(f, in); break;
                    }
                }
                return {};
            } catch (const rt::BasicError& e) {
                if (std::exchange(f.rethrowing, false)) throw;
                if (fn.local_trap) {
                    // ON LOCAL ERROR: the function's own code decides.
                    f.caught = e;
                    err_ = e.code;
                    erl_ = line_;
                    err_description_ = describe(e);
                    *f.vars[fn.trap_stmt_var] = Val::of_int(f.stmt);
                    pc = labels[*fn.local_trap];
                    continue;
                }
                pc = trap(f, e);
            }
        }
    }

    // ON ERROR (as error_trap in the Zend host): runs the handler and
    // returns where to resume, or rethrows.
    std::size_t trap(Frame& f, const rt::BasicError& e) {
        const Function& fn = *f.fn;
        if (!fn.traps_errors || handler_entry_ == 0 || in_handler_ || f.stmt < 0) throw e;
        err_ = e.code;
        erl_ = line_;
        err_description_ = describe(e);
        if (handler_entry_ == -1) {  // ON ERROR RESUME NEXT: ERR stays set
            auto stmt = static_cast<std::size_t>(f.stmt);
            if (stmt >= fn.resume_points.size()) throw e;
            return labels_[&fn][fn.resume_points[stmt].next];
        }
        if (!module_.handler) throw e;
        in_handler_ = true;
        Val mode;
        try {
            mode = call(*module_.handler, {std::make_shared<Val>(Val::of_int(handler_entry_))});
        } catch (...) {
            in_handler_ = false;
            handler_entry_ = 0;  // an error inside the handler ends the program
            throw;
        }
        in_handler_ = false;
        err_ = 0;
        const std::vector<std::size_t>& labels = labels_[&fn];
        std::int64_t m = as_int(mode);
        auto stmt = static_cast<std::size_t>(f.stmt);
        if (stmt >= fn.resume_points.size()) throw e;
        if (m == 0) return labels[fn.resume_points[stmt].start];
        if (m == 1) return labels[fn.resume_points[stmt].next];
        if (m >= 2 && static_cast<std::size_t>(m - 2) < fn.resume_labels.size()) {
            return labels[fn.resume_labels[static_cast<std::size_t>(m - 2)]];
        }
        throw e;
    }

    // ---- operands

    Val value(Frame& f, const ir::Value& v) {
        switch (v.kind) {
            case ir::Value::Kind::Var: return *f.vars[v.index];
            case ir::Value::Kind::Temp: return std::move(f.temps[v.index]);  // single use
            case ir::Value::Kind::Int: return Val::of_int(v.int_value);
            case ir::Value::Kind::Double: return Val::of_dbl(v.double_value);
            case ir::Value::Kind::String: return Val::of_str(v.string_value);
            default: return {};
        }
    }

    void set(Frame& f, const ir::Value& target, Val v) {
        if (target.kind == ir::Value::Kind::Var) *f.vars[target.index] = std::move(v);
        else if (target.kind == ir::Value::Kind::Temp) f.temps[target.index] = std::move(v);
    }

    Val* locate(Frame& f, const ir::Place& p, bool write) {
        Val* cur = f.vars[p.base.index].get();
        for (const auto& key : p.path) cur = element(*cur, value(f, key), write);
        return cur;
    }

    // ---- instructions

    static std::int64_t checked(Op op, std::int64_t a, std::int64_t b) {
        std::int64_t r;
        bool overflow = op == Op::Add   ? __builtin_add_overflow(a, b, &r)
                        : op == Op::Sub ? __builtin_sub_overflow(a, b, &r)
                                        : __builtin_mul_overflow(a, b, &r);
        if (overflow) rt::raise(6);
        return r;
    }

    Val arithmetic(const Instr& in, Val a, Val b) {
        bool ints = a.k == Val::K::Int && b.k == Val::K::Int;
        switch (in.op) {
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
                if (ints) {
                    if (in.result.type == Type::Integer) return Val::of_int(checked(in.op, a.i, b.i));
                    std::int64_t r;
                    bool overflow = in.op == Op::Add   ? __builtin_add_overflow(a.i, b.i, &r)
                                    : in.op == Op::Sub ? __builtin_sub_overflow(a.i, b.i, &r)
                                                       : __builtin_mul_overflow(a.i, b.i, &r);
                    if (!overflow) return Val::of_int(r);
                }
                {
                    double x = as_dbl(a), y = as_dbl(b);
                    double r = in.op == Op::Add ? x + y : in.op == Op::Sub ? x - y : x * y;
                    if (in.result.type == Type::Integer) rt::raise(6);
                    return Val::of_dbl(r);
                }
            case Op::Div: {
                double y = as_dbl(b);
                if (y == 0.0) rt::raise(11);
                return Val::of_dbl(as_dbl(a) / y);
            }
            case Op::Pow: {
                double r = std::pow(as_dbl(a), as_dbl(b));
                if (in.result.type == Type::Integer) return Val::of_int(static_cast<std::int64_t>(r));
                return Val::of_dbl(r);
            }
            case Op::Mod: {
                std::int64_t y = as_int(b);
                if (y == 0) rt::raise(11);
                if (y == -1) return Val::of_int(0);
                return Val::of_int(as_int(a) % y);
            }
            case Op::IntDiv: {
                std::int64_t x = as_int(a), y = as_int(b);
                if (y == 0) rt::raise(11);
                if (x == std::numeric_limits<std::int64_t>::min() && y == -1) rt::raise(6);
                return Val::of_int(x / y);
            }
            default: break;
        }
        rt::raise(5);
    }

    static bool compare(Op op, const Val& a, const Val& b) {
        if (a.k == Val::K::Str && b.k == Val::K::Str) {
            int c = a.s.compare(b.s);
            switch (op) {
                case Op::CmpEq: return c == 0;
                case Op::CmpNe: return c != 0;
                case Op::CmpLt: return c < 0;
                case Op::CmpLe: return c <= 0;
                case Op::CmpGt: return c > 0;
                default: return c >= 0;
            }
        }
        if (a.k == Val::K::Int && b.k == Val::K::Int) {
            switch (op) {
                case Op::CmpEq: return a.i == b.i;
                case Op::CmpNe: return a.i != b.i;
                case Op::CmpLt: return a.i < b.i;
                case Op::CmpLe: return a.i <= b.i;
                case Op::CmpGt: return a.i > b.i;
                default: return a.i >= b.i;
            }
        }
        double x = as_dbl(a), y = as_dbl(b);
        switch (op) {
            case Op::CmpEq: return x == y;
            case Op::CmpNe: return x != y;
            case Op::CmpLt: return x < y;
            case Op::CmpLe: return x <= y;
            case Op::CmpGt: return x > y;
            default: return x >= y;
        }
    }

    void step(Frame& f, const Instr& in) {
        switch (in.op) {
            case Op::Assign: set(f, in.result, value(f, in.a)); return;
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Div:
            case Op::Pow:
            case Op::Mod:
            case Op::IntDiv: {
                Val a = value(f, in.a);
                Val b = value(f, in.b);
                set(f, in.result, arithmetic(in, std::move(a), std::move(b)));
                return;
            }
            case Op::Concat: {
                Val a = value(f, in.a);
                Val b = value(f, in.b);
                set(f, in.result, Val::of_str(as_str(a) + as_str(b)));
                return;
            }
            case Op::Neg: {
                Val a = value(f, in.a);
                if (a.k == Val::K::Int) set(f, in.result, Val::of_int(checked(Op::Mul, a.i, -1)));
                else set(f, in.result, Val::of_dbl(-as_dbl(a)));
                return;
            }
            case Op::BitAnd:
            case Op::BitOr:
            case Op::BitXor: {
                std::int64_t a = as_int(value(f, in.a));
                std::int64_t b = as_int(value(f, in.b));
                set(f, in.result, Val::of_int(in.op == Op::BitAnd ? (a & b) : in.op == Op::BitOr ? (a | b) : (a ^ b)));
                return;
            }
            case Op::BitNot: set(f, in.result, Val::of_int(~as_int(value(f, in.a)))); return;
            case Op::CmpEq:
            case Op::CmpNe:
            case Op::CmpLt:
            case Op::CmpLe:
            case Op::CmpGt:
            case Op::CmpGe: {
                Val a = value(f, in.a);
                Val b = value(f, in.b);
                set(f, in.result, Val::of_int(compare(in.op, a, b) ? 1 : 0));
                return;
            }
            case Op::BoolToInt: set(f, in.result, Val::of_int(truthy(value(f, in.a)) ? -1 : 0)); return;
            case Op::ToDouble: set(f, in.result, Val::of_dbl(as_dbl(value(f, in.a)))); return;
            case Op::Load: set(f, in.result, *locate(f, in.place, false)); return;
            case Op::Store: {
                Val v = value(f, in.a);
                *locate(f, in.place, true) = std::move(v);
                return;
            }
            case Op::CallUser: call_user(f, in); return;
            case Op::CallPhp: rt::raise(73, "PHP functions need the Zend backend");
            case Op::CallMethod:
            case Op::CallNew: rt::raise(73, "PHP objects need the Zend backend");
            case Op::IterBegin:
            case Op::IterFetch:
            case Op::IterEnd: rt::raise(73, "FOREACH over PHP values needs the Zend backend");
            case Op::ItemGet:
            case Op::ItemHas:
            case Op::ItemSet:
            case Op::ItemRemove:
            case Op::ArrayNew: rt::raise(73, "PHP arrays need the Zend backend");
            case Op::PhpToString: rt::raise(73, "PHP values need the Zend backend");
            case Op::Call: {
                Val r = runtime(f, in);
                if (!in.result.is_none()) set(f, in.result, std::move(r));
                return;
            }
            default: rt::raise(5, std::format("unsupported IR operation {}", ir::op_name(in.op)));
        }
    }

    // Arguments are passed by reference: variables share their cell;
    // array elements and record fields are copied in and back out.
    void call_user(Frame& f, const Instr& in) {
        const Function& callee = module_.procedures[in.callee];
        std::vector<Cell> cells;
        std::vector<std::pair<const ir::Place*, Cell>> write_back;
        for (const auto& arg : in.args) {
            if (arg.ref && arg.ref->path.empty()) {
                cells.push_back(f.vars[arg.ref->base.index]);
            } else if (arg.ref) {
                Cell c = std::make_shared<Val>(*locate(f, *arg.ref, false));
                cells.push_back(c);
                write_back.emplace_back(&*arg.ref, c);
            } else {
                cells.push_back(std::make_shared<Val>(value(f, arg.value)));
            }
        }
        Val r = call(callee, std::move(cells));
        // Element paths are constants or kept variables; evaluate them again.
        for (auto& [place, c] : write_back) *locate(f, *place, true) = *c;
        if (!in.result.is_none()) set(f, in.result, std::move(r));
    }

    // ---- runtime library

    rt::TextOutput& output(std::int64_t chan) {
        if (chan == 0) return screen_;
        if (chan == -1) rt::raise(25, "no printer");
        if (chan == -2) return graphics_.text();
        return files_.get(chan);
    }

    std::string keyboard_line() {
        std::fflush(stdout);
        std::string line;
        bool any = false;
        int c;
        while ((c = std::getchar()) != EOF) {
            any = true;
            if (c == '\n') break;
            line += static_cast<char>(c);
        }
        if (!any) rt::raise(62);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        screen_.write("\r");  // the echoed line ended; column back to 0
        return line;
    }

    std::string next_input_field(std::int64_t chan, bool number) {
        if (chan == 0) {
            if (!input_) input_.emplace(keyboard_line());
            auto field = input_->next_string();
            return field ? *field : std::string();
        }
        rt::OpenFile& file = files_.get(chan);
        auto field = rt::read_input_field([&] { return file.peek(); }, [&] { return file.get(); }, number);
        if (!field) rt::raise(62);
        return *field;
    }

    void refresh_fields(std::int64_t number) {
        auto it = fields_.find(number);
        if (it == fields_.end()) return;
        const std::string& buf = files_.get(number).buffer();
        for (const auto& b : it->second) {
            *b.cell = Val::of_str(buf.substr(static_cast<std::size_t>(b.offset), static_cast<std::size_t>(b.width)));
        }
    }

    void set_field(Frame& f, const Instr& in, bool right) {
        const ir::Place& p = *in.args[0].ref;
        std::string value = as_str(this->value(f, in.args[1].value));
        auto place = [&](std::size_t width) {
            std::string s = value.substr(0, std::min(width, value.size()));
            if (right) return std::string(width - s.size(), ' ') + s;
            s.resize(width, ' ');
            return s;
        };
        if (p.path.empty()) {
            Cell cell = f.vars[p.base.index];
            for (auto& [number, list] : fields_) {
                for (const auto& b : list) {
                    if (b.cell != cell) continue;
                    std::string& buf = files_.get(number).buffer();
                    buf.replace(static_cast<std::size_t>(b.offset), static_cast<std::size_t>(b.width),
                                place(static_cast<std::size_t>(b.width)));
                    refresh_fields(number);
                    return;
                }
            }
        }
        Val* target = locate(f, p, true);
        *target = Val::of_str(place(target->k == Val::K::Str ? target->s.size() : 0));
    }

    static std::string local_time(const char* format) {
        std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_r(&t, &tm);
        char buf[32];
        std::strftime(buf, sizeof buf, format, &tm);
        return buf;
    }

    Val dim(std::vector<Val>& a) {
        constexpr std::int64_t kMax = 16 * 1024 * 1024;
        auto arr = std::make_shared<Array>();
        std::int64_t count = a.size() == 1 ? 0 : 1;
        for (std::size_t i = 1; i + 1 < a.size(); i += 2) {
            std::int64_t lo = as_int(a[i]), hi = as_int(a[i + 1]);
            if (hi < lo || hi - lo + 1 > kMax || (count *= hi - lo + 1) > kMax) rt::raise(hi < lo ? 9 : 7);
            arr->bounds.push_back(lo);
            arr->bounds.push_back(hi);
        }
        arr->elems.assign(static_cast<std::size_t>(count), a[0]);
        Val out;
        out.k = Val::K::Arr;
        out.a = std::move(arr);
        return out;
    }

    static const Array& array_of(const Val& v) {
        if (v.k != Val::K::Arr || !v.a) rt::raise(9);
        return *v.a;
    }

    Val preserve(const Val& old, Val fresh) {
        const Array& o = array_of(old);
        Array& n = own_array(fresh);
        if (o.bounds.size() != n.bounds.size() || o.bounds.empty()) return fresh;
        std::size_t dims = n.bounds.size() / 2;
        std::vector<std::int64_t> sub(dims);
        for (std::size_t d = 0; d < dims; ++d) sub[d] = n.bounds[2 * d];
        for (std::size_t key = 0; key < n.elems.size(); ++key) {
            bool inside = true;
            std::int64_t offset = 0;
            for (std::size_t d = 0; d < dims; ++d) {
                if (sub[d] < o.bounds[2 * d] || sub[d] > o.bounds[2 * d + 1]) inside = false;
                offset = offset * (o.bounds[2 * d + 1] - o.bounds[2 * d] + 1) + (sub[d] - o.bounds[2 * d]);
            }
            if (inside) n.elems[key] = o.elems[static_cast<std::size_t>(offset)];
            for (std::size_t d = dims; d-- > 0;) {
                if (++sub[d] <= n.bounds[2 * d + 1]) break;
                sub[d] = n.bounds[2 * d];
            }
        }
        return fresh;
    }

    // Superglobal (DESIGN.md section 11). This host has only ENVIRON.
    Val superglobal(std::int64_t source, const std::string& key, std::int64_t kind, Val fallback) {
        std::optional<std::string> found;
        if (source == 5) {
            if (const char* v = std::getenv(key.c_str())) found = v;
        }
        if (!found || (kind != 2 && found->empty())) {
            if (fallback.k != Val::K::Null) return fallback;
            return kind == 2 ? Val::of_str("") : kind == 1 ? Val::of_dbl(0.0) : kind == 0 ? Val::of_int(0) : Val{};
        }
        if (kind == 2 || kind == 3) return Val::of_str(*found);
        auto n = rt::parse_number(*found);
        if (!n) rt::raise(13, std::format("\"{}\" is not a number", *found));
        if (kind == 1) return Val::of_dbl(*n);
        if (*n != std::trunc(*n)) rt::raise(13, std::format("{} is not an integer", *n));
        return Val::of_int(static_cast<std::int64_t>(*n));
    }

    Val runtime(Frame& f, const Instr& in) {
        std::vector<Val> a;
        a.reserve(in.args.size());
        for (const auto& arg : in.args) a.push_back(arg.ref ? Val{} : value(f, arg.value));
        auto I = [&](std::size_t i) { return as_int(a[i]); };
        auto D = [&](std::size_t i) { return as_dbl(a[i]); };
        auto S = [&](std::size_t i) -> const std::string& { return as_str(a[i]); };
        auto str = [](std::string s) { return Val::of_str(std::move(s)); };
        auto num = [](std::int64_t v) { return Val::of_int(v); };
        auto dbl = [](double v) { return Val::of_dbl(v); };

        switch (in.fn) {
            // ---- output
            case RuntimeFn::PrintString: rt::print::string(output(I(0)), S(1)); return {};
            case RuntimeFn::PrintInteger: rt::print::integer(output(I(0)), I(1)); return {};
            case RuntimeFn::PrintDouble: rt::print::number(output(I(0)), D(1)); return {};
            case RuntimeFn::PrintSingle: rt::print::number(output(I(0)), D(1), true); return {};
            case RuntimeFn::WriteSingle: output(I(0)).write(rt::write_number(D(1), true)); return {};
            case RuntimeFn::StrSingle: return str(rt::format_single(D(0)));
            case RuntimeFn::NarrowInt: return num(rt::narrow_int(I(0), static_cast<int>(I(1))));
            case RuntimeFn::NarrowFloat: return dbl(rt::narrow_float(D(0), I(1) != 0));
            case RuntimeFn::PrintZone: rt::print::zone(output(I(0))); return {};
            case RuntimeFn::PrintNewline: rt::print::newline(output(I(0))); return {};
            case RuntimeFn::PrintTab: rt::print::tab(output(I(0)), I(1)); return {};
            case RuntimeFn::PrintSpc: rt::print::spc(output(I(0)), I(1)); return {};
            case RuntimeFn::UsingBegin: using_.begin(S(1)); return {};
            case RuntimeFn::UsingNumber: output(I(0)).write(using_.number(D(1))); return {};
            case RuntimeFn::UsingString: output(I(0)).write(using_.string(S(1))); return {};
            case RuntimeFn::UsingEnd: output(I(0)).write(using_.end()); return {};
            case RuntimeFn::WriteString: output(I(0)).write(rt::write_string(S(1))); return {};
            case RuntimeFn::WriteNumber: output(I(0)).write(rt::write_number(D(1))); return {};
            case RuntimeFn::WriteSeparator: output(I(0)).write(","); return {};

            // ---- input
            case RuntimeFn::InputBegin:
                for (;;) {
                    screen_.write(S(0));
                    if (I(1)) screen_.write("? ");
                    std::string line = keyboard_line();
                    if (rt::input_line_matches(line, S(2))) {
                        input_.emplace(std::move(line));
                        return {};
                    }
                    screen_.write("Redo from start\n");
                }
            case RuntimeFn::InputNumber: {
                auto v = rt::parse_number(next_input_field(I(0), true));
                return dbl(v ? *v : 0.0);
            }
            case RuntimeFn::InputString: return str(next_input_field(I(0), false));
            case RuntimeFn::LineInput: return str(I(0) == 0 ? keyboard_line() : files_.get(I(0)).line());
            case RuntimeFn::InputChars:
                if (I(0) < 1 || I(0) > 32767) rt::raise(5);
                if (I(1) == 0) rt::raise(73, "INPUT$ from the keyboard needs the console");
                return str(files_.get(I(1)).read_chars(I(0)));

            // ---- numbers
            case RuntimeFn::CInt: {
                auto r = rt::cint(D(0));
                if (!r) rt::raise(6);
                return num(*r);
            }
            case RuntimeFn::StrCmp: {
                int c = S(0).compare(S(1));
                return num(c < 0 ? -1 : c > 0 ? 1 : 0);
            }
            case RuntimeFn::Int: return dbl(std::floor(D(0)));
            case RuntimeFn::Fix: return dbl(std::trunc(D(0)));
            case RuntimeFn::Abs:
                if (a[0].k == Val::K::Int) return num(a[0].i < 0 ? -a[0].i : a[0].i);
                return dbl(std::fabs(D(0)));
            case RuntimeFn::Sgn: return num(D(0) > 0 ? 1 : D(0) < 0 ? -1 : 0);
            case RuntimeFn::Sqr:
                if (D(0) < 0) rt::raise(5);
                return dbl(std::sqrt(D(0)));
            case RuntimeFn::Sin: return dbl(std::sin(D(0)));
            case RuntimeFn::Cos: return dbl(std::cos(D(0)));
            case RuntimeFn::Tan: return dbl(std::tan(D(0)));
            case RuntimeFn::Atn: return dbl(std::atan(D(0)));
            case RuntimeFn::Exp: {
                double r = std::exp(D(0));
                if (std::isinf(r)) rt::raise(6);
                return dbl(r);
            }
            case RuntimeFn::Log:
                if (D(0) <= 0) rt::raise(5);
                return dbl(std::log(D(0)));
            case RuntimeFn::Rnd: {
                double n = D(0);
                if (n < 0) rng_.seed(static_cast<std::uint32_t>(static_cast<std::int64_t>(n * 1000003)));
                if (n != 0) last_rnd_ = std::uniform_real_distribution<double>(0.0, 1.0)(rng_);
                return dbl(last_rnd_);
            }
            case RuntimeFn::Randomize: rng_.seed(static_cast<std::uint32_t>(static_cast<std::int64_t>(D(0) * 65536))); return {};
            case RuntimeFn::Timer: {
                auto now = std::chrono::system_clock::now();
                std::time_t t = std::chrono::system_clock::to_time_t(now);
                std::tm tm{};
                localtime_r(&t, &tm);
                double frac = std::chrono::duration<double>(now.time_since_epoch()).count();
                frac -= std::floor(frac);
                return dbl(tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec + frac);
            }

            // ---- strings
            case RuntimeFn::Len: return num(static_cast<std::int64_t>(S(0).size()));
            case RuntimeFn::Chr:
                if (I(0) < 0 || I(0) > 255) rt::raise(5);
                return str(std::string(1, static_cast<char>(I(0))));
            case RuntimeFn::Asc:
                if (S(0).empty()) rt::raise(5);
                return num(static_cast<unsigned char>(S(0)[0]));
            case RuntimeFn::Space:
                if (I(0) < 0 || I(0) > 0x7fffffff) rt::raise(5);
                return str(std::string(static_cast<std::size_t>(I(0)), ' '));
            case RuntimeFn::StringChr:
                if (I(0) < 0 || I(0) > 0x7fffffff || I(1) < 0 || I(1) > 255) rt::raise(5);
                return str(std::string(static_cast<std::size_t>(I(0)), static_cast<char>(I(1))));
            case RuntimeFn::StringStr:
                if (I(0) < 0 || I(0) > 0x7fffffff || S(1).empty()) rt::raise(5);
                return str(std::string(static_cast<std::size_t>(I(0)), S(1)[0]));
            case RuntimeFn::StrInteger: return str(rt::format_integer(I(0)));
            case RuntimeFn::StrDouble: return str(rt::format_double(D(0)));
            case RuntimeFn::Val: return dbl(rt::val(S(0)));
            case RuntimeFn::Left:
                if (I(1) < 0) rt::raise(5);
                return str(S(0).substr(0, static_cast<std::size_t>(std::min<std::int64_t>(I(1), static_cast<std::int64_t>(S(0).size())))));
            case RuntimeFn::Right: {
                if (I(1) < 0) rt::raise(5);
                auto k = std::min<std::size_t>(S(0).size(), static_cast<std::size_t>(I(1)));
                return str(S(0).substr(S(0).size() - k));
            }
            case RuntimeFn::Mid: return str(rt::mid(S(0), I(1), I(2)));
            case RuntimeFn::MidAssign: return str(rt::mid_assign(S(0), I(1), I(2), S(3)));
            case RuntimeFn::LTrim: return str(rt::ltrim(S(0)));
            case RuntimeFn::RTrim: return str(rt::rtrim(S(0)));
            case RuntimeFn::UCase: return str(rt::ucase(S(0)));
            case RuntimeFn::LCase: return str(rt::lcase(S(0)));
            case RuntimeFn::InStr: return num(rt::instr(I(0), S(1), S(2)));
            case RuntimeFn::Hex: return str(rt::hex(I(0)));
            case RuntimeFn::Oct: return str(rt::oct(I(0)));
            case RuntimeFn::FixStr: return str(rt::fixstr(S(0), I(1)));
            case RuntimeFn::Mkd: return str(rt::mkd(D(0)));
            case RuntimeFn::Cvd: return dbl(rt::cvd(S(0)));
            case RuntimeFn::Mks: return str(rt::mks(D(0)));
            case RuntimeFn::Cvs: return dbl(rt::cvs(S(0)));
            case RuntimeFn::VarptrString: return str(rt::varptr_string(S(0)));
            case RuntimeFn::VarptrNumber: return str(rt::varptr_number(D(0)));
            case RuntimeFn::Mksmbf: return str(rt::mksmbf(D(0)));
            case RuntimeFn::Cvsmbf: return dbl(rt::cvsmbf(S(0)));
            case RuntimeFn::Mkdmbf: return str(rt::mkdmbf(D(0)));
            case RuntimeFn::Cvdmbf: return dbl(rt::cvdmbf(S(0)));
            case RuntimeFn::Mki: return str(rt::mki(I(0)));
            case RuntimeFn::Cvi: return num(rt::cvi(S(0)));
            case RuntimeFn::Mkl: return str(rt::mkl(I(0)));
            case RuntimeFn::Cvl: return num(rt::cvl(S(0)));
            case RuntimeFn::Date: return str(local_time("%m-%d-%Y"));
            case RuntimeFn::Time: return str(local_time("%H:%M:%S"));

            // ---- arrays and records
            case RuntimeFn::Dim: return dim(a);
            case RuntimeFn::Index: {
                const Array& arr = array_of(a[0]);
                if (arr.bounds.size() != 2 * (a.size() - 1)) rt::raise(9);
                std::int64_t offset = 0;
                for (std::size_t i = 1; i < a.size(); ++i) {
                    std::int64_t lo = arr.bounds[2 * (i - 1)], hi = arr.bounds[2 * (i - 1) + 1], v = I(i);
                    if (v < lo || v > hi) rt::raise(9);
                    offset = offset * (hi - lo + 1) + (v - lo);
                }
                return num(offset + 1);
            }
            case RuntimeFn::LBound:
            case RuntimeFn::UBound: {
                const Array& arr = array_of(a[0]);
                std::int64_t d = I(1);
                if (d < 1 || static_cast<std::size_t>(2 * d) > arr.bounds.size()) rt::raise(9);
                return num(arr.bounds[static_cast<std::size_t>(2 * (d - 1) + (in.fn == RuntimeFn::UBound ? 1 : 0))]);
            }
            case RuntimeFn::ArrayCount: {
                const Array& arr = array_of(a[0]);
                std::int64_t keys = I(1);
                auto dims = static_cast<std::int64_t>(arr.bounds.size() / 2);
                if (keys > 0 && dims != 0 && keys != dims) {
                    rt::raise(9, std::format("FOREACH has {} key variable{} for an array with {} dimension{}", keys,
                                             keys == 1 ? "" : "s", dims, dims == 1 ? "" : "s"));
                }
                return num(static_cast<std::int64_t>(arr.elems.size()));
            }
            case RuntimeFn::ArraySubscript: {
                const Array& arr = array_of(a[0]);
                std::int64_t key = I(1), dim = I(2);
                auto dims = static_cast<std::int64_t>(arr.bounds.size() / 2);
                if (dim < 1 || dim > dims) rt::raise(9);
                std::int64_t rest = key - 1, sub = 0;
                for (std::int64_t d = dims; d >= dim; --d) {
                    std::int64_t lo = arr.bounds[static_cast<std::size_t>(2 * (d - 1))];
                    std::int64_t n = arr.bounds[static_cast<std::size_t>(2 * (d - 1) + 1)] - lo + 1;
                    sub = lo + rest % n;
                    rest /= n;
                }
                return num(sub);
            }
            case RuntimeFn::RecordNew: return build_record(S(0));
            // Records are values here; their classes exist only on Zend.
            case RuntimeFn::RecordClass:
            case RuntimeFn::RecordCheck: return {};
            case RuntimeFn::RecordAssign: *locate(f, *in.args[0].ref, true) = a[1]; return {};
            case RuntimeFn::RecordSwap: {
                Val* x = locate(f, *in.args[0].ref, true);
                Val* y = locate(f, *in.args[1].ref, true);
                std::swap(*x, *y);
                return {};
            }
            case RuntimeFn::RecordToPhp:
            case RuntimeFn::RecordFromPhp: rt::raise(73, "records as PHP objects need the Zend backend");
            case RuntimeFn::ArrayPreserve: return preserve(a[0], std::move(a[1]));
            case RuntimeFn::ArrayReset: {
                const Array& arr = array_of(a[0]);
                auto fresh = std::make_shared<Array>();
                fresh->bounds = arr.bounds;
                fresh->elems.assign(arr.elems.size(), a[1]);
                Val out;
                out.k = Val::K::Arr;
                out.a = std::move(fresh);
                return out;
            }

            // ---- DATA
            case RuntimeFn::ReadNumber: return dbl(data_.read_number());
            case RuntimeFn::ReadString: return str(data_.read_string());
            case RuntimeFn::Restore: data_.restore(I(0)); return {};

            // ---- files
            case RuntimeFn::Open:
                files_.open(S(0), static_cast<rt::FileMode>(I(1)), I(2), I(3), static_cast<rt::FileAccess>(I(4)),
                            static_cast<rt::FileLock>(I(5)));
                return {};
            case RuntimeFn::Close:
                for (auto it = fields_.begin(); it != fields_.end();) {
                    it = I(0) == 0 || it->first == I(0) ? fields_.erase(it) : std::next(it);
                }
                files_.close(I(0));
                return {};
            case RuntimeFn::Field: {
                rt::OpenFile& file = files_.get(I(0));
                if (file.mode() != rt::FileMode::Random) rt::raise(54);
                std::int64_t offset = I(1), width = I(2);
                if (offset < 0 || width < 0 || offset + width > file.record_length()) rt::raise(50, "FIELD overflow");
                const ir::Place& p = *in.args[3].ref;
                if (!p.path.empty()) rt::raise(51, "FIELD needs plain variables in the IR interpreter");
                Cell cell = f.vars[p.base.index];
                auto& list = fields_[I(0)];
                bool found = false;
                for (auto& b : list) {
                    if (b.cell == cell) {
                        b.offset = offset;
                        b.width = width;
                        found = true;
                    }
                }
                if (!found) list.push_back(FieldBinding{cell, offset, width});
                *cell = Val::of_str(file.buffer().substr(static_cast<std::size_t>(offset), static_cast<std::size_t>(width)));
                return {};
            }
            case RuntimeFn::Get:
                files_.get(I(0)).get_record(I(1));
                refresh_fields(I(0));
                return {};
            case RuntimeFn::Put: files_.get(I(0)).put_record(I(1)); return {};
            case RuntimeFn::GetBytes: {
                rt::OpenFile& file = files_.get(I(0));
                std::string bytes = file.get_bytes(I(1), I(2));
                if (file.mode() == rt::FileMode::Random) refresh_fields(I(0));
                return str(std::move(bytes));
            }
            case RuntimeFn::PutBytes: {
                rt::OpenFile& file = files_.get(I(0));
                file.put_bytes(I(1), S(2));
                if (file.mode() == rt::FileMode::Random) refresh_fields(I(0));
                return {};
            }
            case RuntimeFn::Seek: files_.get(I(0)).seek(I(1)); return {};
            case RuntimeFn::SeekPosition: return num(files_.get(I(0)).position());
            case RuntimeFn::Loc: return num(files_.get(I(0)).loc());
            case RuntimeFn::Lset: set_field(f, in, false); return {};
            case RuntimeFn::Rset: set_field(f, in, true); return {};
            case RuntimeFn::Eof: return num(files_.get(I(0)).eof() ? -1 : 0);
            case RuntimeFn::Lof: return num(files_.get(I(0)).lof());
            case RuntimeFn::FreeFile: return num(files_.free_file());
            case RuntimeFn::Kill:
                if (std::remove(S(0).c_str()) != 0) rt::raise(53, S(0));
                return {};
            case RuntimeFn::Name: {
                namespace fs = std::filesystem;
                std::error_code ec;
                if (!fs::exists(fs::symlink_status(S(0), ec))) rt::raise(53, S(0));
                if (fs::exists(fs::symlink_status(S(1), ec))) rt::raise(58, S(1));
                fs::rename(S(0), S(1), ec);
                if (ec) rt::raise(75, S(0));
                return {};
            }
            case RuntimeFn::MkDir: {
                std::error_code ec;
                if (!std::filesystem::create_directory(S(0), ec)) rt::raise(75, S(0));
                return {};
            }
            case RuntimeFn::RmDir:
                if (::rmdir(S(0).c_str()) != 0) rt::raise(75, S(0));
                return {};
            case RuntimeFn::ChDir:
                if (::chdir(S(0).c_str()) != 0) rt::raise(76, S(0));
                return {};
            case RuntimeFn::Files: {
                namespace fs = std::filesystem;
                rt::FilesSpec spec = rt::files_spec(S(0));
                std::error_code ec;
                fs::directory_iterator it(spec.directory, ec);
                if (ec) rt::raise(76, spec.directory);
                std::vector<rt::DirEntry> entries;
                for (const auto& e : it) entries.push_back({e.path().filename().string(), e.is_directory(ec)});
                std::string directory = spec.directory == "." ? fs::current_path(ec).string() : spec.directory;
                screen_.write(rt::files_listing(directory, std::move(entries), spec.pattern));
                return {};
            }
            case RuntimeFn::Lock:
                if (I(1)) {
                    files_.get(I(0)).lock(true);
                } else {
                    files_.get(I(0)).unlock();
                }
                return {};
            case RuntimeFn::FileWidth: files_.get(I(0)).set_width(I(1)); return {};
            case RuntimeFn::FileAttr: {
                rt::OpenFile& file = files_.get(I(0));
                if (I(1) == 1) return num(file.mode_code());
                if (I(1) == 2) return num(file.handle());
                rt::raise(5);
            }

            // ---- errors and program control
            case RuntimeFn::OnErrorGoto:
                handler_entry_ = I(0);
                if (I(0) == 0 && in_handler_ && err_) rt::raise(static_cast<int>(err_));
                return {};
            case RuntimeFn::Raise: {
                std::int64_t code = I(0);
                rt::raise(code < 1 || code > 255 ? 5 : static_cast<int>(code));
            }
            case RuntimeFn::Err: return num(err_);
            case RuntimeFn::ErrorClear: err_ = 0; return {};
            case RuntimeFn::ErrorCatch: return {};  // the interpreter records errors when it catches them
            case RuntimeFn::Erl: return num(erl_);
            case RuntimeFn::ErrDescription: return str(err_description_);
            case RuntimeFn::EndProgram: throw ProgramEnd{};

            // ---- environment and PHP interop
            case RuntimeFn::Superglobal: return superglobal(I(0), S(1), I(2), std::move(a[3]));
            case RuntimeFn::EnvironIndex: {
                std::int64_t n = I(0);
                if (n < 1) rt::raise(5);
                for (char** e = environ; e && *e; ++e) {
                    if (--n == 0) return str(*e);
                }
                return str("");
            }
            case RuntimeFn::Environ: {
                std::string a = S(0);
                std::size_t eq = a.find('=');
                if (eq == std::string::npos || eq == 0) rt::raise(5, a);
                std::string name = a.substr(0, eq);
                if (eq + 1 == a.size() ? ::unsetenv(name.c_str()) : ::setenv(name.c_str(), a.c_str() + eq + 1, 1)) rt::raise(5, a);
                return {};
            }
            case RuntimeFn::Sleep: {
                double seconds = D(0);
                if (seconds <= 0) return {};  // waiting for a key needs the console
                std::fflush(stdout);
                std::this_thread::sleep_for(std::chrono::duration<double>(std::min(seconds, 1e6)));
                return {};
            }
            case RuntimeFn::Fre: return num(2147483647);
            case RuntimeFn::Trace: trace_ = I(0) != 0; return {};
            case RuntimeFn::TraceLine:
                if (trace_) screen_.write("[" + std::to_string(I(0)) + "]");
                return {};
            case RuntimeFn::Command: {
                std::string out;
                for (std::size_t i = 0; i < options_.args.size(); ++i) out += (i ? " " : "") + options_.args[i];
                return str(std::move(out));
            }
            // ---- graphics (designs/GRAPHICS.md), into memory
            case RuntimeFn::Screen: graphics_.screen(I(0), I(1), I(2), I(3)); return {};
            case RuntimeFn::Cls:
                if (!graphics_.active()) rt::raise(73, "CLS outside graphics modes needs the console");
                graphics_.cls();
                return {};
            case RuntimeFn::Color:
                if (!graphics_.active()) rt::raise(73, "COLOR outside graphics modes needs the console");
                graphics_.color(I(0), I(1));
                return {};
            case RuntimeFn::Pset: graphics_.pset(D(0), D(1), I(2) != 0, I(3), I(4) != 0); return {};
            case RuntimeFn::Line:
                graphics_.line(I(0) != 0, D(1), D(2), I(3) != 0, D(4), D(5), I(6) != 0, I(7), static_cast<int>(I(8)), I(9));
                return {};
            case RuntimeFn::Circle: graphics_.circle(D(0), D(1), I(2) != 0, D(3), I(4), D(5), D(6), D(7)); return {};
            case RuntimeFn::Paint: graphics_.paint(D(0), D(1), I(2) != 0, I(3), S(4), I(5)); return {};
            case RuntimeFn::Draw: graphics_.draw(S(0)); return {};
            case RuntimeFn::Point: return num(graphics_.point(D(0), D(1)));
            case RuntimeFn::PointInfo: return dbl(graphics_.point_info(I(0)));
            case RuntimeFn::Pmap: return dbl(graphics_.pmap(D(0), I(1)));
            case RuntimeFn::View: graphics_.view(I(0) != 0, D(1), D(2), D(3), D(4), I(5), I(6)); return {};
            case RuntimeFn::ViewReset: graphics_.view_reset(); return {};
            case RuntimeFn::Window: graphics_.window(I(0) != 0, D(1), D(2), D(3), D(4)); return {};
            case RuntimeFn::WindowReset: graphics_.window_reset(); return {};
            case RuntimeFn::Palette: graphics_.palette(I(0), I(1)); return {};
            case RuntimeFn::PaletteReset: graphics_.palette_reset(); return {};
            case RuntimeFn::PaletteUsing: graphics_.palette_using(rt::element_integers(S(0), I(1))); return {};
            case RuntimeFn::GraphicsGet: return str(graphics_.get_image(D(0), D(1), I(2) != 0, D(3), D(4), I(5) != 0));
            case RuntimeFn::GraphicsPut: graphics_.put_image(D(0), D(1), I(2) != 0, S(3), static_cast<int>(I(4))); return {};
            case RuntimeFn::Pcopy: graphics_.pcopy(I(0), I(1)); return {};
            case RuntimeFn::TextPosition: graphics_.text_position(I(0) != 0, D(1), D(2), I(3) != 0); return {};
            case RuntimeFn::ArrayBytes: {
                const Array& arr = array_of(a[0]);
                std::int64_t code = I(2);
                std::string out;
                for (auto k = static_cast<std::size_t>(I(1)); k <= arr.elems.size(); ++k) {
                    const Val& e = arr.elems[k - 1];
                    rt::append_element(out, code, code > 0 ? as_int(e) : 0, code < 0 ? as_dbl(e) : 0.0);
                }
                return str(std::move(out));
            }
            case RuntimeFn::ArrayFromBytes: {
                auto copy = std::make_shared<Array>(array_of(a[0]));
                std::int64_t code = I(2);
                const std::string& bytes = S(3);
                std::size_t size = rt::element_size(code);
                std::size_t count = (bytes.size() + size - 1) / size;
                auto first = static_cast<std::size_t>(I(1));
                if (first - 1 + count > copy->elems.size()) rt::raise(5, "GET: the array is too small for the image");
                for (std::size_t n = 0; n < count; ++n) {
                    rt::Element e = rt::element_at(bytes, code, n);
                    copy->elems[first - 1 + n] = code > 0 ? Val::of_int(e.i) : Val::of_dbl(e.d);
                }
                Val out;
                out.k = Val::K::Arr;
                out.a = std::move(copy);
                return out;
            }
            case RuntimeFn::ScreenImage:
            case RuntimeFn::Image: rt::raise(73, "GD images need the Zend backend");

            case RuntimeFn::FromPhp:
            case RuntimeFn::PhpConstant:
            case RuntimeFn::LoadPhp:
            case RuntimeFn::ArrayObject:
            case RuntimeFn::IterCheck:
            case RuntimeFn::IterOpen:
            case RuntimeFn::IterNext:
            case RuntimeFn::IterKey:
            case RuntimeFn::IterValue:
            case RuntimeFn::UsingValue:
            case RuntimeFn::WriteValue: rt::raise(73, "PHP interop needs the Zend backend");

            default:
                // The console capability (CLS, LOCATE, PLAY, ...) is not
                // offered, so the compiler rejects these calls.
                rt::raise(73, std::format("{} is not available in the IR interpreter", ir::runtime_fn_name(in.fn)));
        }
    }

    const ir::Module& module_;
    const RunOptions& options_;
    std::map<const Function*, std::vector<std::size_t>> labels_;
    std::map<std::string, Cell, std::less<>> globals_;
    std::uint32_t line_ = 0;

    StdoutSink stdout_;
    rt::StreamOutput screen_{&stdout_};
    rt::Graphics graphics_{[](int width, int height) { return std::make_unique<rt::MemorySurface>(width, height); }};
    rt::UsingFormatter using_;
    rt::DataReader data_;
    rt::FileTable files_{open_file};
    std::map<std::int64_t, std::vector<FieldBinding>> fields_;
    std::optional<rt::InputFields> input_;
    std::mt19937 rng_{327680};
    double last_rnd_ = 0.0;

    std::int64_t handler_entry_ = 0;
    bool in_handler_ = false;
    std::int64_t err_ = 0;
    std::int64_t erl_ = 0;
    std::string err_description_;
    bool trace_ = false;  // TRON
};

}  // namespace

int run(const ir::Module& module, const RunOptions& options) {
    Interpreter interpreter(module, options);
    int status = interpreter.run();
    std::fflush(stdout);
    return status;
}

}  // namespace pasic::interp
