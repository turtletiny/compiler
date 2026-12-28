// Walks the syntax tree once. Every expression gives back its C++ code and its type, so checking the program and
// writing the C++ happen together.
//
// A type of nullptr means "not known". Checks are skipped for those, and the C++ compiler has the final say.

#include "codegen.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <utility>

namespace {

using Kind = Type::Kind;

// ---------- types ----------

TypePtr named(std::string name, std::vector<TypePtr> args = {}) {
    return std::make_shared<const Type>(Type{Kind::Named, std::move(name), std::move(args), {}});
}
TypePtr compound(Kind kind, std::vector<TypePtr> args) {
    return std::make_shared<const Type>(Type{kind, "", std::move(args), {}});
}
TypePtr list_of(TypePtr t) { return compound(Kind::List, {std::move(t)}); }
TypePtr option_of(TypePtr t) { return compound(Kind::Option, {std::move(t)}); }
TypePtr result_of(TypePtr t, TypePtr e) { return compound(Kind::Result, {std::move(t), std::move(e)}); }
TypePtr fn_of(std::vector<TypePtr> params, TypePtr ret) {
    params.push_back(std::move(ret));
    return compound(Kind::Fn, std::move(params));
}

const TypePtr void_t_ = named("void");
const TypePtr bool_t = named("bool");
const TypePtr str_t = named("str");
const TypePtr i32_t = named("i32");
const TypePtr f64_t = named("f64");
// A number literal has one of these until something decides its real type.
const TypePtr int_lit = named("whole number");
const TypePtr float_lit = named("decimal number");

const std::map<std::string, std::string> basic_types{
    {"void", "void"},          {"bool", "bool"},          {"str", "std::string"},    {"i8", "std::int8_t"},
    {"i16", "std::int16_t"},   {"i32", "std::int32_t"},   {"i64", "std::int64_t"},   {"u8", "std::uint8_t"},
    {"u16", "std::uint16_t"},  {"u32", "std::uint32_t"},  {"u64", "std::uint64_t"},  {"f32", "float"},
    {"f64", "double"},         {"whole number", "std::int32_t"}, {"decimal number", "double"}};

bool is_kind(const TypePtr& t, Kind kind) { return t && t->kind == kind; }
bool is_named(const TypePtr& t, std::string_view name) { return is_kind(t, Kind::Named) && t->name == name; }
bool is_optional(const TypePtr& t) { return is_kind(t, Kind::Option) || is_kind(t, Kind::Result); }
bool is_float(const TypePtr& t) { return is_named(t, "f32") || is_named(t, "f64") || t == float_lit; }
bool is_int(const TypePtr& t) {
    return is_kind(t, Kind::Named) && basic_types.contains(t->name) && !is_float(t) && !is_named(t, "void") &&
           !is_named(t, "bool") && !is_named(t, "str");
}
bool is_number(const TypePtr& t) { return is_int(t) || is_float(t); }
bool is_small_int(const TypePtr& t) {
    return is_named(t, "i8") || is_named(t, "i16") || is_named(t, "u8") || is_named(t, "u16");
}
bool is_printable(const TypePtr& t) { return !t || is_number(t) || is_named(t, "bool") || is_named(t, "str"); }

// Turns a literal's type into its default: i32 or f64.
TypePtr settle(const TypePtr& t) { return t == int_lit ? i32_t : t == float_lit ? f64_t : t; }

bool fully_known(const TypePtr& t) { return t && std::ranges::all_of(t->args, fully_known); }

std::string show(const TypePtr& t) {
    if (!t) return "unknown";
    const auto join = [](std::span<const TypePtr> types) {
        std::string out;
        for (const TypePtr& a : types) out += (out.empty() ? "" : ", ") + show(a);
        return out;
    };
    switch (t->kind) {
        case Kind::Named: return t->args.empty() ? t->name : t->name + "<" + join(t->args) + ">";
        case Kind::Option: return "?" + show(t->args[0]);
        case Kind::Result: return "?<" + show(t->args[1]) + ">" + show(t->args[0]);
        case Kind::List: return "[]" + show(t->args[0]);
        case Kind::Fn: {
            const std::span params(t->args.data(), t->args.size() - 1);
            const TypePtr& ret = t->args.back();
            return "fn(" + join(params) + ")" + (is_named(ret, "void") ? "" : " -> " + show(ret));
        }
    }
    std::unreachable();
}

bool same(const TypePtr& a, const TypePtr& b) {
    if (!a || !b || a == b) return true;
    return a->kind == b->kind && a->name == b->name && std::ranges::equal(a->args, b->args, same);
}

// Can a value of type `from` be used where `to` is wanted?
bool fits(const TypePtr& to, const TypePtr& from) {
    if (same(to, from)) return true;
    if (from == int_lit) {
        if (is_int(to)) return true;
    } else if (from == float_lit && is_float(to)) {
        return true;
    }
    if (is_optional(to)) {
        if (is_optional(from) && to->kind == from->kind) {
            return fits(to->args[0], from->args[0]) && (to->kind == Kind::Option || same(to->args[1], from->args[1]));
        }
        return fits(to->args[0], from);  // plain values are wrapped automatically
    }
    return false;
}

// ---------- text ----------

std::string cpp_name(const std::string& name) {
    static const std::set<std::string> reserved{
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
        "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const", "consteval", "constexpr",
        "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete",
        "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
        "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
        "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register", "reinterpret_cast",
        "requires", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct",
        "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename",
        "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
        // names the generated code relies on
        "std", "rt", "app", "stdin", "stdout", "stderr", "errno", "unix", "linux", "NULL", "EOF"};
    return reserved.contains(name) ? name + "_" : name;
}

std::string quoted(const std::string& text, bool is_format) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '\r') out += "\\r";
        else if (c == '"' || c == '\\') out += std::string("\\") + c;
        else if (is_format && (c == '{' || c == '}')) out += std::string(2, c);
        else out += c;
    }
    return out + "\"";
}

// ---------- the generator ----------

struct Code {
    std::string text;
    TypePtr type;
    bool simple = true;  // false if it needs brackets before being used in a bigger expression

    std::string wrapped() const { return simple ? text : "(" + text + ")"; }
};

struct Variable {
    TypePtr type;
    bool mut = false;
    int closure_depth = 0;
};

struct Signature {
    std::vector<TypePtr> params;
    TypePtr ret;
    std::string cpp;
};

class Generator {
public:
    explicit Generator(const Program& program) : program_(program) {
        functions_["read_file"] = {{str_t}, result_of(str_t, str_t), "rt::read_file"};
        functions_["parse_int"] = {{str_t}, result_of(i32_t, str_t), "rt::parse_int"};
        functions_["parse_float"] = {{str_t}, result_of(f64_t, str_t), "rt::parse_float"};
    }

    std::string run() {
        collect();
        std::string out = "// Generated file, don't edit.\n#include \"runtime.hpp\"\n\nnamespace app {\n\n"
                          "using namespace std::string_literals;\n\n";
        out += types();
        for (const FnDecl& f : program_.functions) out += signature(f) + ";\n";
        for (const FnDecl& f : program_.functions) out += "\n" + function(f);
        return out + "\n}  // namespace app\n\n" + entry_point();
    }

private:
    const Program& program_;
    std::map<std::string, const StructDecl*> structs_;
    std::map<std::string, const EnumDecl*> enums_;
    std::map<std::string, const AliasDecl*> aliases_;
    std::map<std::string, std::vector<const EnumDecl*>> variants_;  // variant name -> enums that have it
    std::map<std::string, Signature> functions_;
    std::set<std::string> resolving_;  // aliases being looked up, to catch loops

    std::vector<std::map<std::string, Variable>> scopes_;
    int indent_ = 0;
    int next_temp_ = 1;

