# Language Design Notes

A compiled systems language with functional inspirations. Similar in feel to Rust, but with no borrow checker.

**Goals**

1. Simple
2. Enjoyable to write 
3. Clean standard library with built-in `.map()`, `.filter()` and other functional methods
4. Control over memory when you want it, without needing it by default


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
| A variable that holds a function must have its type written out (see Closures) | Decided |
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

**Decided:** a named closure is declared with `fn name|params|`. `()` always means a function and `||` always means a closure.

```
fn double|x: i32| := x * 2;          // return type inferred
fn double|x: i32| -> i32 = x * 2;    // the same, with the return type written
fn greet|| := print("hi");           // no parameters

greet();
```

`:=` means the same as it does for variables: the type is left out and inferred. Functions declared with `()` always write their return type if they return something, so they use `=`.

**Decided:** closures with more than one statement use `{ }` and an explicit `return`, like functions.

```
fn log_double|x: i32| -> i32 {
  print("doubling {x}");
  return x * 2;
}

nums.map(|x| {
  print("doubling {x}");
  return x * 2;
});
```

**Decided:** a variable that holds an existing function uses the normal `name: type = value` form. The type can't be left out, so it is always clear that the variable can be called.

```
is_big: fn(f64) -> bool = at_least(50.0);   // at_least returns a closure
is_big := at_least(50.0);                   // ERROR: write the function type
```

**Proposed:** parameter types are inferred when a closure is passed straight to a function, and required when it is named.

```
nums.map(|x| x * 2);        // ok
fn add|x, y| := x + y;      // ERROR: types of x and y are unknown
```

**Proposed:** only closures can use the local variables around them. A function declared with `()` can't, even inside another function.

**Proposed:** closures capture outer variables by value, so a returned closure can never dangle. Capturing a `mut` variable is a compile error.

```
fn at_least(min: f64) -> fn(f64) -> bool = |x: f64| x >= min;   // copies min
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

1. `.` `x?^` and calls
2. `!x` `~x` `-x`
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

**Decided:** enum variants must start with a capital letter, and variables with a lowercase letter or `_`. The compiler enforces this. In a pattern, `Cash` is therefore always a variant and `cash` always binds a new variable, so a misspelled variant is a compile error.

```
match payment {
  Csah  => "cash",    // ERROR: Payment has no variant Csah
  other => "other",   // lowercase, so it matches anything
};
```

**Decided:** two enums can share a variant name. The compiler uses the expected type to pick the right one. If the type isn't clear, it is a compile error, and you write the enum's name in front.

```
enum Shape { Circle(radius: f64), Square(side: f64) }
enum Badge { Circle, Star }

s: Shape = Circle(2.0);     // ok, the type says Shape
c := Shape.Circle(2.0);     // ok, written in full
d := Circle(2.0);           // ERROR: Shape.Circle or Badge.Circle?
```

---

## 8. Types

**Decided:** `?T` for optionals, with the `?` in front.

**Proposed:** every other built-in type modifier also goes in front.

| Type | Meaning | Status |
|---|---|---|
| `?User` | a User or nothing | Decided |
| `?<E>User` | a User, or an error of type `E` | Decided |
| `[]User` | list of Users | Proposed |
| `*User` | pointer to a User | Proposed |
| `Tree<T>` | user-defined generic | Proposed |

Types read left to right:

```
?[]User     // the list itself might be missing
[]?User     // each user might be missing
?<str>[]?User   // a str error, or a list of optional users
```

`??T` stays different from `?T`. Otherwise a map lookup can't tell "key missing" from "key present, but the value is `None`".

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
alias Handler = fn(Request) -> ?<str>Response;
```

**Decided:** structs are created with `()`, the same way as enum variants.

**Proposed:** struct fields are named when creating one.

```
user := User(id: 1, name: "Ada", email: None);
shape := Circle(2.0);
```

**Proposed:** an enum can contain itself. The compiler boxes the recursive fields automatically.

```
enum Expr {
  Num(value: i32),
  Add(left: Expr, right: Expr),
}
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

| Syntax | Meaning | Status |
|---|---|---|
| `if v ?= x { }` | run the block only if `x` has a value, with `v` as the unwrapped value | Decided |
| `x ?? y` | use `y` if `x` is `None` or an error | Decided |
| `x?^` | unwrap `x`, or return early with the `None` or error | Decided |
| `x.map(f)` | apply `f` to the value, or keep the `None` or error | Decided |
| `x.and_then(f)` | like `.map()`, for when `f` returns a `?T` or `?<E>T` itself | Decided |
| `x.or_err(e)` | turn a `?T` into a `?<E>T`, using `e` as the error if `x` is `None` | Decided |
| `None` | an empty optional | Decided |
| `Err(e)` | an error | Decided |

`?=` is only allowed in an `if`. `:=` always stores a value as it is, so `user := find(users, 3);` gives a `?User`.

`?^` goes after the value, so it works partway through a chain: `read_file(path)?^.lines()`. It is built into the language because it returns from the function it is used in, which a library function can't do. That function must return a `?T` or `?<E>T` itself.

There is no `?.` operator. `.map()` and `.and_then()` are ordinary standard library functions that do the same job.

```
fn find(users: []User, id: i32) -> ?User =
  users.filter(|u| u.id == id).first();

