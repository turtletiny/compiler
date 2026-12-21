// A recursive descent parser: one function per piece of grammar.

#include "parser.hpp"

#include "lexer.hpp"

#include <cctype>
#include <map>

namespace {

using Kind = Token::Kind;

bool is_capital(const std::string& name) { return std::isupper(static_cast<unsigned char>(name[0])) != 0; }

// Higher binds tighter.
int precedence(const std::string& op) {
    static const std::map<std::string, int> table{
        {"|", 1},  {"&", 2},  {"==", 3}, {"!=", 3}, {"<", 3},  {">", 3},  {"<=", 3}, {">=", 3}, {"??", 4}, {"~|", 5},
        {"~^", 6}, {"~&", 7}, {"<<", 8}, {">>", 8}, {"+", 9},  {"-", 9},  {"*", 10}, {"/", 10}, {"%", 10}};
    const auto it = table.find(op);
    return it == table.end() ? 0 : it->second;
}

class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

    Program program() {
        Program out;
        while (peek().kind != Kind::End) {
            if (is("fn")) {
                out.functions.push_back(function());
            } else if (is("struct")) {
                const Pos pos = take().pos;
                std::string name = type_name("struct");
                out.structs.push_back({std::move(name), fields("{", "}"), pos});
            } else if (is("enum")) {
                out.enums.push_back(enumeration());
            } else if (is("alias")) {
                const Pos pos = take().pos;
                std::string name = type_name("alias");
                expect("=");
                TypePtr target = type();
                expect(";");
                out.aliases.push_back({std::move(name), std::move(target), pos});
            } else {
                fail("expected fn, struct, enum or alias, but found '" + peek().text + "'");
            }
        }
        return out;
    }

    // Used for the { } parts of a string.
    ExprPtr lone_expression() {
        ExprPtr e = expression();
        if (peek().kind != Kind::End) fail("unexpected '" + peek().text + "' inside { }");
        return e;
    }

private:
    std::vector<Token> tokens_;
    std::size_t i_ = 0;

    // ---------- helpers ----------

    const Token& peek(std::size_t ahead = 0) const { return tokens_[std::min(i_ + ahead, tokens_.size() - 1)]; }
    Token take() {
        Token t = peek();
        if (i_ + 1 < tokens_.size()) ++i_;
        return t;
    }
    bool is(std::string_view text, std::size_t ahead = 0) const {
        const Token& t = peek(ahead);
        return (t.kind == Kind::Symbol || t.kind == Kind::Keyword) && t.text == text;
    }
    bool accept(std::string_view text) {
        if (!is(text)) return false;
        take();
        return true;
    }
    [[noreturn]] void fail(const std::string& message) const { throw CompileError(peek().pos, message); }
    Token expect(std::string_view text) {
        if (!is(text)) fail("expected '" + std::string(text) + "' but found '" + peek().text + "'");
        return take();
    }
    std::string ident(const std::string& what) {
        if (peek().kind != Kind::Ident) fail("expected " + what + " but found '" + peek().text + "'");
        return take().text;
    }
    std::string variable(const std::string& what) {
        const Pos pos = peek().pos;
        std::string name = ident(what);
        if (is_capital(name)) throw CompileError(pos, "'" + name + "' must start with a lowercase letter or _");
        return name;
    }
    std::string type_name(const std::string& what) {
        const Pos pos = peek().pos;
        std::string name = ident("the name of the " + what);
        if (!is_capital(name)) throw CompileError(pos, "'" + name + "' must start with a capital letter");
        return name;
    }
    template <class T>
    static ExprPtr make(Pos pos, T node) {
        return std::make_unique<Expr>(Expr{pos, std::move(node)});
    }

    // ---------- types ----------