    // What `return` and ?^ mean at the moment.
    struct Context {
        TypePtr ret;
        bool infer = false;    // closure without a written return type
        int depth = 0;         // how many closures we are inside
        bool in_lambda = false;  // inside a C++ lambda the user didn't write, where `return` would do the wrong thing
    };
    Context ctx_;

    [[noreturn]] static void fail(Pos pos, const std::string& message) { throw CompileError(pos, message); }

    // ---------- declarations ----------

    void collect() {
        const auto claim = [&](const std::string& name, Pos pos) {
            if (structs_.contains(name) || enums_.contains(name) || aliases_.contains(name) || name == "Map" ||
                name == "Entry") {
                fail(pos, "there is already a type called '" + name + "'");
            }
        };
        for (const AliasDecl& a : program_.aliases) claim(a.name, a.pos), aliases_[a.name] = &a;
        for (const StructDecl& s : program_.structs) claim(s.name, s.pos), structs_[s.name] = &s;
        for (const EnumDecl& e : program_.enums) {
            claim(e.name, e.pos);
            enums_[e.name] = &e;
            for (const Variant& v : e.variants) {
                if (v.name == e.name) fail(v.pos, "a variant can't have the same name as its enum");
                if (v.name == "Some" || v.name == "None" || v.name == "Err") {
                    fail(v.pos, "'" + v.name + "' is already used by optionals");
                }
                variants_[v.name].push_back(&e);
            }
        }
        for (const FnDecl& f : program_.functions) {
            if (functions_.contains(f.name) || f.name == "print") {
                fail(f.pos, "there is already a function called '" + f.name + "'");
            }
            Signature s;
            for (const Param& p : f.params) s.params.push_back(resolve(p.type));
            s.ret = resolve(f.ret, true);
            s.cpp = cpp_name(f.name);
            functions_[f.name] = std::move(s);
        }
    }

    // Replaces aliases and checks that every name exists.
    TypePtr resolve(const TypePtr& t, bool allow_void = false) {
        if (t->kind == Kind::Named) {
            if (const auto it = aliases_.find(t->name); it != aliases_.end()) {
                if (!resolving_.insert(t->name).second) fail(it->second->pos, "this alias refers to itself");
                TypePtr target = resolve(it->second->type, allow_void);
                resolving_.erase(t->name);
                return target;
            }
            if (t->name == "void" && !allow_void) fail(t->pos, "void can only be used as a return type");
            const bool is_map = t->name == "Map";
            if (!is_map && !basic_types.contains(t->name) && !structs_.contains(t->name) && !enums_.contains(t->name)) {
                fail(t->pos, "unknown type '" + t->name + "'");
            }
            if (t->args.size() != (is_map ? 2U : 0U)) {
                fail(t->pos, is_map ? "Map needs two types, like Map<str, i32>" : "'" + t->name + "' isn't generic");
            }
        }
        Type out = *t;
        for (std::size_t i = 0; i < out.args.size(); ++i) {
            const bool void_ok = (t->kind == Kind::Fn && i + 1 == out.args.size()) || (t->kind == Kind::Result && i == 0);
            out.args[i] = resolve(out.args[i], void_ok);
        }
        return std::make_shared<const Type>(std::move(out));
    }

    std::string cpp_type(const TypePtr& t) const {
        switch (t->kind) {
            case Kind::Named: {
                if (t->name == "Map") return std::format("std::map<{}, {}>", cpp_type(t->args[0]), cpp_type(t->args[1]));
                if (t->name == "Entry") {
                    return std::format("rt::Entry<{}, {}>", cpp_type(t->args[0]), cpp_type(t->args[1]));
                }
                const auto it = basic_types.find(t->name);
                return it != basic_types.end() ? it->second : cpp_name(t->name);
            }
            case Kind::Option: return "std::optional<" + cpp_type(t->args[0]) + ">";
            case Kind::Result: return std::format("std::expected<{}, {}>", cpp_type(t->args[0]), cpp_type(t->args[1]));
            case Kind::List: return "std::vector<" + cpp_type(t->args[0]) + ">";
            case Kind::Fn: {
                std::string params;
                for (std::size_t i = 0; i + 1 < t->args.size(); ++i) params += (i ? ", " : "") + param_type(t->args[i]);
                return std::format("std::function<{}({})>", cpp_type(t->args.back()), params);
            }
        }
        std::unreachable();
    }

    // Small values are copied into functions, everything else is passed by reference.
    std::string param_type(const TypePtr& t) const {
        if (!t) return "const auto&";
        const bool small = is_kind(t, Kind::Named) && basic_types.contains(t->name) && t->name != "str";
        return small ? cpp_type(t) : "const " + cpp_type(t) + "&";
    }

    const std::vector<Variant>& variants_of(const TypePtr& t) const { return enums_.at(t->name)->variants; }

    // User types stored directly inside `t`. Lists and maps don't count, because they keep their items elsewhere.
    void stored_types(const TypePtr& t, const std::function<void(const std::string&)>& visit) const {
        if (is_optional(t)) {
            for (const TypePtr& a : t->args) stored_types(a, visit);
        } else if (t->kind == Kind::Named && (structs_.contains(t->name) || enums_.contains(t->name))) {
            visit(t->name);
        }
    }

    bool contains(const std::string& outer, const std::string& target, std::set<std::string>& seen) {
        if (outer == target) return true;
        if (!seen.insert(outer).second) return false;
        bool found = false;
        const auto check = [&](const std::vector<Param>& fields) {
            for (const Param& f : fields) {
                stored_types(resolve(f.type), [&](const std::string& n) { found = found || contains(n, target, seen); });
            }
        };
        if (const auto it = structs_.find(outer); it != structs_.end()) check(it->second->fields);
        if (const auto it = enums_.find(outer); it != enums_.end()) {
            for (const Variant& v : it->second->variants) check(v.fields);
        }
        return found;
    }

    // A field that leads back to its own enum is stored through a shared_ptr, because a value can't contain itself.
    bool is_boxed(const std::string& enum_name, const TypePtr& field) {
        std::set<std::string> seen;
        return field->kind == Kind::Named && (structs_.contains(field->name) || enums_.contains(field->name)) &&
               contains(field->name, enum_name, seen);
    }

    std::string types() {
        std::string out;
        for (const auto& [name, _] : structs_) out += "struct " + cpp_name(name) + ";\n";
        for (const auto& [name, _] : enums_) out += "struct " + cpp_name(name) + ";\n";
        if (!out.empty()) out += "\n";

        // C++ needs a type to be finished before another one can store it, so write the stored ones first.
        std::map<std::string, bool> done;  // false while still being written
        const std::function<void(const std::string&, Pos)> emit = [&](const std::string& name, Pos used_at) {
            if (const auto it = done.find(name); it != done.end()) {
                if (!it->second) fail(used_at, "'" + name + "' contains itself. Use an enum or a list here");
                return;
            }
            done[name] = false;
            const auto need = [&](const Param& f) {
                stored_types(resolve(f.type), [&](const std::string& n) { emit(n, f.pos); });
            };
            if (const auto it = structs_.find(name); it != structs_.end()) {
                for (const Param& f : it->second->fields) need(f);
                std::string body;
                for (const Param& f : it->second->fields) {
                    body += std::format("    {} {};\n", cpp_type(resolve(f.type)), cpp_name(f.name));
                }
                const std::string cpp = cpp_name(name);
                out += std::format("struct {0} {{\n{1}    bool operator==(const {0}&) const = default;\n}};\n\n", cpp, body);
            } else {
                out += enum_type(*enums_.at(name), need);
            }
            done[name] = true;
        };
        for (const StructDecl& s : program_.structs) emit(s.name, s.pos);
        for (const EnumDecl& e : program_.enums) emit(e.name, e.pos);
        return out;
    }

