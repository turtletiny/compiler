#pragma once
#include "ast.hpp"

// Checks the program and returns it as C++ source. Throws CompileError if something is wrong.
std::string generate(const Program& program);
