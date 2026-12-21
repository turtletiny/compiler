#pragma once
// The standard library that compiled programs use.
// `list.map(f)` in the language becomes `rt::map(list, f)` here, so one name can work on lists, optionals and strings.

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace rt {

// ---------- match ----------

template <class... Fs>
struct overloaded : Fs... {
    using Fs::operator()...;
};

template <class T, class Some, class None>
auto match(const std::optional<T>& x, Some some, None none) {
    return x ? some(*x) : none();
}
template <class T, class E, class Some, class Err>
auto match(const std::expected<T, E>& x, Some some, Err err) {
    return x ? some(*x) : err(x.error());
}

// ---------- ?^ ----------

template <class T>
std::nullopt_t failure(const std::optional<T>&) { return std::nullopt; }
template <class T, class E>
std::unexpected<E> failure(const std::expected<T, E>& x) { return std::unexpected<E>(x.error()); }

// Unwraps the value, or returns from the function this is written in. Uses a GCC/Clang extension: ({ ... }).
#define RT_UNWRAP(...)                               \
    ({                                               \
        auto rt_value = (__VA_ARGS__);               \
        if (!rt_value) return rt::failure(rt_value); \
        *std::move(rt_value);                        \
    })

// ---------- optionals and errors ----------

template <class T, class F>
T value_or_else(const std::optional<T>& x, F fallback) { return x ? *x : T(fallback()); }
template <class T, class E, class F>
T value_or_else(const std::expected<T, E>& x, F fallback) { return x ? *x : T(fallback()); }

template <class T, class F>
auto map(const std::optional<T>& x, F f) { return x.transform(f); }
template <class T, class E, class F>
auto map(const std::expected<T, E>& x, F f) { return x.transform(f); }

template <class T, class F>
auto and_then(const std::optional<T>& x, F f) { return x.and_then(f); }
template <class T, class E, class F>
auto and_then(const std::expected<T, E>& x, F f) { return x.and_then(f); }

template <class T, class E>
std::expected<T, E> or_err(const std::optional<T>& x, E error) {
    if (x) return *x;
    return std::unexpected<E>(std::move(error));
}

template <class T>
bool is_some(const T& x) { return x.has_value(); }
template <class T>
bool is_none(const T& x) { return !x.has_value(); }

// ---------- lists ----------

template <class T, class F>
auto map(const std::vector<T>& list, F f) {
    std::vector<std::decay_t<std::invoke_result_t<F&, const T&>>> out;
    out.reserve(list.size());
    for (const T& x : list) out.push_back(f(x));
    return out;
}

template <class T, class F>
std::vector<T> filter(const std::vector<T>& list, F keep) {
    std::vector<T> out;
    for (const T& x : list) {
        if (keep(x)) out.push_back(x);
    }
    return out;
}

template <class T, class A, class F>
A fold(const std::vector<T>& list, A total, F f) {
    for (const T& x : list) total = f(total, x);
    return total;
}

template <class T, class F>
void each(const std::vector<T>& list, F f) {
    for (const T& x : list) f(x);
}

template <class T>
T sum(const std::vector<T>& list) {
    T total{};
    for (const T& x : list) total = static_cast<T>(total + x);
    return total;
}

template <class T>
std::optional<T> first(const std::vector<T>& list) {
    if (list.empty()) return std::nullopt;
    return list.front();
}
template <class T>
std::optional<T> last(const std::vector<T>& list) {
    if (list.empty()) return std::nullopt;
    return list.back();
}

template <class T>
std::vector<T> take(const std::vector<T>& list, std::int32_t n) {
    const auto count = std::clamp<std::ptrdiff_t>(n, 0, std::ssize(list));
    return {list.begin(), list.begin() + count};
}

template <class T, class F>
std::vector<T> sort_by(std::vector<T> list, F key) {
    std::ranges::stable_sort(list, [&](const T& a, const T& b) { return key(a) < key(b); });
    return list;
}

template <class T, class F>
std::optional<T> max_by(const std::vector<T>& list, F key) {
    if (list.empty()) return std::nullopt;
    return *std::ranges::max_element(list, [&](const T& a, const T& b) { return key(a) < key(b); });
}
template <class T, class F>
std::optional<T> min_by(const std::vector<T>& list, F key) {
    if (list.empty()) return std::nullopt;
    return *std::ranges::min_element(list, [&](const T& a, const T& b) { return key(a) < key(b); });
}

template <class T>
void push(std::vector<T>& list, std::type_identity_t<T> value) { list.push_back(std::move(value)); }

// ---------- maps ----------

template <class K, class V>
struct Entry {
    K key;
    V value;
};

template <class K, class V>
std::optional<V> get(const std::map<K, V>& m, const std::type_identity_t<K>& key) {
    const auto it = m.find(key);
    if (it == m.end()) return std::nullopt;
    return it->second;
}

template <class K, class V>
void set(std::map<K, V>& m, const std::type_identity_t<K>& key, std::type_identity_t<V> value) {
    m.insert_or_assign(key, std::move(value));
}

template <class K, class V>
std::vector<Entry<K, V>> entries(const std::map<K, V>& m) {
    std::vector<Entry<K, V>> out;
    for (const auto& [key, value] : m) out.push_back({key, value});
    return out;
}

// ---------- lists, maps and strings ----------

template <class T>
std::int32_t len(const T& x) { return static_cast<std::int32_t>(x.size()); }

// ---------- strings ----------

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

inline std::vector<std::string> split(const std::string& s, const std::string& separator) {
    if (separator.empty()) return {s};
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t end; (end = s.find(separator, start)) != std::string::npos; start = end + separator.size()) {
        out.push_back(s.substr(start, end - start));
    }
    out.push_back(s.substr(start));
    return out;
}

inline std::vector<std::string> lines(const std::string& s) {
    std::vector<std::string> out = split(s, "\n");
    if (out.back().empty()) out.pop_back();
    return out;
}

// ---------- functions ----------

inline std::expected<std::string, std::string> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::unexpected("can't open " + path);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    if (in.bad()) return std::unexpected("can't read " + path);
    return text;
}

template <class T>
std::expected<T, std::string> parse_number(const std::string& text) {
    T value{};
    const char* end = text.data() + text.size();
    const auto [stopped, error] = std::from_chars(text.data(), end, value);
    if (error == std::errc::result_out_of_range) return std::unexpected("'" + text + "' is out of range");
    if (error != std::errc{} || stopped != end) return std::unexpected("'" + text + "' is not a number");
    return value;
}
inline auto parse_int(const std::string& text) { return parse_number<std::int32_t>(text); }
inline auto parse_float(const std::string& text) { return parse_number<double>(text); }

}  // namespace rt