    TypePtr type() {
        const Pos pos = peek().pos;
        const auto build = [&](Type::Kind kind, std::string name, std::vector<TypePtr> args) {
            return std::make_shared<const Type>(Type{kind, std::move(name), std::move(args), pos});
        };
        if (accept("??")) return build(Type::Kind::Option, "", {build(Type::Kind::Option, "", {type()})});
        if (accept("?")) {
            if (!accept("<")) return build(Type::Kind::Option, "", {type()});
            TypePtr error = type();
            expect(">");
            TypePtr value = type();
            return build(Type::Kind::Result, "", {std::move(value), std::move(error)});
        }
        if (accept("[")) {
            expect("]");
            return build(Type::Kind::List, "", {type()});
        }
        if (is("*")) fail("pointer types aren't supported yet");
        if (accept("fn")) {
            std::vector<TypePtr> args;
            expect("(");
            while (!is(")")) {
                args.push_back(type());
                if (!accept(",")) break;
            }
            expect(")");
            args.push_back(accept("->") ? type() : build(Type::Kind::Named, "void", {}));
            return build(Type::Kind::Fn, "", std::move(args));
        }
        std::string name = ident("a type");
        std::vector<TypePtr> args;
        if (accept("<")) {
            do args.push_back(type());
            while (accept(","));
            expect(">");
        }
        return build(Type::Kind::Named, std::move(name), std::move(args));
    }

    // ---------- top level ----------

    std::vector<Param> fields(std::string_view open, std::string_view close) {
        std::vector<Param> out;
        expect(open);
        while (!is(close)) {
            const Pos pos = peek().pos;
            std::string name = variable("a name");
            for (const Param& p : out) {
                if (p.name == name) throw CompileError(pos, "'" + name + "' is used twice");
            }
            expect(":");
            out.push_back({std::move(name), type(), pos});
            if (!accept(",")) break;
        }
        expect(close);
        return out;
    }

    EnumDecl enumeration() {
        EnumDecl out;
        out.pos = take().pos;
        out.name = type_name("enum");
        expect("{");
        while (!is("}")) {
            const Pos pos = peek().pos;
            std::string name = type_name("variant");
            for (const Variant& v : out.variants) {
                if (v.name == name) throw CompileError(pos, "variant '" + name + "' is used twice");
            }
            out.variants.push_back({std::move(name), is("(") ? fields("(", ")") : std::vector<Param>{}, pos});
            if (!accept(",")) break;
        }
        expect("}");
        if (out.variants.empty()) throw CompileError(out.pos, "an enum needs at least one variant");
        return out;
    }

    FnDecl function() {
        FnDecl out;
        out.pos = expect("fn").pos;
        out.name = variable("a function name");
        if (is("|")) fail("closures can only be declared inside a function. Use ( ) here");
        if (is("<")) fail("generic functions aren't supported yet");
        out.params = fields("(", ")");
        if (accept("->")) out.ret = type();
        else out.ret = std::make_shared<const Type>(Type{Type::Kind::Named, "void", {}, out.pos});
        if (is(":=")) fail("functions write their return type and use '='. ':=' is for closures");
        if (accept("=")) {
            out.expr = expression();
            expect(";");
        } else {
            out.block = block();
        }
        return out;
    }

    // ---------- statements ----------

    Block block() {
        Block out;
        expect("{");
        while (!is("}")) {
            if (peek().kind == Kind::End) fail("expected '}' but the file ended");
            out.push_back(statement());
        }
        expect("}");
        return out;
    }

    Stmt statement() {
        const Pos pos = peek().pos;
        if (is("using")) fail("'using' and allocators aren't supported yet");
        if (is("if")) return {pos, if_statement()};
        if (accept("for")) {
            std::string var = variable("a variable name");
            expect("in");
            ExprPtr list = expression();
            return {pos, For{std::move(var), std::move(list), block()}};
        }
        if (is("match")) {
            ExprPtr e = expression();
            if (!is("}")) accept(";");
            return {pos, ExprStmt{std::move(e)}};
        }
        if (is("fn")) return named_closure();
        if (accept("return")) {
            ExprPtr value = is(";") ? nullptr : expression();
            expect(";");
            return {pos, Return{std::move(value)}};
        }
        const bool mut = accept("mut");
        if (mut || (peek().kind == Kind::Ident && (is(":=", 1) || is(":", 1)))) {
            std::string name = variable("a variable name");
            TypePtr declared;
            if (!accept(":=")) {
                expect(":");
                declared = type();
                expect("=");
            }
            ExprPtr value = expression();
            expect(";");
            return {pos, Let{std::move(name), mut, std::move(declared), std::move(value)}};
        }
        ExprPtr e = expression();
        if (is("?=")) fail("'?=' is only allowed in an if");
        if (accept("=")) {
            ExprPtr value = expression();
            expect(";");
            return {pos, Assign{std::move(e), std::move(value)}};
        }
        expect(";");
        return {pos, ExprStmt{std::move(e)}};
    }

