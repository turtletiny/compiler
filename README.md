# Language Design Notes

Working name: TBD
Last updated: 16 December 2026

A compiled systems language with functional inspirations. Similar in feel to Rust, but with no borrow checker.

**Goals**

1. Simplicity first
2. Enjoyable to write
3. Clean standard library with built-in `.map()`, `.filter()` and other functional methods
4. Control over memory when you want it, without needing it by default

**Status labels**

- **Decided**: I've chosen this
- **Proposed**: suggested, not locked in yet
- **Open**: still needs an answer

---

## 1. Quick tour

Uses both decided and proposed syntax.

```
enum Shape {
  Circle(radius: f64),
  Rect(w: f64, h: f64),
}

fn area(s: Shape) -> f64 = match s {
  Circle(r)  => 3.14159 * r * r,
  Rect(w, h) => w * h,
};

fn main() {
  shapes := [Circle(2.0), Rect(3.0, 4.0), Circle(1.0)];

  total := shapes
    .filter(|s| area(s) > 10.0)
    .map(area)
    .sum();

  print("Total: {total}");
}
```

---

## 2. Variables

| Rule | Status |
|---|---|
| `:=` declares with an inferred type | Proposed |
| `name: type = value` declares with an explicit type | Proposed |
| Immutable by default, `mut` to allow changes | Proposed |
| Shadowing an outer variable is a compile error | Proposed |
| Number literals default to `i32` and `f64` | Proposed |
| Only sized number types (`i32`, `u8`, `f64`), no plain `int` | Proposed |

```
a: i32 = 42;       // explicit type
b := 42;           // inferred as i32

mut count := 0;    // can change
count = count + 1;

b = 50;            // ERROR: b is immutable
```

`:=` is just `: type =` with the type left out, so there is only one declaration rule.

---

## 3. Semicolons

**Decided:** statements end with `;`.

**Proposed:** a semicolon is only a terminator and never changes meaning (unlike Rust). There is no `;` after the closing `}` of a function, `struct`, `enum`, `if` or loop.

---

## 4. Functions

**Decided:** `fn name(param: type) -> type { ... }`

```
fn add(x: i32, y: i32) -> i32 {
  return x + y;
}
```

**Proposed:** `=` for single-expression functions.

```
fn square(x: i32) -> i32 = x * x;
```

- `=` means "this function is this expression"
- `{ }` means "run these statements", with an explicit `return`

---

## 5. Closures

**Decided:** `|params| expression`

```
nums.map(|x| x * 2);
nums.fold(0, |total, x| total + x);
```

**Proposed:** types are inferred when a closure is passed straight to a function, and required when it is stored in a variable.

```
f := |x: i32, y: i32| x + y;   // ok
g := |x, y| x + y;             // ERROR: types of x and y are unknown

greet := || print("hi");       // no arguments
```

---

## 6. Operators

**Decided:** `&` and `|` are logical. `~&` and `~|` are bitwise.

| Operator | Meaning | Status |
|---|---|---|
| `&` | logical and | Decided |
| `\|` | logical or | Decided |
| `!x` | logical not | Proposed |
| `~&` | bitwise and | Decided |
| `~\|` | bitwise or | Decided |
| `~^` | bitwise xor | Proposed |
| `~x` | bitwise not | Proposed |
| `<<` `>>` | shifts | Proposed |

```
if age >= 18 & has_ticket { }     // logical
if flags ~& mask == mask { }      // (flags ~& mask) == mask
```

**Proposed rules**

- `&` and `|` only accept `bool`. Using them on integers is a compile error that suggests `~&` or `~|`.
- `&` and `|` short-circuit: the right side is skipped if the left side decides the answer.

**Proposed precedence, tightest first**

1. `.` `?.` and calls
2. `!x` `~x` `-x` `try`
3. `*` `/` `%`
4. `+` `-`
5. `<<` `>>`
6. `~&`
7. `~^`
8. `~|`
9. `??`
10. `==` `!=` `<` `>` `<=` `>=`
11. `&`
12. `|`

---

## 7. Control flow

**Proposed:** `->` is only for return types. `=>` means "gives this value".

```
// statement
if x > 100 {
  print("big");
} else {
  print("small");
}

// expression
label := if x > 100 => "big" else => "small";

// match must cover every case
name := match s {
  Circle(_)  => "circle",
  Rect(_, _) => "rectangle",
};
```

---

## 8. Types

**Decided:** `?T` for optionals, with the `?` in front.

**Proposed:** every other built-in type modifier also goes in front.

| Type | Meaning | Status |
|---|---|---|
| `?User` | a User or nothing | Decided |
| `!User` | a User or an error | Proposed |
| `[]User` | list of Users | Proposed |
| `*User` | pointer to a User | Proposed |
| `Tree<T>` | user-defined generic | Proposed |

Types read left to right:

```
?[]User     // the list itself might be missing
[]?User     // each user might be missing
![]?User    // an error, or a list of optional users
```

`??T` stays different from `?T`. Otherwise a map lookup can't tell "key missing" from "key present, but the value is none".

### Defining types

**Decided:** three keywords, each with one job. There is no `type` keyword.

| Keyword | Meaning |
|---|---|
| `struct` | a group of fields |
| `enum` | one of several options, which can carry data |
| `alias` | another name for an existing type |

