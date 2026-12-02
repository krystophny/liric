# CLAUDE.md

## Goal-oriented implementation

Follow the repository plan and [shared development principles](https://github.com/lazy-fortran/fo/blob/main/doc/GOAL_DRIVEN_DEVELOPMENT.md).
Issues define observable goals and independent correctness evidence. Choose the
smallest adequate implementation; make architectural decisions as soon as
required and as late as possible. Internal layouts, module lists and proposed
mechanisms are changeable, not delivery requirements. Existing accepted public
and semantic contracts remain binding. Reduce maintained code substantially
through [Fo #205](https://github.com/lazy-fortran/fo/issues/205), counting the whole
affected stack and retaining useful independent failure detection.

Use resident Fo Gremlin for development with focused local gates. Only actual
consumer blockers delay the next task; no full architecture queue, benchmark or
GitHub CI wait. Existing controller, escalation, ownership and host rules apply.

Repository guidance for contributors and coding agents.

## Scope

Liric is a C11 JIT compiler for LLVM IR (`.ll`) and WebAssembly (`.wasm`).

## Policy: C-Only Tooling

- Do not add new Python scripts.
- Prefer C tools and binaries for automation.
- If an old script-based workflow is replaced, keep only the C implementation.

## Build and Test

```bash
cmake -S . -B build -G Ninja
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

## LFortran Execution Mode Policy (Mandatory)

- LFortran compatibility work in this repository is **AOT-only** right now.
- Do **not** use LFortran JIT mode for performance conclusions, regressions, or reporting.
- If JIT mode appears in local experiments, mark it non-authoritative and continue with AOT.
- WITH_LIRIC executable generation is **no-link AOT only**: do not add linker fallback paths.
- If no-link emission prerequisites are missing (for example `LIRIC_RUNTIME_BC`), fail hard with a clear error.

### LFortran branch policy

We always work on the `liric-aot-minimal` branch of the fork
(`krystophny/lfortran`), never on upstream `lfortran/lfortran` main.
All liric-specific changes (WITH_LIRIC CMake support, opaque pointer
fixes, etc.) are committed and pushed directly to `liric-aot-minimal`.
No patch files -- if something needs changing in LFortran for liric
compatibility, edit the branch and push.

## Source Map

- Core library: `src/*.c`, `include/liric/*.h`
- CLI: `tools/liric_main.c`
- Runtime archive tool: `tools/liric_runtime_archive.c`
- Tests: `tests/*.c`, `tests/*.cpp`

## LLVM Compat Responsibility (Mandatory)

Liric is a **drop-in replacement** for LLVM. When downstream code (LFortran,
test suites, any WITH_LIRIC consumer) fails to compile or link against liric's
compat headers, the fix **always** goes into liric -- never into the downstream
project. Missing methods, types, or enums in `include/llvm/` must be added to
liric's shim layer so that unmodified client code keeps working.

## Coding Style

- C11
- 4-space indentation
- `lr_` prefix for public symbols
