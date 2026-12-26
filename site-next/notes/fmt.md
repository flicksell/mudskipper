---
description: Text formatting with the syntax of std::format, checked at compile time
licence: MIT
categories: Text and formats
documentation: https://fmt.dev
---

## What you get

- **On:** the compiled library with `fmt::format`, `fmt::print`, colours, chrono and ranges.
- **Off:** the C++20 module, which does not compile with every standard library and needs `clang-scan-deps`.

## If you need more

| For | Add | Set | Note |
|---|---|---|---|
| Header-only | | `targets = ["fmt::fmt-header-only"]` | Nothing is built again; your program compiles more. |
| Logging | spdlog | | Uses this fmt, not a copy of its own. |
| `import fmt;` | | `FMT_MODULE = true` | Needs a compiler and a CMake generator that support modules. |
