---
name: go-file-formatting
description: Apply repository Go source layout and formatting conventions when creating, editing, or reviewing handwritten Go files.
---

# Go File Formatting

Use this skill for handwritten Go files. Do not manually reformat generated files; regenerate them with the repository's generator when needed. Local repository layout and formatting conventions take precedence.

## File layout

When a section is present, arrange top-level declarations in this order:

1. `package` and imports
2. constants
3. types
4. variables
5. public functions
6. public methods
7. private methods
8. private functions

For a basic scalar type and its named constants, keep the type immediately above its constants with no separator between them. Treat the pair as one declaration unit. Preserve an established alternative layout in an existing file rather than creating noisy reordering.

Except for the package/import block, separate present sections with the repository's separator when it uses one:

```go
// -----------------------------------------------------------------------------
```

Keep declarations that form one section together. A comment that documents a declaration moves with it.

## Formatting and style

- Run `gofmt` only on Go files changed by the task. Honor repository-specific encoding or line-ending rules where they exist.
- Keep imports grouped as standard library, third-party/vendor, then project-local imports when the repository uses grouped imports.
- Preserve standard Go idioms and the existing package naming, comment, and API style.
- Prefer small, direct functions and explicit control flow. Keep comments sparse: explain intent, invariants, or concurrency constraints rather than restating code.
- Preserve exported behavior unless the task calls for an API change. Keep formatting and structural changes scoped to the required declarations.
