#include "codegen.hpp"
#include "parser.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <print>
#include <sstream>

namespace {

void report(const std::string& path, const std::string& source, const CompileError& error) {
    std::println(stderr, "{}:{}:{}: error: {}", path, error.pos.line, error.pos.col, error.what());
    std::istringstream lines(source);
    std::string line;
    for (int n = 0; n < error.pos.line; ++n) {
        if (!std::getline(lines, line)) return;
    }
    std::ranges::replace(line, '\t', ' ');
    std::println(stderr, "  {}\n  {}^", line, std::string(static_cast<std::size_t>(error.pos.col - 1), ' '));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) {
        std::println(stderr, "usage: {} input.lang [output.cpp]", argv[0]);
        return 2;
    }
    const std::string path = argv[1];
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::println(stderr, "error: can't open {}", path);
        return 1;
    }
    const std::string source{std::istreambuf_iterator<char>(in), {}};

    std::string cpp;
    try {
        cpp = generate(parse(source));
    } catch (const CompileError& error) {
        report(path, source, error);
        return 1;
    }

    if (argc == 2) {
        std::cout << cpp;
        return 0;
    }
    std::ofstream out(argv[2], std::ios::binary);
    out << cpp;
    out.close();
    if (!out) {
        std::println(stderr, "error: can't write {}", argv[2]);
        return 1;
    }
}