    std::string enum_type(const EnumDecl& e, const std::function<void(const Param&)>& need) {
        std::string body;
        std::string names;
        bool has_box = false;
        for (const Variant& v : e.variants) {
            for (const Param& f : v.fields) {
                if (is_boxed(e.name, resolve(f.type))) has_box = true;
                else need(f);
            }
        }
        for (const Variant& v : e.variants) {
            const std::string cpp = cpp_name(v.name);
            names += (names.empty() ? "" : ", ") + cpp;
            body += "    struct " + cpp + " {";
            for (const Param& f : v.fields) {
                const TypePtr t = resolve(f.type);
                const std::string stored =
                    is_boxed(e.name, t) ? "std::shared_ptr<const " + cpp_type(t) + ">" : cpp_type(t);
                body += std::format(" {} {};", stored, cpp_name(f.name));
            }
            // Comparing boxed fields would compare addresses, so those enums don't get ==.
            if (!has_box) body += " bool operator==(const " + cpp + "&) const = default;";
            body += " };\n";
        }
        body += "    std::variant<" + names + "> v;\n";
        if (!has_box) body += "    bool operator==(const " + cpp_name(e.name) + "&) const = default;\n";
        return "struct " + cpp_name(e.name) + " {\n" + body + "};\n\n";
    }

    // ---------- functions ----------

    std::string signature(const FnDecl& f) {
        const Signature& s = functions_.at(f.name);
        std::string params;
        for (std::size_t i = 0; i < f.params.size(); ++i) {
            params += (i ? ", " : "") + param_type(s.params[i]) + " " + cpp_name(f.params[i].name);
        }
        return std::format("{} {}({})", cpp_type(s.ret), s.cpp, params);
    }

    std::string function(const FnDecl& f) {
        const Signature& s = functions_.at(f.name);
        ctx_ = {.ret = s.ret};
        next_temp_ = 1;
        scopes_.assign(1, {});
        for (std::size_t i = 0; i < f.params.size(); ++i) declare(f.params[i].name, {s.params[i]}, f.params[i].pos);
        return signature(f) + " " + body(nullptr, f.block, f.pos) + "\n";
    }

    // The { } of a function or closure. Uses ctx_.ret.
    std::string body(const ExprPtr& expr, const Block& block, Pos pos) {
        if (expr) {
            Code value = expression(*expr, ctx_.ret);
            if (ctx_.infer) ctx_.ret = settle(value.type);
            else if (!(is_named(ctx_.ret, "void"))) require(ctx_.ret, value.type, expr->pos);
            const bool result_void = is_kind(ctx_.ret, Kind::Result) && is_named(ctx_.ret->args[0], "void");
            if (result_void && is_named(value.type, "void")) return "{ " + value.text + "; return {}; }";
            if (is_named(ctx_.ret, "void")) return "{ " + value.text + "; }";
            return "{ return " + value.text + "; }";
        }
        std::string end;
        if (!always_returns(block)) {
            if (is_kind(ctx_.ret, Kind::Result) && is_named(ctx_.ret->args[0], "void")) {
                end = "return {};";
            } else if (!ctx_.infer && !is_named(ctx_.ret, "void")) {
                fail(pos, "this can reach its end without returning a " + show(ctx_.ret));
            }
        }
        std::string out = statements(block, "", end);
        if (ctx_.infer && !ctx_.ret) ctx_.ret = void_t_;
        return out;
    }

    static bool always_returns(const Block& block) { return std::ranges::any_of(block, returns); }

    static bool returns(const Stmt& s) {
        if (std::holds_alternative<Return>(s.node)) return true;
        if (const auto* i = std::get_if<If>(&s.node)) {
            return i->otherwise && always_returns(i->then) && always_returns(*i->otherwise);
        }
        if (const auto* e = std::get_if<ExprStmt>(&s.node)) {
            const auto* m = std::get_if<Match>(&e->expr->node);
            return m && std::ranges::all_of(m->arms, [](const Arm& a) { return !a.expr && always_returns(a.block); });
        }
        return false;
    }

    std::string entry_point() {
        const auto it = std::ranges::find(program_.functions, "main", &FnDecl::name);
        if (it == program_.functions.end()) fail({}, "the program needs a main function: fn main() { }");
        const TypePtr& ret = functions_.at("main").ret;
        if (!it->params.empty()) fail(it->pos, "main can't take parameters yet");
        if (is_named(ret, "void")) return "int main() { app::main(); }\n";
        if (!same(ret, result_of(void_t_, str_t))) fail(it->pos, "main must return nothing or ?<str>void");
        return "int main() {\n    if (const auto result = app::main(); !result) {\n"
               "        std::println(stderr, \"error: {}\", result.error());\n        return 1;\n    }\n}\n";
    }

    // ---------- variables ----------

    void declare(const std::string& name, Variable v, Pos pos) {
        if (name == "_") return;
        for (const auto& scope : scopes_) {
            if (scope.contains(name)) fail(pos, "there is already a variable called '" + name + "' here");
        }
        if (functions_.contains(name) || name == "print") {
            fail(pos, "'" + name + "' is already the name of a function");
        }
        v.type = settle(v.type);
        v.closure_depth = ctx_.depth;
        scopes_.back()[name] = std::move(v);
    }

    const Variable* find(const std::string& name) const {
        for (const auto& scope : scopes_) {
            if (const auto it = scope.find(name); it != scope.end()) return &it->second;
        }
        return nullptr;
    }

    // Follows a.b.c back to a, and checks that a may be changed.
    void require_mut(const Expr& e) {
        if (const auto* f = std::get_if<Field>(&e.node)) return require_mut(*f->object);
        const auto* n = std::get_if<Name>(&e.node);
        if (!n) fail(e.pos, "this can't be changed, because it isn't stored in a variable");
        const Variable* v = find(n->name);
        if (v && !v->mut) fail(e.pos, "'" + n->name + "' can't be changed. Declare it with mut to allow that");
        if (!v) fail(e.pos, "there is no variable called '" + n->name + "'");
    }

    static void require(const TypePtr& wanted, const TypePtr& got, Pos pos) {
        if (!fits(wanted, got)) fail(pos, "expected " + show(wanted) + " but this is " + show(got));
    }

    // ---------- statements ----------

    std::string pad() const { return std::string(static_cast<std::size_t>(indent_) * 4, ' '); }
    std::string temp() { return "tmp" + std::to_string(next_temp_++) + "_"; }

    // `first` is an extra line at the start, `last` one at the end.
    std::string statements(const Block& block, const std::string& first = "", const std::string& last = "") {
        std::string out = "{\n";
        ++indent_;
        scopes_.emplace_back();
        if (!first.empty()) out += pad() + first + "\n";
        for (const Stmt& s : block) out += pad() + statement(s) + "\n";
        if (!last.empty()) out += pad() + last + "\n";
        scopes_.pop_back();
        --indent_;
        return out + pad() + "}";
    }

    std::string statement(const Stmt& s) {
        return std::visit([&](const auto& node) { return emit(node, s.pos); }, s.node);
    }

    std::string emit(const Let& s, Pos pos) {
        const TypePtr declared = s.type ? resolve(s.type) : nullptr;
        const bool literal_int = !declared && std::holds_alternative<IntLit>(s.value->node);
        const Code value = expression(*s.value, literal_int ? i32_t : declared);
        require(declared, value.type, s.value->pos);
        if (is_named(value.type, "void")) fail(s.value->pos, "this doesn't give a value");
        if (!declared) {
            if (is_kind(value.type, Kind::Fn)) {
                const bool literal = std::holds_alternative<Closure>(s.value->node);
                fail(pos, literal ? "write a named closure like this: fn " + s.name + "|...| := ...;"
                                  : "'" + s.name + "' holds a function, so write its type: " + s.name + ": " +
                                        show(value.type) + " = ...;");
            }
            if (value.type && !fully_known(value.type)) {
                fail(pos, "can't work out the type of '" + s.name + "'. Write it out: " + s.name + ": type = ...;");
            }
        }
        declare(s.name, {declared ? declared : value.type, s.mut}, pos);
        const std::string type = declared ? cpp_type(declared) : "auto";
        if (s.name == "_") return "static_cast<void>(" + value.text + ");";
        return std::format("{}{} {} = {};", s.mut ? "" : "const ", type, cpp_name(s.name), value.text);
    }