name := find(users, 3).map(|u| u.name) ?? "unknown";
email := find(users, 3).and_then(|u| u.email) ?? "no email";

if user ?= find(users, 3) {
  print(user.name);
} else {
  print("not found");
}

// returns None early if the user isn't found, or has no email
fn email_of(users: []User, id: i32) -> ?str {
  user := find(users, id)?^;
  return user.email;
}

// returns the error early if the file can't be read
fn count_lines(path: str) -> ?<str>i32 {
  text := read_file(path)?^;
  return text.lines().count();
}
```

`.map()` never flattens and `.and_then()` does. Since `email` is a `?str`, using `.map(|u| u.email)` would give a `??str`.

`?T` is shorthand for a real type, which is why it can have methods:

```
upper := find(users, 3).map(|u| u.name.upper());   // ?str
```

### Errors

**Decided:** `?<E>T` is an optional that says what went wrong. `E` can be any type, such as `str` for a simple message or your own enum to tell failures apart.

```
fn parse_age(text: str) -> ?<str>i32 {
  age := parse_int(text)?^;
  if age < 0 {
    return Err("age can't be negative");
  }
  return age;
}

age := parse_age(input) ?? 0;

match parse_age(input) {
  Some(age) => print("Age: {age}"),
  Err(msg)  => print("Failed: {msg}"),
};
```

The types are ordinary standard library enums. Only the shorthand is part of the language.

| Shorthand | Enum | Variants | C++ |
|---|---|---|---|
| `?T` | `Option<T>` | `Some(value)`, `None` | `std::optional<T>` |
| `?<E>T` | `Result<T, E>` | `Some(value)`, `Err(error)` | `std::expected<T, E>` |

- Plain values are wrapped automatically, so `return age;` works. Errors always need `Err(...)`, otherwise a `?<str>str` would be ambiguous.
- `?^` needs the error types to match. To use a `?T` in a function that returns `?<E>T`, add an error first: `find(users, 3).or_err("no such user")?^`.

**Proposed:** ignoring a returned `?<E>T` is a compile error.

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

## 11. Longer examples

### Orders

```
enum Payment {
  Cash,
  Card(last4: str),
  Invoice(days: i32),
}

struct Order {
  id: i32,
  customer: str,
  amount: f64,
  payment: Payment,
}

fn describe(p: Payment) -> str = match p {
  Cash          => "cash",
  Card(last4)   => "card ending {last4}",
  Invoice(days) => "invoice due in {days} days",
};

fn net(o: Order) -> f64 = match o.payment {
  Cash          => o.amount,
  Card(_)       => o.amount - 2.0,
  Invoice(days) => if days > 14 => o.amount * 0.75 else => o.amount,
};

// returns a closure that captures `min`
fn at_least(min: f64) -> fn(Order) -> bool = |o: Order| o.amount >= min;

fn find(orders: []Order, id: i32) -> ?Order =
  orders.filter(|o| o.id == id).first();

fn main() {
  orders := [
    Order(id: 1, customer: "Ada", amount: 120.0, payment: Card("4242")),
    Order(id: 2, customer: "Grace", amount: 30.0, payment: Cash),
    Order(id: 3, customer: "Alan", amount: 80.0, payment: Invoice(30)),
  ];

  big := orders.filter(at_least(50.0));

  mut count := 0;
  for order in big {
    count = count + 1;
    how := describe(order.payment);
    print("{order.customer}: {how}");
  }

  total := big.map(net).sum();
  print("{count} big orders, net {total}");

  if found ?= find(orders, 2) {
    print("Order 2 is for {found.customer}");
  }

  missing := find(orders, 99).map(|o| o.customer) ?? "nobody";
  print("Order 99 is for {missing}");
}
```

Expected output:

```
Ada: card ending 4242
Alan: invoice due in 30 days
2 big orders, net 178
Order 2 is for Grace
Order 99 is for nobody
```

### Word count

```
fn count_words(text: str) -> Map<str, i32> {
  mut counts: Map<str, i32> = Map.new();

  for word in text.lower().split(" ") {
    counts.set(word, (counts.get(word) ?? 0) + 1);
  }

  return counts;
}

fn main() -> ?<str>void {
  text := read_file("input.txt")?^;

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
- [ ] Are `.map()` and `.filter()` lazy or eager? Lazy avoids temporary lists. Eager is simpler and suits memory reuse.
- [ ] Without traits, how does generic code say "T can be compared"?
- [ ] What loops exist besides `for x in list`?
- [ ] How do modules and imports work?
- [ ] Is there an unsafe escape hatch for raw pointers and calling C?
- [ ] How does concurrency work with reference counting?
- [ ] Is there a use for `?>`? One idea: pass a value on to a function if there is one, like `.map()`.
- [ ] Name and file extension

---
