# C++ Coding Standards

This document is to this project what [PEP 8](https://peps.python.org/pep-0008/) is to Python code: the rules every line of code must follow.

## 1. Sources of truth

C++ has no single official style guide in the way Python has PEP 8. The ISO standard defines the *language*, not how to write it well. The closest equivalent, and the one this project adopts, is:

> **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**: edited by Bjarne Stroustrup (creator of C++) and Herb Sutter (chair of the ISO C++ committee), published by the Standard C++ Foundation.

The Core Guidelines cover *what* to write: safety, resource management, interfaces, performance. They deliberately leave *layout* (braces, spacing, line length) to each project. This project's sources of truth are therefore:

| Concern | Authority | Enforced by |
|---|---|---|
| Correctness, safety, design | [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines) | `clang-tidy` (`cppcoreguidelines-*`, `bugprone-*`, `cert-*`, …) and code review |
| Secure coding | [SEI CERT C++ Coding Standard](https://wiki.sei.cmu.edu/confluence/pages/viewpage.action?pageId=88046682) | `clang-tidy` (`cert-*`) |
| Formatting and layout | This document §4 | `clang-format` (`.clang-format`) |
| Naming | This document §5 | `clang-tidy` (`readability-identifier-naming`) |
| Build system | [CMake documentation](https://cmake.org/cmake/help/latest/), modern target-based CMake | Code review |

Rules are referenced by their Core Guidelines ID (for example **R.11**) in code review comments and commit messages.

## 2. Key rules from the Core Guidelines

These are the guidelines most relevant to this project. You don't have to memorise the full document (it has hundreds of rules), but you are expected to know these.

### Philosophy and interfaces

| ID | Rule | In this project |
|---|---|---|
| P.1 | Express ideas directly in code | `Side::Buy`, not `bool is_buy`. Named types, not comments. |
| P.4 | Ideally, a program should be statically type safe | Strong types for `OrderId`, `ClientId`, `Price`, `Quantity`. |
| P.5 | Prefer compile-time checking to run-time checking | `static_assert` on struct sizes (for example the 48-byte binary record). `constexpr` where possible. |
| I.4 | Make interfaces precisely and strongly typed | Never pass two adjacent `int64_t` parameters that mean different things. |
| F.6 | If your function must not throw, declare it `noexcept` | Everything on the hot path. |
| F.16 | Pass cheap-to-copy types by value, others by `const&` | IDs and prices by value. `Message` by `const&`. |

### Classes and resource management

| ID | Rule | In this project |
|---|---|---|
| C.20 | If you can avoid defining default operations, do (*rule of zero*) | Most types should need no destructor or copy/move operations. |
| C.21 | If you define or `=delete` any copy, move or destructor function, define or `=delete` them all (*rule of five*) | The order pool and ring buffer are non-copyable. Say so explicitly. |
| C.46 | Declare single-argument constructors `explicit` | Prevents `Price p = 5;` from silently compiling. |
| R.1 | Manage resources automatically using RAII | Files, threads and memory are owned by objects. |
| R.3 | A raw pointer (`T*`) is non-owning | Raw pointers inside the book are *observers*. The pool owns the memory. |
| R.11 | Avoid calling `new` and `delete` explicitly | Use the pool, containers or `std::make_unique`. |

### Expressions and statements

| ID | Rule | In this project |
|---|---|---|
| ES.20 | Always initialize an object | Every member has a default member initializer. |
| ES.23 | Prefer `{}` initializer syntax | Catches narrowing conversions at compile time. |
| ES.46 | Avoid lossy (narrowing, truncating) arithmetic conversions | `-Wconversion` is on and is an error. |
| ES.48 | Avoid casts | No C-style casts (`-Wold-style-cast`). Named casts only, and each one is justified. |
| ES.100 | Don't mix signed and unsigned arithmetic | Quantities and prices are signed (`int64_t`), see SPEC §6.1. |
| Enum.3 | Prefer `enum class` over plain `enum` | Always. |
| Con.1 / Con.2 | By default make objects immutable and member functions `const` | `const` is the default. Drop it only when mutation is the point. |

### Source files

| ID | Rule | In this project |
|---|---|---|
| SF.7 | Don't write `using namespace` at global scope in a header | Never in headers. In `.cpp` files, only for narrowly scoped literals namespaces. |
| SF.8 | Use `#include` guards for all headers | Guards named `MATCHING_ENGINE_<PATH>_HPP`, for example `MATCHING_ENGINE_CORE_ORDER_BOOK_HPP`. |
| SF.11 | Header files should be self-contained | Each public header compiles when included on its own. |

### Concurrency

| ID | Rule | In this project |
|---|---|---|
| CP.2 | Avoid data races | Threads communicate only through the SPSC queues. ThreadSanitizer runs in CI. |
| CP.3 | Minimize explicit sharing of writable data | The engine thread owns the book exclusively. Nothing else touches it. |

## 3. Deliberate deviations

Every deviation from the Core Guidelines is listed here with its reason. Code that deviates anywhere else is a review finding.

| Guideline | Deviation | Reason |
|---|---|---|
| **E.2** (throw an exception to signal that a function can't perform its task) | Exceptions are not used on the hot path. Expected failures (validation, parsing) return error codes or `Result<T, Error>`. Exceptions remain fine at startup (config loading, CLI arguments). | Exception paths have unpredictable latency, which violates the p99.9 target. A rejected order is a normal outcome, not an exceptional one. |
| **GSL** (Guidelines Support Library) | Not used as a dependency. | C++20 provides the important parts (`std::span`). Remaining needs (`not_null`) are covered by references and asserts. |
| **R.11** inside the order pool | The pool's allocator is the one place where manual lifetime management is allowed. | Zero-allocation requirement (SPEC §10). The unsafe code is contained behind a safe interface. |

## 4. Formatting

All formatting is done by `clang-format` using the repository's [`.clang-format`](../.clang-format). **Never format by hand, and don't argue about formatting in review.** The tool is the authority.

- Base style: LLVM, with 4-space indentation and a 100-column limit.
- The pre-commit hook formats staged files automatically. CI fails on any unformatted file.
- The tool version is pinned to **LLVM 23** locally and in CI, because different clang-format versions format slightly differently.

## 5. Naming

The Core Guidelines ask for *a consistent style* (NL.8) without mandating one. This project's convention, enforced by `clang-tidy`:

| Entity | Style | Example |
|---|---|---|
| Types (classes, structs, enums, aliases) | `PascalCase` | `OrderBook`, `ExecutionReport` |
| Enumerators | `PascalCase` | `Side::Buy`, `Status::PartiallyFilled` |
| Functions and methods | `snake_case` | `best_bid()`, `process()` |
| Variables and parameters | `snake_case` | `remaining_qty` |
| Private and protected data members | `snake_case_` (trailing underscore) | `levels_`, `next_seq_` |
| Public struct fields | `snake_case` | `order.price` |
| Constants with static storage (namespace-scope, `static` members, function-local `static`) | `kPascalCase` | `kMaxOrders`, `kPriceScale` |
| Local `const` / `constexpr` variables | `snake_case` | `constexpr Price limit{1'000'000};` |
| Namespaces | `snake_case` | `matching_engine`, `matching_engine::detail` |
| Template parameters | `PascalCase` | `template <typename Sink>` |
| Macros (avoid them, **ES.31**) | `MATCHING_ENGINE_UPPER_CASE` | `MATCHING_ENGINE_ASSERT` |
| Files | `snake_case` | `order_book.hpp`, `order_book.cpp`, `order_book_test.cpp` |

All project code lives in `namespace matching_engine`. Implementation details go in `matching_engine::detail`. Inside `.cpp` and test files, a local alias such as `namespace mx = matching_engine;` is allowed for brevity. Aliases never appear in headers (SF.7).

## 6. Project-specific rules

1. **The core has no I/O.** `src/core` must not include `<iostream>`, `<fstream>`, `<chrono>` clocks, or anything that touches the outside world (SPEC §11.1).
2. **No floating point for prices or quantities**, anywhere (SPEC §6.1).
3. **No unordered-container iteration that affects output** (SPEC §8.1).
4. **No heap allocation on the hot path** after warm-up (SPEC §10). If you write `std::vector::push_back`, `std::string` or `std::function` in matching code, check that it can't allocate.
5. **Public API is documented** with Doxygen comments (`///`) on every public type and function in `include/matching_engine/`.
6. **Every bug fix comes with a test** that fails before the fix.
7. **`switch` over an enum has no `default:`**, so the compiler flags a missing case when an enumerator is added.

## 7. Further reading

- [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines): read the *In: Introduction* and *P: Philosophy* sections first.
- [isocpp.org FAQ](https://isocpp.org/faq)
- [cppreference.com](https://en.cppreference.com/): the standard library reference you'll use every day.
- [CppCon "Back to Basics" talks](https://www.youtube.com/@CppCon): free talks on RAII, move semantics, templates and more.