    std::string emit(const NamedClosure& s, Pos pos) {
        const Closure& c = std::get<Closure>(s.closure->node);
        for (const Param& p : c.params) {
            if (!p.type) fail(p.pos, "a named closure needs the type of '" + p.name + "'");
        }
        const Code value = closure(c, nullptr, pos);
        declare(s.name, {value.type}, pos);
        return "const auto " + cpp_name(s.name) + " = " + value.text + ";";
    }

    std::string emit(const Assign& s, Pos) {
        if (!std::holds_alternative<Name>(s.target->node) && !std::holds_alternative<Field>(s.target->node)) {
            fail(s.target->pos, "only variables and their fields can be assigned to");
        }
        require_mut(*s.target);
        const Code target = expression(*s.target);
        const Code value = expression(*s.value, target.type);
        require(target.type, value.type, s.value->pos);
        return target.text + " = " + value.text + ";";
    }

    std::string emit(const Return& s, Pos pos) {
        if (ctx_.infer) {
            Code value = s.value ? expression(*s.value, ctx_.ret) : Code{"", void_t_};
            if (!ctx_.ret) ctx_.ret = settle(value.type);
            require(ctx_.ret, value.type, pos);
            return value.text.empty() ? "return;" : "return " + value.text + ";";
        }
        const bool result_void = is_kind(ctx_.ret, Kind::Result) && is_named(ctx_.ret->args[0], "void");
        if (!s.value) {
            if (result_void) return "return {};";
            if (!is_named(ctx_.ret, "void")) fail(pos, "expected a " + show(ctx_.ret) + " to return");
            return "return;";
        }
        if (is_named(ctx_.ret, "void")) fail(pos, "this function doesn't return anything");
        const Code value = expression(*s.value, ctx_.ret);
        if (result_void && is_named(value.type, "void")) fail(pos, "write this call on its own line, then `return;`");
        require(ctx_.ret, value.type, s.value->pos);
        return "return " + value.text + ";";
    }

    std::string emit(const ExprStmt& s, Pos pos) {
        if (const auto* m = std::get_if<Match>(&s.expr->node)) return match_statement(*m, pos);
        const Code value = expression(*s.expr);
        if (is_kind(value.type, Kind::Result)) {
            fail(pos, "this can fail and the result is ignored. Handle it, or pass the error on with ?^");
        }
        const bool is_call = std::holds_alternative<Call>(s.expr->node) || std::holds_alternative<Unwrap>(s.expr->node);
        if (!is_call) fail(pos, "this value isn't used");
        return value.text + ";";
    }

    std::string emit(const If& s, Pos) {
        std::string out;
        scopes_.emplace_back();
        if (s.bind.empty()) {
            const Code cond = expression(*s.cond, bool_t);
            require(bool_t, cond.type, s.cond->pos);
            out = "if (" + cond.text + ") " + statements(s.then);
        } else {
            const Code value = expression(*s.cond);
            if (value.type && !is_optional(value.type)) {
                fail(s.cond->pos, "?= needs an optional, but this is " + show(value.type));
            }
            if (is_kind(value.type, Kind::Result) && is_named(value.type->args[0], "void")) {
                fail(s.cond->pos, "this has no value to store. Use match instead");
            }
            const std::string t = temp();
            declare(s.bind, {value.type ? value.type->args[0] : nullptr}, s.cond->pos);
            const std::string bind = s.bind == "_" ? "" : "const auto& " + cpp_name(s.bind) + " = *" + t + ";";
            out = "if (const auto " + t + " = " + value.text + ") " + statements(s.then, bind);
        }
        scopes_.pop_back();  // the bound name doesn't exist in the else
        if (s.otherwise) {
            const bool else_if = s.otherwise->size() == 1 && std::holds_alternative<If>(s.otherwise->front().node);
            out += " else " + (else_if ? statement(s.otherwise->front()) : statements(*s.otherwise));
        }
        return out;
    }

    std::string emit(const For& s, Pos pos) {
        const Code list = expression(*s.list);
        if (list.type && !is_kind(list.type, Kind::List)) {
            fail(s.list->pos, "for needs a list, but this is " + show(list.type));
        }
        scopes_.emplace_back();
        declare(s.var, {list.type ? list.type->args[0] : nullptr}, pos);
        const std::string var = s.var == "_" ? "[[maybe_unused]] const auto& " + temp() : "const auto& " + cpp_name(s.var);
        std::string out = "for (" + var + " : " + list.text + ") " + statements(s.body);
        scopes_.pop_back();
        return out;
    }

    // ---------- expressions ----------

    // `wanted` is the type the surrounding code expects, or nullptr. It helps to choose types, but isn't enforced here.
    Code expression(const Expr& e, TypePtr wanted = nullptr) {  // by value: ctx_.ret is often passed in, and closures replace it
        return std::visit([&](const auto& node) { return value(node, wanted, e.pos); }, e.node);
    }

    Code value(const IntLit& e, const TypePtr& wanted, Pos pos) {
        static const std::map<std::string, std::string> limits{
            {"i8", "127"}, {"i16", "32767"}, {"i32", "2147483647"}, {"u8", "255"}, {"u16", "65535"}, {"u32", "4294967295"}};
        const auto it = is_int(wanted) ? limits.find(wanted->name) : limits.end();
        const std::string limit = it != limits.end() ? it->second : "9223372036854775807";
        if (e.text.size() > limit.size() || (e.text.size() == limit.size() && e.text > limit)) {
            fail(pos, "this number is too big" + (it != limits.end() ? " for " + show(wanted) : ""));
        }
        return {e.text, int_lit};
    }
    Code value(const FloatLit& e, const TypePtr& wanted, Pos) {
        return {e.text + (is_named(wanted, "f32") ? "f" : ""), float_lit};
    }
    Code value(const BoolLit& e, const TypePtr&, Pos) { return {e.value ? "true" : "false", bool_t}; }

    Code value(const StrLit& e, const TypePtr&, Pos) {
        const bool plain = std::ranges::none_of(e.parts, [](const StrPart& p) { return p.expr != nullptr; });
        if (plain) return {quoted(e.parts.empty() ? "" : e.parts[0].text, false) + "s", str_t};
        return {"std::format(" + format_arguments(e) + ")", str_t};
    }

    // "a {b}" becomes: "a {}", b
    std::string format_arguments(const StrLit& e) {
        std::string format = "\"";
        std::string args;
        for (const StrPart& p : e.parts) {
            if (!p.expr) {
                const std::string text = quoted(p.text, true);
                format += text.substr(1, text.size() - 2);
                continue;
            }
            const Code c = expression(*p.expr);
            if (!is_printable(c.type)) fail(p.expr->pos, "can't print a " + show(c.type));
            format += "{}";
            args += ", " + c.text;
        }
        return format + "\"" + args;
    }

    Code value(const Name& e, const TypePtr& wanted, Pos pos) {
        if (const Variable* v = find(e.name)) {
            if (v->mut && v->closure_depth < ctx_.depth) {
                fail(pos, "a closure can't use '" + e.name + "', because it is mut");
            }
            return {cpp_name(e.name), v->type};
        }
        if (const auto it = functions_.find(e.name); it != functions_.end()) {
            return {it->second.cpp, fn_of(it->second.params, it->second.ret)};
        }
        if (e.name == "None") {
            if (is_kind(wanted, Kind::Result)) fail(pos, "use Err(...) here, because this is " + show(wanted));
            if (is_kind(wanted, Kind::Option)) return {cpp_type(wanted) + "{}", wanted};
            return {"std::nullopt", option_of(nullptr)};
        }
        if (variants_.contains(e.name)) return variant(pick_enum(e.name, wanted, pos), e.name, {}, pos);
        if (e.name == "print") fail(pos, "print can't be passed around yet. Wrap it: |x| print(x)");
        if (structs_.contains(e.name) || enums_.contains(e.name)) fail(pos, "'" + e.name + "' is a type, not a value");
        fail(pos, "unknown name '" + e.name + "'");
    }