    If if_statement() {
        expect("if");
        If out;
        if (peek().kind == Kind::Ident && is("?=", 1)) {
            out.bind = variable("a variable name");
            expect("?=");
        }
        out.cond = expression();
        if (is("=>")) fail("an 'if' that gives a value has to be used, for example: x := if ... => ... else => ...;");
        out.then = block();
        if (accept("else")) {
            Block otherwise;
            if (is("if")) {
                const Pos pos = peek().pos;
                otherwise.push_back({pos, if_statement()});
            } else {
                otherwise = block();
            }
            out.otherwise = std::move(otherwise);
        }
        return out;
    }

    Stmt named_closure() {
        const Pos pos = expect("fn").pos;
        std::string name = variable("a closure name");
        if (is("(")) fail("functions inside functions aren't supported yet. Use a closure: fn " + name + "|...|");
        Closure c;
        c.params = closure_params();
        if (accept("->")) c.ret = type();
        if (is("{")) {
            if (!c.ret) c.ret = std::make_shared<const Type>(Type{Type::Kind::Named, "void", {}, pos});
            c.block = block();
        } else {
            expect(c.ret ? "=" : ":=");
            c.expr = expression();
            expect(";");
        }
        return {pos, NamedClosure{std::move(name), make(pos, std::move(c))}};
    }

    // ---------- expressions ----------

    ExprPtr expression(int min_precedence = 1) {
        ExprPtr left = unary();
        while (peek().kind == Kind::Symbol) {
            std::string op = peek().text;
            const bool shift = op == ">" && is(">", 1) && peek().pos.line == peek(1).pos.line &&
                               peek().pos.col + 1 == peek(1).pos.col;
            if (shift) op = ">>";
            const int p = precedence(op);
            if (p == 0 || p < min_precedence) break;
            const Pos pos = take().pos;
            if (shift) take();
            ExprPtr right = expression(p + 1);
            left = make(pos, Binary{std::move(op), std::move(left), std::move(right)});
            if (p == 3 && precedence(peek().text) == 3) fail("comparisons can't be chained. Join them with &");
        }
        return left;
    }

    ExprPtr unary() {
        if (is("!") || is("~") || is("-")) {
            const Token op = take();
            return make(op.pos, Unary{op.text, unary()});
        }
        return postfix(primary());
    }

    ExprPtr postfix(ExprPtr e) {
        while (true) {
            const Pos pos = peek().pos;
            if (accept(".")) {
                e = make(pos, Field{std::move(e), ident("a name after '.'")});
            } else if (accept("?^")) {
                e = make(pos, Unwrap{std::move(e)});
            } else if (is("(")) {
                e = make(pos, Call{std::move(e), arguments()});
            } else {
                return e;
            }
        }
    }

    std::vector<Arg> arguments() {
        std::vector<Arg> out;
        expect("(");
        while (!is(")")) {
            const Pos pos = peek().pos;
            std::string name;
            if (peek().kind == Kind::Ident && is(":", 1)) {
                name = take().text;
                take();
            }
            out.push_back({std::move(name), expression(), pos});
            if (!accept(",")) break;
        }
        expect(")");
        return out;
    }

    std::vector<Param> closure_params() {
        std::vector<Param> out;
        expect("|");
        while (!is("|")) {
            const Pos pos = peek().pos;
            std::string name = variable("a parameter name");
            TypePtr declared = accept(":") ? type() : nullptr;
            out.push_back({std::move(name), std::move(declared), pos});
            if (!accept(",")) break;
        }
        expect("|");
        return out;
    }

