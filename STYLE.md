# IdaRtti programming style

How code in this repository is written. `.clang-format` and `.clang-tidy` enforce most of the
mechanical rules; the rest are conventions to follow by hand.

## Tooling

Configure, build, then format and lint:

```sh
cmake --preset linux-clang
cmake --build --preset linux-clang
python3 scripts/lint.py --check -p build/linux-clang
```

`scripts/lint.py` formats with clang-format, then runs clang-tidy. Builds use
`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror` (`/W4 /WX` under MSVC and
clang-cl), so a warning is a failure. Code must build with GCC, Clang and clang-cl/MSVC.

## Formatting

clang-format owns layout; do not hand-format against it.

- 4-space indentation, no tabs, 100-column lines.
- Attached braces, and every `if`/`for`/`while` body has braces, even a single statement.
- No single-line `if`s, loops or functions, except empty function bodies (`{}`).
- `T* pointer` and `T& reference`: the `*` and `&` bind to the type.
- One argument or parameter per line once a call or declaration wraps.
- Headers start with `#pragma once`. Namespaces are not indented and their closing brace has no
  comment.
- Includes come in groups: standard headers, the IDA headers other SDK headers depend on
  (`pro.h`, `ida.hpp`, `idp.hpp`, `xref.hpp`), the remaining IDA headers, then project headers.

## Naming

| Kind | Style | Example |
|---|---|---|
| Types, aliases, concepts, enums | `PascalCase` | `ClassInfo`, `ScanResult` |
| Enum values | `PascalCase` | `Abi::Itanium` |
| Functions and methods | `PascalCase` | `CountMethods`, `ReadCString` |
| Local variables and parameters | `camelCase` | `classIndex`, `offsetToTop` |
| Private and protected members | `m_` + `camelCase` | `m_image`, `m_classes` |
| Public data members | `camelCase` | `typeInfo`, `methodCount` |
| `constexpr` values | `k` + `PascalCase` | `kMaxBases`, `kNoClass` |
| Runtime `const` values | `camelCase` | `const usize offset = ...` |
| Mutable globals | `g_` + `camelCase` | `g_state` |
| Namespaces | lowercase | `rtti`, `msvc`, `itanium` |
| Macros | `IDA_RTTI_` + `UPPER_CASE` | `IDA_RTTI_CHECK` |

Exceptions are `begin`/`end` (range-for), the number aliases (`i32`, `usize`) and names the IDA
SDK dictates: the exported `PLUGIN` object and overrides of SDK virtuals (`run`, `get_row`).

Name things for what they are and drop anything the namespace already says: `msvc::Scan`, not
`ScanMsvc`.

## Files

A file is ordered as:

1. Constants. A constant used by only one function lives inside that function.
2. Structs and enums.
3. Their member function definitions.
4. Free functions.

Related constants stay together with no blank lines between them. Source-only helpers go in an
anonymous namespace in the `.cpp`.

## Comments

- Do not write comments. Explain intent with names, types and small functions instead. A name
  that needs a comment to make sense is the wrong name.
- Never delete an existing comment just to tidy up. When code changes, update the comment so it
  is not stale.

## Statement grouping

Blank lines separate kinds of statement so the shape of a function is visible at a glance.

- **After a block.** A closing `}` of an `if`/`for`/`while`/`switch` is followed by a blank line
  before the next statement, including `return`.
- **Before a block.** A statement directly followed by an `if`/`for`/`while`/`switch`/`do` gets
  a blank line between them.
- **Bindings apart from actions.** A run of declarations is separated from the statements that
  act on them. Keep the main subject apart from values derived from it.
- A trailing `return` stays attached to the statements that compute its value.
- Break any of these when keeping lines together reads better.

## Expressions

- Pass short literals inline instead of binding them to a variable first.
- Do not bind an alias to a member just to shorten access (`auto& shared = m_shared;`).
- Use the fixed-width number aliases from `Types.hpp` (`i32`, `u64`, `usize`…), never `int` or
  `long`. SDK types (`ea_t`, `qstring`, `size_t` in SDK overrides) stay as the SDK spells them.

## Errors

- One typed outcome per failure, carrying its data. Never add a catch-all string variant such as
  `Other`, `Generic` or `Custom`.
- Scanners never trust the database: every read goes through `Image` and returns
  `std::optional`, and malformed RTTI is skipped rather than reported.

## Dependencies

- Talk to IDA through the SDK types (`qstring`, `ea_t`, `tinfo_t`). Use the C++ standard library
  for everything else.
- Prefer pure implementations to native or C libraries. Use a native dependency only as a last
  resort, with its native-backend features off.

## Commits

Write an imperative subject line that says what changed ("Name MSVC secondary vftables"). Add a
wrapped body when the reason or the scope is not obvious from the subject.
