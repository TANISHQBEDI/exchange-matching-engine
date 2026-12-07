# Contributing

## 1. Development environment

### Required tools

| Tool | Version | macOS (Homebrew) | Ubuntu |
|---|---|---|---|
| C++ compiler | GCC ≥ 12, Clang ≥ 15, AppleClang ≥ 15, MSVC 19.3x | Xcode Command Line Tools | `apt install g++-14` |
| CMake | ≥ 3.25 | `brew install cmake` | [cmake.org](https://cmake.org/download/) |
| Ninja | any | `brew install ninja` | `apt install ninja-build` |
| vcpkg | pinned via `vcpkg.json` | see below | see below |
| LLVM tools (clang-format, clang-tidy) | **23** | `brew install llvm` | [apt.llvm.org](https://apt.llvm.org) |
| pre-commit | any | `brew install pre-commit` | `pipx install pre-commit` |

### vcpkg (C++ package manager)

```bash
git clone https://github.com/microsoft/vcpkg ~/vcpkg
~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.zshrc   # or ~/.bashrc
```

Dependencies are declared in [`vcpkg.json`](vcpkg.json) and installed automatically the first time you configure. The `builtin-baseline` field pins exact versions, so every machine and CI get identical libraries.

### LLVM tools on macOS

Homebrew's LLVM is not put on `PATH` by default, to avoid clashing with Apple's clang. Expose only the tools:

```bash
brew install llvm
ln -s "$(brew --prefix llvm)/bin/clang-tidy" /opt/homebrew/bin/clang-tidy
ln -s "$(brew --prefix llvm)/bin/run-clang-tidy" /opt/homebrew/bin/run-clang-tidy
```

### Git hooks

```bash
pre-commit install          # formats and checks files on every commit
```

## 2. Build and test

All builds use [CMake presets](CMakePresets.json). Each preset builds into `build/<preset>/`.

| Preset | Use for |
|---|---|
| `debug` | Day-to-day development |
| `release` | Benchmarks |
| `profile` | Profiling (optimized + debug symbols) |
| `asan` | AddressSanitizer + UndefinedBehaviorSanitizer |
| `tsan` | ThreadSanitizer |
| `fuzz` | libFuzzer targets under ASan + UBSan (LLVM Clang only, see below) |

```bash
cmake --preset debug             # configure (first time takes a while: vcpkg builds GoogleTest)
cmake --build --preset debug     # build
ctest --preset debug             # run tests

cmake --workflow --preset debug  # all three in one go
```

Fuzzing ([libFuzzer](https://llvm.org/docs/LibFuzzer.html)) needs LLVM Clang. Apple's Xcode Clang does not ship libFuzzer, so on macOS use Homebrew's:

```bash
CXX=$(brew --prefix llvm)/bin/clang++ cmake --preset fuzz
cmake --build --preset fuzz
mkdir -p /tmp/corpus && cp tests/fuzz/corpus/price/* /tmp/corpus/
build/fuzz/tests/fuzz/price_parser_fuzz -max_total_time=60 /tmp/corpus
```

A failure writes a `crash-<hash>` file with the offending input. Re-run the fuzzer with that file as its only argument to reproduce it, then add the input as a unit test.

Static analysis:

```bash
run-clang-tidy -p build/debug -quiet "$PWD/(src|apps|tests)/.*\.cpp$"
```

### Editor setup

Every configure writes `build/<preset>/compile_commands.json`. Point your editor's C++ language server at it so it understands include paths and generated headers:

- **VS Code:** install the *clangd* extension and add `"clangd.arguments": ["--compile-commands-dir=build/debug"]` to settings.
- **CLion:** open the folder. CLion reads `CMakePresets.json` directly.

## 3. Workflow

The full rationale, with sources, is in [docs/GITHUB_GUIDELINES.md](docs/GITHUB_GUIDELINES.md). In short:

1. Create a branch from `main`: `feat/order-book`, `fix/fok-partial`, `docs/adr-0004`.
2. Commit using [Conventional Commits](https://www.conventionalcommits.org/):

   | Prefix | For |
   |---|---|
   | `feat:` | New functionality |
   | `fix:` | Bug fix |
   | `perf:` | Performance improvement (include numbers) |
   | `refactor:` | Code change with no behaviour change |
   | `test:` | Tests only |
   | `docs:` | Documentation only |
   | `build:` / `ci:` | Build system / CI |
   | `chore:` | Anything else |

3. Open a small pull request whose **title** is a Conventional Commit (it becomes the squash-merge commit). CI must be green: format, clang-tidy, build matrix, tests, sanitizers, CodeQL.
4. Update [CHANGELOG.md](CHANGELOG.md) under *Unreleased* for user-visible changes.

## 4. Code standards

Read [docs/CODING_STANDARDS.md](docs/CODING_STANDARDS.md) before writing code. Significant design decisions get an [ADR](docs/adr/).

## 5. Adding code

- **New source file in the core:** add it to `src/core/CMakeLists.txt`. Public headers go in `include/matching_engine/`.
- **New test file:** add it to `tests/CMakeLists.txt`. Name it `<unit>_test.cpp`.
