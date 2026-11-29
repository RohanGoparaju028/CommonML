# CommonML

CommonML (`cml`) is a statically typed, Hindley-Milner functional systems programming language whose **compiler, build system, test runner, and package manager are self-hosted in CommonML itself**. It emits **LLVM IR** (with portable C99 and Apple Silicon Mach-O backends) linked against a compact C99 runtime ([runtime/cml_rt.c](runtime/cml_rt.c))—with **no CMake required**.

> **Note:** CommonML (including its compiler, runtime, and tooling) is built with AI.

## Features

- **Self-Hosted CommonML Compiler**: Lexer, parser, module loader, Hindley-Milner typechecker, package manager, and LLVM IR code generator written in CommonML (`main.cml`, `pkg.cml`, `lexer.cml`, `parser.cml`, `module_loader.cml`, `typecheck.cml`, `llvm_codegen.cml`).
- **Built-In Build System & Package Manager (`build.cml`)**: `cml build`, `cml run`, `cml test`, `cml check`, `cml new`, `cml init`, `cml add`, `cml install`, `cml pkg list`, and `cml self-host` are all implemented natively inside `cml`.
- **Native Code Generation**: Emits LLVM IR (`.ll`) compiled via `clang`/`llc`, portable C99 (`.c`) via `c_backend.cml`, or direct Mach-O `arm64` object files on Apple Silicon (`arm64.cml`, `macho.cml`).
- **Systems & Functional Programming**: First-class curried closures, ADTs, `struct` records, `match`, `let rec`, `defer` cleanup, explicit heap lifetimes (`new`, `close`, `*T`, `->`), C FFI (`extern func`), loops, and `Vector`/`Dict`/`Set` collections.
- **Standard Library**: `std/core`, `std/math`, `std/io`, `std/json`, `std/console`, `std/net`, and `std/http` in `stdlib/`.

## Quick Install

Install `cml` globally via the deployed installer scripts (or from [GitHub Releases](https://github.com/RohanGoparaju028/CommonML/releases)):

```sh
# macOS / Linux
curl -fsSL https://rohangoparaju028.github.io/CommonML/install.sh | sh
```

```powershell
# Windows (PowerShell)
irm https://rohangoparaju028.github.io/CommonML/install.ps1 | iex
```

## Bootstrapping, Installing & Building From Source (No CMake)

On a fresh clone, bootstrap and install `cml` into `~/.local/bin` (already on `PATH` on most systems, or set `PREFIX=/usr/local`):

```sh
# macOS / Linux
./bootstrap-native
./install.sh

# Windows
bootstrap-native.cmd
install.cmd
```

Once installed, use `cml` globally from any directory just like `cargo`:

```sh
cml new my_app
cd my_app
cml build
cml test
cml run
```

Inside the CommonML repository itself:

```sh
cml test         # Run the compiler, LLVM/C99 emission, examples, and stdlib tests
cml build        # Rebuild the compiler itself from build.cml / main.cml
cml self-host    # Rebuild cml (pass --update-seed to refresh runtime/cml_seed.c)
```

## Quick Start

```sh
# Run an example directly
./cml run examples/add.cml
./cml run examples/arguments.cml -- 12 10 8

# Compile to a standalone native executable
./cml -o hello examples/add.cml
./hello

# Emit LLVM IR (.ll) or portable C99 (.c)
./cml --emit-llvm -o add.ll examples/add.cml
./cml --emit-c -o add.c examples/add.cml

# Typecheck only
./cml check examples/add.cml
```

## Package Manager (`build.cml`)

```sh
cml new my_lib --lib
cml new my_app
cd my_app
cml add my_lib --path ../my_lib
cml install
cml build
cml test
cml run -- arg1 arg2
```

## Project Layout

```text
build.cml             CommonML's own project build manifest
main.cml              Compiler CLI, build/test runner & driver
pkg.cml               Package manager & build.cml manifest engine
ast.cml               AST definitions
lexer.cml             Tokenizer & indentation tracker
parser.cml            Parser (modern & legacy syntax)
module_loader.cml     Import & package resolver / bundler
typecheck.cml         Hindley-Milner typechecker
llvm_codegen.cml      LLVM IR code generator & C FFI
c_backend.cml         Portable C99 backend from LLVM IR
arm64.cml / macho.cml Direct Apple Silicon Mach-O object emitter
runtime/
  cml_rt.h, cml_rt.c  Minimal C99 native runtime
  cml_seed.c          Generated C99 seed for zero-dependency bootstrapping
stdlib/               Standard library modules
examples/             Example CommonML programs
tests/                Native CommonML test suite
```
