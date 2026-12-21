#pragma once
// The syntax tree. Each kind of node is a small struct, and Expr / Stmt hold one of them in a std::variant.

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

struct Pos {
    int line = 1;
    int col = 1;
};

struct CompileError : std::runtime_error {
    Pos pos;
    CompileError(Pos p, const std::string& message) : std::runtime_error(message), pos(p) {}
};

// ---------- types ----------

struct Type;
using TypePtr = std::shared_ptr<const Type>;  // nullptr means "not known"

struct Type {
    enum class Kind {
        Named,   // i32, str, Shape, Map<K, V>   args = generic arguments
        Option,  // ?T                           args = {T}
        Result,  // ?<E>T                        args = {T, E}
        List,    // []T                          args = {T}
        Fn,      // fn(A, B) -> R                args = {A, B, R}
    };
    Kind kind;
    std::string name;
    std::vector<TypePtr> args;
    Pos pos;
};

// ---------- expressions ----------

struct Expr;
struct Stmt;
using ExprPtr = std::unique_ptr<Expr>;
using Block = std::vector<Stmt>;

struct Param {
    std::string name;
    TypePtr type;  // nullptr when a closure leaves it out
    Pos pos;
};

struct IntLit { std::string text; };
struct FloatLit { std::string text; };
struct BoolLit { bool value; };

// "a {b} c" is stored as text "a ", expression b, text " c"
struct StrPart {
    std::string text;
    ExprPtr expr;  // nullptr for plain text
};
struct StrLit { std::vector<StrPart> parts; };

struct Name { std::string name; };
struct Unary { std::string op; ExprPtr operand; };
struct Binary { std::string op; ExprPtr left, right; };
struct Field { ExprPtr object; std::string name; };
struct Unwrap { ExprPtr operand; };  // x?^
struct ListLit { std::vector<ExprPtr> items; };
struct IfExpr { ExprPtr cond, then, otherwise; };

struct Arg {
    std::string name;  // empty when positional
    ExprPtr value;
    Pos pos;
};
struct Call { ExprPtr callee; std::vector<Arg> args; };

struct Closure {
    std::vector<Param> params;
    TypePtr ret;  // nullptr means inferred
    ExprPtr expr;  // either expr is set, or block is used
    Block block;
};

struct Pattern {
    enum class Kind { Variant, Bind, Wildcard };
    Kind kind;
    std::string enum_name;  // only for Shape.Circle(r)
    std::string name;
    std::vector<std::string> binds;
    Pos pos;
};
struct Arm {
    Pattern pattern;
    ExprPtr expr;  // either expr is set, or block is used
    Block block;
};
struct Match { ExprPtr subject; std::vector<Arm> arms; };

struct Expr {
    Pos pos;
    std::variant<IntLit, FloatLit, BoolLit, StrLit, Name, Unary, Binary, Field, Unwrap, ListLit, IfExpr, Call,
                 Closure, Match>
        node;
};

// ---------- statements ----------

struct Let { std::string name; bool mut; TypePtr type; ExprPtr value; };
struct NamedClosure { std::string name; ExprPtr closure; };
struct Assign { ExprPtr target, value; };
struct Return { ExprPtr value; };  // nullptr for a plain `return;`
struct ExprStmt { ExprPtr expr; };
struct If {
    std::string bind;  // set for `if bind ?= cond`
    ExprPtr cond;
    Block then;
    std::optional<Block> otherwise;
};
struct For { std::string var; ExprPtr list; Block body; };

struct Stmt {
    Pos pos;
    std::variant<Let, NamedClosure, Assign, Return, ExprStmt, If, For> node;
};

// ---------- top level ----------

struct FnDecl {
    std::string name;
    std::vector<Param> params;
    TypePtr ret;
    ExprPtr expr;  // either expr is set, or block is used
    Block block;
    Pos pos;
};
struct StructDecl { std::string name; std::vector<Param> fields; Pos pos; };
struct Variant { std::string name; std::vector<Param> fields; Pos pos; };
struct EnumDecl { std::string name; std::vector<Variant> variants; Pos pos; };
struct AliasDecl { std::string name; TypePtr type; Pos pos; };

struct Program {
    std::vector<FnDecl> functions;
    std::vector<StructDecl> structs;
    std::vector<EnumDecl> enums;
    std::vector<AliasDecl> aliases;
};
