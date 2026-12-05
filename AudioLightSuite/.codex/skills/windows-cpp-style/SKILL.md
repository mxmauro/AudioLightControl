---
name: windows-cpp-style
description: Apply AudioLightSuite native C and C++ styling and Windows conventions to all handwritten first-party code.
---

# AudioLightSuite C and C++ Style

Apply these rules to existing first-party code in scope and all new code. Explicit user instructions take precedence. Preserve behavior, ABI, ownership, synchronization, exception safety and generated or third-party code. Use the repository's UTF-8, CRLF, four-space indentation and 140-column conventions.

## Braces and layout

- Put the opening brace of a named namespace on the namespace line. Discourage unnamed namespaces; use file-local static functions where appropriate without changing linkage or creating symbol collisions.
- Follow adjacent code for switch label indentation. Use Allman braces for functions, classes, and control-flow blocks and always brace control-flow bodies. Put lambda opening braces on a new line; discourage single-line lambdas.
- Use `typedef struct name_s { ... } name;` and `typedef enum name_e { ... } name;` including scoped enums and any established `_t` alias suffix. Windows uppercase tags and pointer aliases, such as `typedef struct _MYSTRUCT { ... } MYSTRUCT, *LPMYSTRUCT;`, are permitted. Put the opening brace on the declaration line for these typedefs.
- At file scope order sections as includes and defines; constants; typedefs, structs and enums; variables; declarations of file-local static functions; public functions; class method implementations (public, protected, then private); and file-local static implementations. Separate sections with `// -----------------------------------------------------------------------------`. When a declaration depends on another declaration, place it where required. Headers and inline implementations may contain implementations alongside declarations.
- Put local variable declarations at the start of their block. Prefer initialization by assignment in the executable part of the block, except simple integer, boolean or enum initializers that do not call functions. Keep required constructor, reference, const and RAII initialization at its original semantic point; introduce a nested scope when necessary to preserve lifetime or failure behavior.

## Declarations and names

- Add correct SAL annotations to parameters, including declarations, definitions, callbacks and lambdas. Match buffer lengths, optionality and input/output behavior; do not change calling conventions, ABI or public semantics.
- Use Hungarian notation for Windows code. Prefix C++ instance members with `m_` on all targets. Preserve external API names and ABI where renaming would break compatibility; update internal uses consistently.
- Prefer explicit types. Use `auto` for iterators when spelling the type would be hard to read, or when the type cannot reasonably be named (such as a lambda closure).
- For this project, use `TranslateToHresult` for exception translation where possible. Prefer small translated operations over broad try/catch blocks, while preserving cleanup, locking, error propagation, callback behavior and exception guarantees. Retain a catch where translation would change behavior.

## Enforcement

- Audit the full requested scope, not just formatter output. Check both existing and newly written code against these rules and `.editorconfig`. If a formatter conflicts with these explicit rules, these rules win.
- Preserve pre-existing user changes. Validate with the affected MSVC projects and targeted tests, and report any rules or files not fully addressed.