    Code value(const Unary& e, const TypePtr& wanted, Pos pos) {
        if (e.op == "-" && is_int(wanted) && wanted->name[0] == 'u') fail(pos, show(wanted) + " can't be negative");
        const Code c = expression(*e.operand, wanted);
        const bool ok = !c.type || (e.op == "!" ? is_named(c.type, "bool") : e.op == "~" ? is_int(c.type) : is_number(c.type));
        if (!ok) fail(pos, "'" + e.op + "' doesn't work on " + show(c.type));
        // The space stops - -x from becoming --x.
        const std::string text = e.op + (c.text.starts_with(e.op) ? " " : "") + c.wrapped();
        if (is_small_int(c.type)) return {"static_cast<" + cpp_type(c.type) + ">(" + text + ")", c.type};
        return {text, c.type};
    }

    Code value(const Binary& e, const TypePtr& wanted, Pos pos) {
        if (e.op == "??") return fallback(e, wanted);

        static const std::map<std::string, std::string> renamed{{"&", "&&"}, {"|", "||"}, {"~&", "&"}, {"~|", "|"}, {"~^", "^"}};
        const auto it = renamed.find(e.op);
        const std::string op = it == renamed.end() ? e.op : it->second;
        const bool logical = e.op == "&" || e.op == "|";
        const bool compares = e.op == "==" || e.op == "!=" || e.op == "<" || e.op == ">" || e.op == "<=" || e.op == ">=";

        // A bare variant such as `d == North` takes its enum from the other side.
        const TypePtr hint = compares || logical ? nullptr : wanted;
        const Code left = expression(*e.left, hint);
        const Code right = expression(*e.right, compares ? left.type : hint);
        const std::string text = left.wrapped() + " " + op + " " + right.wrapped();

        for (const auto& [side, expr] : {std::pair{&left, &e.left}, std::pair{&right, &e.right}}) {
            if (!side->type) continue;
            const TypePtr& t = side->type;
            if (logical) {
                if (!is_named(t, "bool")) {
                    fail((*expr)->pos, "'" + e.op + "' needs a bool, but this is " + show(t) +
                                           (is_int(t) ? ". Use '~" + e.op + "' for bitwise" : ""));
                }
            } else if (e.op == "==" || e.op == "!=") {
                if (is_kind(t, Kind::Fn)) fail((*expr)->pos, "functions can't be compared");
            } else {
                const bool int_only = e.op == "%" || e.op == "<<" || e.op == ">>" || e.op[0] == '~';
                const bool str_ok = compares || e.op == "+";
                if (!(int_only ? is_int(t) : is_number(t) || (str_ok && is_named(t, "str")))) {
                    fail((*expr)->pos, "'" + e.op + "' doesn't work on " + show(t));
                }
            }
        }
        if (logical) return {text, bool_t, false};
        if (!fits(left.type, right.type) && !fits(right.type, left.type)) {
            fail(pos, "'" + e.op + "' has " + show(left.type) + " on the left but " + show(right.type) + " on the right");
        }
        if (compares) return {text, bool_t, false};
        // If only one side is a literal, the other side decides the type.
        const TypePtr type = left.type == int_lit || left.type == float_lit ? right.type : left.type;
        if (is_small_int(type)) return {"static_cast<" + cpp_type(type) + ">(" + text + ")", type};
        return {text, type, false};
    }

    Code fallback(const Binary& e, const TypePtr& wanted) {
        const Code left = expression(*e.left, wanted && !is_optional(wanted) ? option_of(wanted) : nullptr);
        if (left.type && !is_optional(left.type)) {
            fail(e.left->pos, "?? needs an optional on the left, but this is " + show(left.type));
        }
        const TypePtr inner = left.type ? left.type->args[0] : nullptr;
        const bool cheap = std::holds_alternative<IntLit>(e.right->node) || std::holds_alternative<FloatLit>(e.right->node) ||
                           std::holds_alternative<BoolLit>(e.right->node) || std::holds_alternative<Name>(e.right->node);
        const Context saved = ctx_;
        ctx_.in_lambda = ctx_.in_lambda || !cheap;
        const Code right = expression(*e.right, inner);
        ctx_ = saved;
        require(inner, right.type, e.right->pos);
        const TypePtr type = inner ? inner : right.type;
        if (cheap) return {left.wrapped() + ".value_or(" + right.text + ")", type};
        // Wrapped in a lambda so it only runs when it's needed.
        return {"rt::value_or_else(" + left.text + ", [&] { return " + right.text + "; })", type};
    }

    Code value(const Unwrap& e, const TypePtr&, Pos pos) {
        const Code c = expression(*e.operand);
        if (c.type && !is_optional(c.type)) fail(pos, "?^ needs an optional, but this is " + show(c.type));
        if (ctx_.in_lambda) fail(pos, "?^ can't be used here yet. Unwrap the value on its own line first");
        if (ctx_.infer) fail(pos, "?^ needs a closure with a written return type: fn name|...| -> ?type");
        if (!is_optional(ctx_.ret)) fail(pos, "?^ needs this function to return an optional, such as ?T or ?<E>T");
        if (c.type && c.type->kind != ctx_.ret->kind) {
            fail(pos, c.type->kind == Kind::Option ? "this has no error to pass on. Add one first: .or_err(...)?^"
                                                   : "this function returns " + show(ctx_.ret) + ", which can't hold an error");
        }
        if (is_kind(c.type, Kind::Result) && !same(c.type->args[1], ctx_.ret->args[1])) {
            fail(pos, "this error is " + show(c.type->args[1]) + ", but the function returns " + show(ctx_.ret));
        }
        return {"RT_UNWRAP(" + c.text + ")", c.type ? c.type->args[0] : nullptr};
    }

    Code value(const ListLit& e, const TypePtr& wanted, Pos pos) {
        TypePtr item = is_kind(wanted, Kind::List) ? wanted->args[0] : nullptr;
        std::string items;
        for (const ExprPtr& x : e.items) {
            const Code c = expression(*x, item);
            if (!item) item = settle(c.type);
            require(item, c.type, x->pos);
            items += (items.empty() ? "" : ", ") + c.text;
        }
        if (!fully_known(item)) fail(pos, "can't work out the type of this list. Write it out: name: []type = ...;");
        return {"std::vector<" + cpp_type(item) + ">{" + items + "}", list_of(item)};
    }

    Code value(const IfExpr& e, const TypePtr& wanted, Pos) {
        const Code cond = expression(*e.cond, bool_t);
        require(bool_t, cond.type, e.cond->pos);
        const Code then = expression(*e.then, wanted);
        const Code otherwise = expression(*e.otherwise, wanted ? wanted : then.type);
        const TypePtr type = wanted && !is_named(wanted, "void") ? wanted
                             : fits(then.type, otherwise.type)  ? then.type
                                                                 : otherwise.type;
        require(type, then.type, e.then->pos);
        require(type, otherwise.type, e.otherwise->pos);
        const bool convert = is_optional(type) || is_kind(type, Kind::Fn);  // both sides must be the same C++ type
        const auto side = [&](const Code& c) { return convert ? cpp_type(type) + "(" + c.text + ")" : c.wrapped(); };
        if (convert && !fully_known(type)) fail(e.then->pos, "can't work out the type of this. Write it out");
        return {cond.wrapped() + " ? " + side(then) + " : " + side(otherwise), type, false};
    }

    Code value(const Closure& e, const TypePtr& wanted, Pos pos) { return closure(e, wanted, pos); }