```
struct User {
  id: i32,
  name: str,
  email: ?str,
}

enum Shape {
  Circle(radius: f64),
  Rect(w: f64, h: f64),
}

enum Direction { North, South, East, West }   // no data

alias UserId = i32;
alias Handler = fn(Request) -> !Response;
```

An alias is fully interchangeable with the original type, so it doesn't stop you mixing up two kinds of ID:

```
id: UserId = 5;
n: i32 = id;                    // ok, same type
```

For that protection, wrap the value in a struct:

```
struct OrderId { value: i32 }   // a separate type
```

---

## 9. Optionals and errors

**Proposed**

| Syntax | Meaning |
|---|---|
| `x?.name` | get `name`, or none if `x` is none |
| `x ?? y` | use `y` if `x` is none |
| `try x` | unwrap `x`, or return early with the none or error |
| `if v := x { }` | run the block only if `x` has a value |

```
fn find(users: []User, id: i32) -> ?User =
  users.filter(|u| u.id == id).first();

name := find(users, 3)?.name ?? "unknown";

if user := find(users, 3) {
  print(user.name);
}

// returns none early if the user isn't found, or has no email
fn email_of(users: []User, id: i32) -> ?str {
  user := try find(users, id);
  return user.email;
}

// returns the error early if the file can't be read
fn count_lines(path: str) -> !i32 {
  text := try read_file(path);
  return text.lines().count();
}
```

`?T` is shorthand for a real type, so it has methods too:

```
upper := find(users, 3).map(|u| u.name.upper());   // ?str
```

---

## 10. Memory

**Decided**

- No borrow checker
- Explicit allocators are available, but not mandatory
- A general-purpose allocator is used by default

**Proposed**

- **Reference counting by default.** The compiler inserts the counting and removes what it can.
- **Memory reuse.** If a list has only one owner, `.map()` can update it in place instead of allocating.
- **Scoped allocators.** `using` swaps the allocator for a whole block, including inside library code.

```
fn active_names(users: []User) -> []str {
  return users
    .filter(|u| u.email.is_some())
    .map(|u| u.name);                 // default allocator
}

fn longest_name(users: []User) -> ?str {
  using arena = Arena.new() {
    names := users.map(|u| u.name);   // lives in the arena
    return names.max_by(|n| n.len()); // result is copied out
  }                                   // arena freed all at once
}
```

**Arena safety:** a value returned from a `using` block is copied out. Storing an arena value in anything outside the block is a compile error.

**Known trade-offs**

- Reference cycles can leak
- Counting has some runtime cost
- Performance is less predictable than Rust's

---

## 11. Longer example: word count

```
fn count_words(text: str) -> Map<str, i32> {
  mut counts: Map<str, i32> = Map.new();

  for word in text.lower().split(" ") {
    counts.set(word, (counts.get(word) ?? 0) + 1);
  }

  return counts;
}

fn main() -> !void {
  text := try read_file("input.txt");

  count_words(text)
    .entries()
    .filter(|e| e.value > 1 & e.key.len() > 3)
    .sort_by(|e| -e.value)
    .take(10)
    .each(|e| print("{e.key}: {e.value}"));
}
```

---

## 12. Left out of v1 (proposed)

Lifetimes, macros, inheritance, exceptions, null, async, traits.

---

## 13. Open questions

- [ ] Is reference counting definitely the default, or should memory be freed by hand with `defer free(x)`?
- [ ] How are reference cycles handled: weak references, or just documented as a leak?
- [ ] How do you create an error, and what is the error type in `!T`?
- [ ] Are `.map()` and `.filter()` lazy or eager? Lazy avoids temporary lists. Eager is simpler and suits memory reuse.
- [ ] Without traits, how does generic code say "T can be compared"?
- [ ] What loops exist besides `for x in list`?
- [ ] How do modules and imports work?
- [ ] Is there an unsafe escape hatch for raw pointers and calling C?
- [ ] How does concurrency work with reference counting?
- [ ] Name and file extension

---

## 14. Honours thesis angle

Building a language probably isn't enough by itself. It needs a question that can be measured.

**Candidate questions**

1. How close can reference counting with memory reuse get to Rust's performance on functional-style code, without ownership annotations?
2. How much performance do scoped arenas add to a reference-counted functional language?

**Benchmark against:** Rust, Go, Koka

**Read early:** Koka and Roc are the closest existing work. Also look at Swift (reference counting), and Odin and Zig (allocators).

---

## 15. Roadmap

1. **Now:** collect ideas in this file, no building yet
2. **After K&R:** work through *Crafting Interpreters*
3. **Tiny compiler that outputs C:** `i32`, `bool`, functions, variables, `if`, loops
4. **Data types:** `struct`, `enum`, `alias`, `match`
5. **Functional core:** generics, closures, lists, `.map()` and `.filter()`
6. **Optionals and errors:** `?T`, `!T`, `try`, `??`
7. **Memory:** basic reference counting, then `using` and arenas
8. **Honours:** memory reuse optimisation, possibly an LLVM backend, benchmarks

### First milestone

The smallest program worth compiling:

```
fn fib(n: i32) -> i32 {
  if n < 2 {
    return n;
  }
  return fib(n - 1) + fib(n - 2);
}

fn main() {
  print(fib(30));
}
```

It could compile to C like this:

```c
#include <stdint.h>
#include <stdio.h>

int32_t fib(int32_t n) {
  if (n < 2) {
    return n;
  }
  return fib(n - 1) + fib(n - 2);
}

int main(void) {
  printf("%d\n", fib(30));
  return 0;
}
```
