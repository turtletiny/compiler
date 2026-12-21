#pragma once
#include "ast.hpp"

#include <string_view>

struct Token {
    enum class Kind { Ident, Keyword, Int, Float, String, Symbol, End };
    Kind kind;
    std::string text;  // for String: the raw text between the quotes
    Pos pos;
};

std::vector<Token> lex(std::string_view source, Pos start = {});