    Code closure(const Closure& c, const TypePtr& wanted, Pos pos) {
        const bool known = is_kind(wanted, Kind::Fn);
        if (known && wanted->args.size() - 1 != c.params.size()) {
            fail(pos, std::format("this closure should take {} parameter(s), not {}", wanted->args.size() - 1, c.params.size()));
        }
        const Context saved = ctx_;
        // The wanted return type may be only partly known, like the ?T of .and_then(). Then the body decides.
        const TypePtr expected = known ? wanted->args.back() : nullptr;
        ctx_ = {.ret = c.ret ? resolve(c.ret, true) : fully_known(expected) ? expected : nullptr, .depth = saved.depth + 1};
        ctx_.infer = !ctx_.ret;
        scopes_.emplace_back();
        std::vector<TypePtr> types;
        std::string params;
        for (std::size_t i = 0; i < c.params.size(); ++i) {
            const Param& p = c.params[i];
            TypePtr t = p.type ? resolve(p.type) : known ? wanted->args[i] : nullptr;
            if (!t && !known) fail(p.pos, "can't work out the type of '" + p.name + "'. Write it: |" + p.name + ": type|");
            if (known && !same(wanted->args[i], t)) {
                fail(p.pos, "'" + p.name + "' should be " + show(wanted->args[i]) + ", not " + show(t));
            }
            declare(p.name, {t}, p.pos);
            params += (i ? ", " : "") + param_type(t) + (p.name == "_" ? "" : " " + cpp_name(p.name));
            types.push_back(std::move(t));
        }
        const bool written = !ctx_.infer;
        const std::string code = body(c.expr, c.block, pos);
        TypePtr ret = ctx_.ret;
        if (!fully_known(ret)) fail(pos, "can't work out what this closure returns. Use a named closure with a return type");
        require(expected, ret, pos);
        scopes_.pop_back();
        ctx_ = saved;
        const std::string arrow = written && !is_named(ret, "void") ? " -> " + cpp_type(ret) : "";
        return {"[=](" + params + ")" + arrow + " " + code, fn_of(std::move(types), std::move(ret))};
    }

    Code value(const Field& e, const TypePtr&, Pos pos) {
        if (const auto* n = std::get_if<Name>(&e.object->node); n && !find(n->name)) {
            if (enums_.contains(n->name)) return variant(named(n->name), e.name, {}, pos);
        }
        const Code object = expression(*e.object);
        const std::string text = object.wrapped() + "." + cpp_name(e.name);
        if (!object.type) return {text, nullptr};
        if (const TypePtr t = field_type(object.type, e.name)) return {text, t};
        if (is_optional(object.type)) {
            fail(pos, "this is " + show(object.type) + ", so there might be no value. Unwrap it before using ." + e.name);
        }
        fail(pos, show(object.type) + " has no field called '" + e.name + "'");
    }

    TypePtr field_type(const TypePtr& object, const std::string& name) {
        if (is_named(object, "Entry")) {
            return name == "key" ? object->args[0] : name == "value" ? object->args[1] : nullptr;
        }
        if (!is_kind(object, Kind::Named) || !structs_.contains(object->name)) return nullptr;
        for (const Param& f : structs_.at(object->name)->fields) {
            if (f.name == name) return resolve(f.type);
        }
        return nullptr;
    }

    // ---------- calls ----------

    static void positional(const std::vector<Arg>& args) {
        for (const Arg& a : args) {
            if (!a.name.empty()) fail(a.pos, "only struct fields are named when calling");
        }
    }