    ExprPtr primary() {
        const Token t = peek();
        if (t.kind == Kind::Int) return take(), make(t.pos, IntLit{t.text});
        if (t.kind == Kind::Float) return take(), make(t.pos, FloatLit{t.text});
        if (t.kind == Kind::String) return take(), make(t.pos, string_parts(t));
        if (t.kind == Kind::Ident) return take(), make(t.pos, Name{t.text});
        if (is("true") || is("false")) return take(), make(t.pos, BoolLit{t.text == "true"});
        if (accept("(")) {
            ExprPtr e = expression();
            expect(")");
            return e;
        }
        if (accept("[")) {
            ListLit list;
            while (!is("]")) {
                list.items.push_back(expression());
                if (!accept(",")) break;
            }
            expect("]");
            return make(t.pos, std::move(list));
        }
        if (is("|")) {
            Closure c;
            c.params = closure_params();
            if (is("{")) c.block = block();
            else c.expr = expression();
            return make(t.pos, std::move(c));
        }
        if (accept("if")) {
            ExprPtr cond = expression();
            expect("=>");
            ExprPtr then = expression();
            expect("else");
            ExprPtr otherwise;
            if (is("if")) {
                otherwise = expression();
            } else {
                expect("=>");
                otherwise = expression();
            }
            return make(t.pos, IfExpr{std::move(cond), std::move(then), std::move(otherwise)});
        }
        if (accept("match")) return match(t.pos);
        fail("expected a value but found '" + t.text + "'");
    }

    ExprPtr match(Pos pos) {
        Match out;
        out.subject = expression();
        expect("{");
        while (!is("}")) {
            Arm arm;
            arm.pattern = pattern();
            expect("=>");
            if (is("{")) arm.block = block();
            else arm.expr = expression();
            const bool was_block = !arm.expr;
            out.arms.push_back(std::move(arm));
            if (!accept(",") && !was_block) break;
        }
        expect("}");
        if (out.arms.empty()) throw CompileError(pos, "this match has no cases");
        return make(pos, std::move(out));
    }

    Pattern pattern() {
        Pattern p;
        p.pos = peek().pos;
        p.name = ident("a pattern");
        if (p.name == "_") {
            p.kind = Pattern::Kind::Wildcard;
            return p;
        }
        if (!is_capital(p.name)) {
            p.kind = Pattern::Kind::Bind;
            return p;
        }
        p.kind = Pattern::Kind::Variant;
        if (accept(".")) {
            p.enum_name = p.name;
            p.name = type_name("variant");
        }
        if (accept("(")) {
            while (!is(")")) {
                p.binds.push_back(variable("a variable name"));
                if (!accept(",")) break;
            }
            expect(")");
        }
        return p;
    }

    // Splits "a {b} c" into parts and parses the expressions.
    static StrLit string_parts(const Token& token) {
        StrLit out;
        std::string text;
        const std::string& raw = token.text;
        const auto pos_at = [&](std::size_t i) { return Pos{token.pos.line, token.pos.col + 1 + static_cast<int>(i)}; };
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\') {
                const char c = raw[++i];
                switch (c) {
                    case 'n': text += '\n'; break;
                    case 't': text += '\t'; break;
                    case 'r': text += '\r'; break;
                    case '"': case '\\': case '{': case '}': text += c; break;
                    default: throw CompileError(pos_at(i - 1), std::string("unknown escape '\\") + c + "'");
                }
            } else if (raw[i] == '{') {
                const std::size_t start = i + 1;
                bool nested = false;
                int depth = 1;
                for (++i; i < raw.size(); ++i) {
                    if (raw[i] == '\\') { ++i; continue; }
                    if (raw[i] == '"') nested = !nested;
                    else if (!nested && raw[i] == '{') ++depth;
                    else if (!nested && raw[i] == '}' && --depth == 0) break;
                }
                if (i >= raw.size()) throw CompileError(pos_at(start - 1), "this { is never closed. Use \\{ for a plain {");
                if (!text.empty()) out.parts.push_back({std::exchange(text, {}), nullptr});
                Parser inner(lex(std::string_view(raw).substr(start, i - start), pos_at(start)));
                out.parts.push_back({"", inner.lone_expression()});
            } else {
                text += raw[i];
            }
        }
        if (!text.empty()) out.parts.push_back({std::move(text), nullptr});
        return out;
    }
};

}  // namespace

Program parse(std::string_view source) { return Parser(lex(source)).program(); }
