#pragma once
#include "ast.hpp"

#include <string_view>

Program parse(std::string_view source);