    std::string arguments(const std::string& what, const std::vector<TypePtr>& params, const std::vector<Arg>& args, Pos pos) {
        positional(args);
        if (args.size() != params.size()) {
            fail(pos, std::format("{} takes {} argument(s), but got {}", what, params.size(), args.size()));
        }
        std::string out;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const Code c = expression(*args[i].value, params[i]);
            require(params[i], c.type, args[i].value->pos);
            out += (i ? ", " : "") + c.text;
        }
        return out;
    }

    Code value(const Call& e, const TypePtr& wanted, Pos pos) {
        if (const auto* n = std::get_if<Name>(&e.callee->node); n && !find(n->name)) {
            const Pos at = e.callee->pos;
            if (n->name == "print") return print(e, pos);
            if (n->name == "Some" || n->name == "Err") return wrap(n->name, e, wanted, pos);
            if (structs_.contains(n->name)) {
                if (variants_.contains(n->name) && !is_named(wanted, n->name)) {
                    const bool wants_enum = is_kind(wanted, Kind::Named) && enums_.contains(wanted->name);
                    if (!wants_enum) {
                        fail(at, "'" + n->name + "' is both a struct and a variant. For the variant, write " +
                                     variants_.at(n->name)[0]->name + "." + n->name);
                    }
                } else {
                    return construct(*structs_.at(n->name), e.args, pos);
                }
            }
            if (variants_.contains(n->name)) return variant(pick_enum(n->name, wanted, at), n->name, e.args, pos);
        }
        if (const auto* f = std::get_if<Field>(&e.callee->node)) {
            const auto* n = std::get_if<Name>(&f->object->node);
            if (n && enums_.contains(n->name)) return variant(named(n->name), f->name, e.args, pos);
            if (n && n->name == "Map" && f->name == "new") {
                if (!is_named(wanted, "Map")) fail(pos, "write the type of this map: name: Map<str, i32> = Map.new();");
                arguments("Map.new", {}, e.args, pos);
                return {cpp_type(wanted) + "{}", wanted};
            }
            return method(*f, e, e.callee->pos);
        }
        const Code callee = expression(*e.callee);
        if (!callee.type) fail(pos, "can't work out what is being called here");
        if (!is_kind(callee.type, Kind::Fn)) fail(pos, "this is " + show(callee.type) + ", not a function");
        const std::vector<TypePtr> params(callee.type->args.begin(), callee.type->args.end() - 1);
        const auto* n = std::get_if<Name>(&e.callee->node);
        const std::string args = arguments(n ? "'" + n->name + "'" : "this", params, e.args, pos);
        return {callee.wrapped() + "(" + args + ")", callee.type->args.back()};
    }

    Code print(const Call& e, Pos pos) {
        positional(e.args);
        if (e.args.size() != 1) fail(pos, "print takes one argument");
        const Expr& arg = *e.args[0].value;
        if (const auto* s = std::get_if<StrLit>(&arg.node)) return {"std::println(" + format_arguments(*s) + ")", void_t_};
        const Code c = expression(arg);
        if (!is_printable(c.type)) fail(arg.pos, "can't print a " + show(c.type));
        return {"std::println(\"{}\", " + c.text + ")", void_t_};
    }

    // Some(x) and Err(x)
    Code wrap(const std::string& name, const Call& e, const TypePtr& wanted, Pos pos) {
        positional(e.args);
        if (e.args.size() != 1) fail(pos, name + " takes one argument");
        const Expr& arg = *e.args[0].value;
        if (name == "Err") {
            if (is_kind(wanted, Kind::Option)) fail(pos, show(wanted) + " can't hold an error. Use None, or change it to ?<E>T");
            const TypePtr error = is_kind(wanted, Kind::Result) ? wanted->args[1] : nullptr;
            const Code c = expression(arg, error);
            require(error, c.type, arg.pos);
            const TypePtr type = error ? error : settle(c.type);
            if (!fully_known(type)) fail(pos, "can't work out the type of this error");
            return {"std::unexpected<" + cpp_type(type) + ">(" + c.text + ")", result_of(nullptr, type)};
        }
        const TypePtr inner = is_optional(wanted) ? wanted->args[0] : nullptr;
        const Code c = expression(arg, inner);
        require(inner, c.type, arg.pos);
        if (is_optional(wanted)) return {cpp_type(wanted) + "(" + c.text + ")", wanted};
        const TypePtr type = settle(c.type);
        if (!fully_known(type)) fail(pos, "can't work out the type of this");
        return {cpp_type(option_of(type)) + "(" + c.text + ")", option_of(type)};
    }

    Code construct(const StructDecl& s, const std::vector<Arg>& args, Pos pos) {
        for (const Arg& a : args) {
            if (a.name.empty()) fail(a.pos, "name each field: " + s.name + "(" + s.fields[0].name + ": ...)");
            if (std::ranges::count(args, a.name, &Arg::name) > 1) fail(a.pos, "'" + a.name + "' is given twice");
            if (!std::ranges::contains(s.fields, a.name, &Param::name)) {
                fail(a.pos, s.name + " has no field called '" + a.name + "'");
            }
        }
        std::string out;
        for (const Param& f : s.fields) {
            const auto it = std::ranges::find(args, f.name, &Arg::name);
            if (it == args.end()) fail(pos, "'" + f.name + "' is missing");
            const TypePtr t = resolve(f.type);
            const Code c = expression(*it->value, t);
            require(t, c.type, it->value->pos);
            out += (out.empty() ? "." : ", .") + cpp_name(f.name) + " = " + c.text;
        }
        return {cpp_name(s.name) + "{" + out + "}", named(s.name)};
    }

    // Decides which enum a bare variant name belongs to.
    TypePtr pick_enum(const std::string& name, TypePtr wanted, Pos pos) const {
        while (is_optional(wanted)) wanted = wanted->args[0];
        const auto& owners = variants_.at(name);
        for (const EnumDecl* e : owners) {
            if (is_named(wanted, e->name)) return named(e->name);
        }
        if (owners.size() == 1) return named(owners[0]->name);
        std::string choices;
        for (const EnumDecl* e : owners) choices += (choices.empty() ? "" : " or ") + e->name + "." + name;
        fail(pos, "which one is this: " + choices + "?");
    }

    Code variant(const TypePtr& type, const std::string& name, const std::vector<Arg>& args, Pos pos) {
        const auto& all = variants_of(type);
        const auto it = std::ranges::find(all, name, &Variant::name);
        if (it == all.end()) fail(pos, type->name + " has no variant " + name);
        positional(args);
        if (args.size() != it->fields.size()) {
            fail(pos, std::format("{} takes {} value(s), but got {}", name, it->fields.size(), args.size()));
        }
        std::string values;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const TypePtr t = resolve(it->fields[i].type);
            const Code c = expression(*args[i].value, t);
            require(t, c.type, args[i].value->pos);
            values += (i ? ", " : "") +
                      (is_boxed(type->name, t) ? "std::make_shared<const " + cpp_type(t) + ">(" + c.text + ")" : c.text);
        }
        const std::string e = cpp_name(type->name);
        return {e + "{" + e + "::" + cpp_name(name) + "{" + values + "}}", type};
    }

    // ---------- methods ----------

    Code method(const Field& f, const Call& e, Pos pos) {
        const Code self = expression(*f.object);
        const TypePtr& t = self.type;
        const std::string& name = f.name;
        if (!t) fail(pos, "can't work out the type that ." + name + "() is called on");

        // A field that holds a function.
        if (const TypePtr field = field_type(t, name); is_kind(field, Kind::Fn)) {
            const std::vector<TypePtr> params(field->args.begin(), field->args.end() - 1);
            return {self.wrapped() + "." + cpp_name(name) + "(" + arguments("'" + name + "'", params, e.args, pos) + ")",
                    field->args.back()};
        }

        positional(e.args);
        std::vector<Code> args;
        const auto call = [&](TypePtr result) {
            if (args.size() != e.args.size()) {
                fail(pos, std::format(".{}() takes {} argument(s), but got {}", name, args.size(), e.args.size()));
            }
            std::string text = "rt::" + name + "(" + self.text;
            for (const Code& a : args) text += ", " + a.text;
            return Code{text + ")", std::move(result)};
        };
        // Reads the next argument, giving it the type it should have.
        const auto arg = [&](const TypePtr& wanted) -> TypePtr {
            if (args.size() >= e.args.size()) fail(pos, "." + name + "() needs more arguments");
            const Expr& x = *e.args[args.size()].value;
            Code c = expression(x, wanted);
            require(wanted, c.type, x.pos);
            args.push_back(std::move(c));
            return args.back().type;
        };
        // Reads a function argument and gives back what it returns.
        const auto fn_arg = [&](std::vector<TypePtr> params, TypePtr ret) {
            return settle(arg(fn_of(std::move(params), std::move(ret)))->args.back());
        };

        if (is_optional(t)) {
            const TypePtr& item = t->args[0];
            const bool option = t->kind == Kind::Option;
            const auto with = [&](TypePtr v) { return option ? option_of(std::move(v)) : result_of(std::move(v), t->args[1]); };
            if (name == "is_some" || name == "is_none") return call(bool_t);
            if (name == "map") {
                const TypePtr out = fn_arg({item}, nullptr);
                if (is_named(out, "void")) fail(pos, "this function gives nothing back. Use `if x ?= ...` instead of .map()");
                return call(with(out));
            }
            if (name == "and_then") return call(fn_arg({item}, with(nullptr)));
            if (name == "or_err" && option) {
                const TypePtr error = settle(arg(nullptr));
                return call(result_of(item, error));
            }
        }
        if (is_kind(t, Kind::List)) {
            const TypePtr& item = t->args[0];
            if (name == "len" || name == "count") {
                Code c = call(i32_t);
                return {"rt::len(" + self.text + ")", c.type};
            }
            if (name == "first" || name == "last") return call(option_of(item));
            if (name == "sum") {
                if (!is_number(item)) fail(pos, "can't add up a " + show(t));
                return call(item);
            }
            if (name == "take") return arg(i32_t), call(t);
            if (name == "filter") return fn_arg({item}, bool_t), call(t);
            if (name == "each") return fn_arg({item}, nullptr), call(void_t_);
            if (name == "map") {
                const TypePtr out = fn_arg({item}, nullptr);
                if (is_named(out, "void")) fail(pos, "this function gives nothing back. Use .each() instead of .map()");
                return call(list_of(out));
            }
            if (name == "sort_by" || name == "max_by" || name == "min_by") {
                const TypePtr key = fn_arg({item}, nullptr);
                if (!is_number(key) && !is_named(key, "str")) fail(pos, "can't sort by a " + show(key));
                return call(name == "sort_by" ? t : option_of(item));
            }
            if (name == "fold") {
                const TypePtr total = settle(arg(nullptr));
                if (!fully_known(total)) fail(pos, "can't work out the type of the starting value");
                fn_arg({total, item}, total);
                args[0].text = cpp_type(total) + "(" + args[0].text + ")";
                return call(total);
            }
            if (name == "push") return require_mut(*f.object), arg(item), call(void_t_);
        }
        if (is_named(t, "Map")) {
            const TypePtr& key = t->args[0];
            const TypePtr& item = t->args[1];
            if (name == "len") return call(i32_t);
            if (name == "get") return arg(key), call(option_of(item));
            if (name == "set") return require_mut(*f.object), arg(key), arg(item), call(void_t_);
            if (name == "entries") return call(list_of(named("Entry", {key, item})));
        }
        if (is_named(t, "str")) {
            if (name == "len") return call(i32_t);
            if (name == "lower" || name == "upper") return call(str_t);
            if (name == "lines") return call(list_of(str_t));
            if (name == "split") return arg(str_t), call(list_of(str_t));
        }
        fail(pos, show(t) + " has no method called '" + name + "'");
    }

    // ---------- match ----------

    // Checks the patterns: right names, nothing missing, nothing unreachable.
    void check_patterns(const Match& m, const TypePtr& t) {
        std::vector<std::pair<std::string, std::size_t>> cases;  // variant name, number of values
        if (is_optional(t)) {
            cases.emplace_back("Some", 1);
            if (t->kind == Kind::Option) cases.emplace_back("None", 0);
            else cases.emplace_back("Err", 1);
            if (is_named(t->args[0], "void")) fail(m.subject->pos, "can't match on " + show(t) + " yet, because Some has no value");
        } else {
            for (const Variant& v : variants_of(t)) cases.emplace_back(v.name, v.fields.size());
        }
        std::set<std::string> seen;
        bool everything = false;
        for (const Arm& a : m.arms) {
            const Pattern& p = a.pattern;
            if (everything) fail(p.pos, "this can never run, because the case above matches everything");
            if (p.kind != Pattern::Kind::Variant) {
                everything = true;
                continue;
            }
            const auto it = std::ranges::find(cases, p.name, &std::pair<std::string, std::size_t>::first);
            if (it == cases.end() || (!p.enum_name.empty() && !is_named(t, p.enum_name))) {
                fail(p.pos, show(t) + " has no variant " + (p.enum_name.empty() ? "" : p.enum_name + ".") + p.name);
            }
            if (it->second != p.binds.size()) {
                fail(p.pos, std::format("{} holds {} value(s), but this names {}", p.name, it->second, p.binds.size()));
            }
            if (!seen.insert(p.name).second) fail(p.pos, p.name + " is already handled above");
        }
        if (everything) return;
        std::string missing;
        for (const auto& [name, _] : cases) {
            if (!seen.contains(name)) missing += (missing.empty() ? "" : ", ") + name;
        }
        if (!missing.empty()) fail(m.subject->pos, "this match doesn't handle: " + missing);
    }

    Code match_subject(const Match& m) {
        Code subject = expression(*m.subject);
        const bool ok = is_optional(subject.type) || (is_kind(subject.type, Kind::Named) && enums_.contains(subject.type->name));
        if (!ok) fail(m.subject->pos, "match needs an enum or an optional, but this is " + show(subject.type));
        check_patterns(m, subject.type);
        return subject;
    }

    // Declares the names in `Rect(w, h)` and returns the C++ that reads them from `source`.
    std::string bind_fields(const Pattern& p, const TypePtr& t, const std::string& source) {
        std::string out;
        const Variant& v = *std::ranges::find(variants_of(t), p.name, &Variant::name);
        for (std::size_t i = 0; i < p.binds.size(); ++i) {
            if (p.binds[i] == "_") continue;
            const TypePtr field = resolve(v.fields[i].type);
            declare(p.binds[i], {field}, p.pos);
            out += std::format("const auto& {} = {}{}{}; ", cpp_name(p.binds[i]), is_boxed(t->name, field) ? "*" : "", source,
                               cpp_name(v.fields[i].name));
        }
        return out;
    }

    static bool uses_values(const Pattern& p) {
        return std::ranges::any_of(p.binds, [](const std::string& b) { return b != "_"; });
    }

    // match used as a value: std::visit with one lambda per case
    Code value(const Match& m, const TypePtr& wanted, Pos) {
        const Code subject = match_subject(m);
        const TypePtr& t = subject.type;
        const Context saved = ctx_;
        ctx_.in_lambda = true;

        TypePtr type = is_named(wanted, "void") ? nullptr : wanted;
        struct Case { std::string param, setup; Code code; };
        std::vector<Case> cases;
        for (const Arm& a : m.arms) {
            if (!a.expr) fail(a.pattern.pos, "a match that gives a value can't use { } yet");
            const Pattern& p = a.pattern;
            Case c;
            scopes_.emplace_back();
            if (is_optional(t)) {
                if (p.kind != Pattern::Kind::Variant) fail(p.pos, "write out both cases when matching an optional");
                if (!p.binds.empty()) {
                    declare(p.binds[0], {t->args[p.name == "Err" ? 1 : 0]}, p.pos);
                    c.param = "const auto&" + (p.binds[0] == "_" ? "" : " " + cpp_name(p.binds[0]));
                }
            } else if (p.kind == Pattern::Kind::Variant) {
                const std::string arg = uses_values(p) ? temp() : "";
                c.param = "const " + cpp_name(t->name) + "::" + cpp_name(p.name) + "&" + (arg.empty() ? "" : " " + arg);
                c.setup = bind_fields(p, t, arg + ".");
            } else if (p.kind == Pattern::Kind::Bind) {
                const std::string arg = temp();
                declare(p.name, {t}, p.pos);
                c.param = "const auto& " + arg;
                c.setup = "const " + cpp_type(t) + " " + cpp_name(p.name) + "{" + arg + "}; ";
            } else {
                c.param = "const auto&";
            }
            c.code = expression(*a.expr, type);
            if (!type) type = settle(c.code.type);
            require(type, c.code.type, a.expr->pos);
            scopes_.pop_back();
            cases.push_back(std::move(c));
        }
        ctx_ = saved;
        if (!fully_known(type)) fail(m.subject->pos, "can't work out the type of this match. Write it out");

        const auto lambda = [&](const Case& c) {
            const bool nothing = is_named(type, "void");
            return "[&](" + c.param + ")" + (nothing ? "" : " -> " + cpp_type(type)) + " { " + c.setup +
                   (nothing ? "" : "return ") + c.code.text + "; }";
        };
        const std::string inner = pad() + "    ";
        if (is_optional(t)) {
            const std::size_t some = m.arms[0].pattern.name == "Some" ? 0 : 1;
            return {"rt::match(" + subject.text + ",\n" + inner + lambda(cases[some]) + ",\n" + inner + lambda(cases[1 - some]) + ")",
                    type};
        }
        std::string out = "std::visit(rt::overloaded{\n";
        for (const Case& c : cases) out += inner + lambda(c) + ",\n";
        return {out + pad() + "}, " + subject.wrapped() + ".v)", type};
    }

    // match used as a statement: an if / else chain, so `return` inside a case leaves the function
    std::string match_statement(const Match& m, Pos) {
        const Code subject = match_subject(m);
        const TypePtr& t = subject.type;
        const std::string whole = temp();
        std::string out = "{\n";
        ++indent_;
        out += pad() + "const auto& " + whole + " = " + subject.text + ";\n" + pad();
        bool all_return = true;
        for (std::size_t i = 0; i < m.arms.size(); ++i) {
            const Arm& a = m.arms[i];
            const Pattern& p = a.pattern;
            scopes_.emplace_back();
            std::string test;
            std::string setup;
            if (p.kind == Pattern::Kind::Bind) {
                declare(p.name, {t}, p.pos);
                setup = "const auto& " + cpp_name(p.name) + " = " + whole + ";";
            } else if (p.kind == Pattern::Kind::Variant && is_optional(t)) {
                test = p.name == "Some" ? whole : "!" + whole;
                if (uses_values(p)) {
                    const bool some = p.name == "Some";
                    declare(p.binds[0], {t->args[some ? 0 : 1]}, p.pos);
                    setup = "const auto& " + cpp_name(p.binds[0]) + " = " + (some ? "*" + whole : whole + ".error()") + ";";
                }
            } else if (p.kind == Pattern::Kind::Variant) {
                const std::string variant = cpp_name(t->name) + "::" + cpp_name(p.name);
                if (uses_values(p)) {
                    const std::string ptr = temp();
                    test = "const auto* " + ptr + " = std::get_if<" + variant + ">(&" + whole + ".v)";
                    setup = bind_fields(p, t, ptr + "->");
                } else {
                    test = "std::holds_alternative<" + variant + ">(" + whole + ".v)";
                }
            }
            while (setup.ends_with(' ')) setup.pop_back();
            out += i ? " else " : "";
            out += test.empty() ? "" : "if (" + test + ") ";
            if (a.expr) {
                const Code c = expression(*a.expr);
                if (is_kind(c.type, Kind::Result)) fail(a.expr->pos, "this can fail and the result is ignored");
                out += statements({}, setup, c.text + ";");
                all_return = false;
            } else {
                out += statements(a.block, setup);
                all_return = all_return && always_returns(a.block);
            }
            scopes_.pop_back();
        }
        if (all_return) out += "\n" + pad() + "std::unreachable();";
        --indent_;
        return out + "\n" + pad() + "}";
    }
};

}  // namespace

std::string generate(const Program& program) { return Generator(program).run(); }
