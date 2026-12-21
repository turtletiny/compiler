#include "lexer.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace {

constexpr std::array keywords{"fn", "struct", "enum", "alias", "mut", "return", "if", "else", "for",
                              "in", "match", "true", "false", "using"};

// Longest first. `>>` and `||` are left out on purpose: `Map<str, []Pair<A, B>>` and `|| expr` need them as two
// tokens. The parser joins `>` `>` back into a shift.
constexpr std::array symbols{":=", "?=", "??", "?^", "->", "=>", "==", "!=", "<=", ">=", "<<", "~&", "~|", "~^",
                             "(",  ")",  "{",  "}",  "[",  "]",  "<",  ">",  "|",  "&",  "!",  "~",  "+",  "-",
                             "*",  "/",  "%",  "=",  ".",  ",",  ":",  ";",  "?"};

bool is_digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
bool is_word(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }

class Lexer {
public:
    Lexer(std::string_view source, Pos start) : src_(source), pos_(start) {}

    std::vector<Token> run() {
        std::vector<Token> tokens;
        while (true) {
            skip_space();
            const Pos start = pos_;
            if (at_end()) {
                tokens.push_back({Token::Kind::End, "end of file", start});
                return tokens;
            }
            tokens.push_back(next(start));
        }
    }

private:
    std::string_view src_;
    std::size_t i_ = 0;
    Pos pos_;

    bool at_end() const { return i_ >= src_.size(); }
    char peek(std::size_t ahead = 0) const { return i_ + ahead < src_.size() ? src_[i_ + ahead] : '\0'; }

    char advance() {
        const char c = src_[i_++];
        if (c == '\n') {
            ++pos_.line;
            pos_.col = 1;
        } else {
            ++pos_.col;
        }
        return c;
    }

    void skip_space() {
        while (!at_end()) {
            if (std::isspace(static_cast<unsigned char>(peek())) != 0) {
                advance();
            } else if (peek() == '/' && peek(1) == '/') {
                while (!at_end() && peek() != '\n') advance();
            } else {
                return;
            }
        }
    }

    Token next(Pos start) {
        if (is_digit(peek())) return number(start);
        if (peek() == '"') return string(start);
        if (is_word(peek())) {
            std::string text;
            while (is_word(peek())) text += advance();
            const bool keyword = std::ranges::contains(keywords, text);
            return {keyword ? Token::Kind::Keyword : Token::Kind::Ident, text, start};
        }
        for (const std::string_view symbol : symbols) {
            if (src_.substr(i_).starts_with(symbol)) {
                for (std::size_t n = 0; n < symbol.size(); ++n) advance();
                return {Token::Kind::Symbol, std::string(symbol), start};
            }
        }
        throw CompileError(start, std::string("unexpected character '") + peek() + "'");
    }

    Token number(Pos start) {
        std::string text;
        while (is_digit(peek())) text += advance();
        const bool is_float = peek() == '.' && is_digit(peek(1));
        if (is_float) {
            text += advance();
            while (is_digit(peek())) text += advance();
        } else if (text.size() > 1 && text[0] == '0') {
            throw CompileError(start, "a whole number can't start with 0");  // C++ would read it as octal
        }
        if (is_word(peek())) throw CompileError(pos_, "unexpected letter after a number");
        return {is_float ? Token::Kind::Float : Token::Kind::Int, text, start};
    }

    // Finds the closing quote. A quote inside { } belongs to the expression there, not to this string.
    Token string(Pos start) {
        advance();
        std::string text;
        int depth = 0;
        bool nested = false;
        while (true) {
            if (at_end() || peek() == '\n') throw CompileError(start, "this string is never closed");
            const char c = peek();
            if (c == '\\') {
                text += advance();
                if (at_end()) continue;
                text += advance();
                continue;
            }
            if (c == '"') {
                if (depth == 0) break;
                nested = !nested;
            } else if (!nested && c == '{') {
                ++depth;
            } else if (!nested && c == '}' && depth > 0) {
                --depth;
            }
            text += advance();
        }
        advance();
        return {Token::Kind::String, text, start};
    }
};

}  // namespace

std::vector<Token> lex(std::string_view source, Pos start) { return Lexer(source, start).run(); }
