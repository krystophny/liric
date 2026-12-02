# Liric

Liric is a C11 compiler/JIT for LLVM IR (`.ll`) and WebAssembly (`.wasm`).

## Build

```bash
cmake -S . -B build -G Ninja
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

### WITH_LIRIC `-c` sidecars

In WITH_LIRIC AOT no-link flows, `-c` emits:

- `<obj>.liric_blob`
- `<obj>.liric_ll`

Direct policy typically emits non-empty blob packages. IR policy may emit an
empty-but-valid blob package while carrying code in `.liric_ll`; no-link
object-sidecar executable emission supports both forms.

## Architecture

Input arrives as LLVM IR text or bitcode, WebAssembly, calls to the session API
(`include/liric/liric_session.h`) or calls to the LLVM C++ compatibility layer
(`include/liric/llvm/`) that LFortran `WITH_LIRIC` builds use. The policy
decides how the compatibility layer routes IR:

- `direct`: function-by-function session API calls
- `ir`: the full module is built and then compiled at once

The backend turns IR into machine code:

- `isel`: instruction selection and encoding for x86_64, aarch64 and riscv64
- `copy_patch`: selects the same code generator as `isel`
- `llvm`: hands the IR to LLVM ORC (requires `WITH_REAL_LLVM_BACKEND=ON`)

### Thread-local globals

LLVM IR `thread_local` globals and the LLVM compatibility API use emulated TLS
with the GCC/compiler-rt `__emutls_get_address` ABI. Each thread receives its own
aligned storage and a copy of the constant initializer. General-dynamic,
local-dynamic, initial-exec and local-exec model selections preserve the same
storage semantics through this lowering. Object files share control symbols
across translation units; `lr_jit_get_symbol` returns the calling thread's address.

Linux native executables load `libgcc_s.so.1` when TLS is used and `libgomp.so.1`
when OpenMP functions are imported. This requires those runtime libraries on the
execution host. Native ELF TLS relocations and interoperability with compiler
objects using native TLS are not implemented; use emulated TLS in both objects.
The registered TLS tests cover both native compilation modes, LLVM bitcode,
IR serialization, separately emitted objects and a no-link OpenMP executable.
