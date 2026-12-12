# shapelib-rs: project setup before the Claude Code prompt

Goal: a fork of shapelib with a Cargo workspace next to the C code, strict unsafe lints, CI for both C and Rust, Miri, dependency checks and a local command that runs the same checks as CI.

I tested the CMake build, the C tests and the Rust workspace config below on Rust 1.97. I didn't run the GitHub Actions file, Miri or cargo-deny.

## What shapelib already gives you

- `cmake` builds the library, the tools (`shpdump`, `dbfdump`, ...) and the tests.
- `ctest` runs 10 tests: golden-output tests (`test1` to `test3` compare `shpdump`/`dbfdump` output with `tests/expect*.out`), GoogleTest unit tests (`dbf_test`, `shp_test`, `sbn_test`, ...) and a Google Benchmark (`shp_bench`, about 20 s).
- So you **already have** a parity harness and a C benchmark baseline. The golden tests are your differential tests: when a Rust module replaces a C module, the same `ctest` must still pass.

## Step 0: Tools (once)

```bash
rustup update stable
rustup toolchain install nightly --component miri   # Miri only
cargo install --locked cargo-deny just
# cmake, a C/C++ compiler, gdb or lldb: from your package manager
```

## Step 1: Fork and clone

```bash
# On GitHub: fork OSGeo/shapelib as tasarma/shapelib-rs
git clone git@github.com:tasarma/shapelib-rs.git && cd shapelib-rs
git remote add upstream https://github.com/OSGeo/shapelib.git
git switch -c setup/rust-workspace
```

## Step 2: Check that the C baseline is green

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure -E shp_bench   # 9 tests
mkdir -p docs && ctest --test-dir build -R shp_bench -V > docs/bench-c-baseline.txt   # save the C numbers
```

If something fails here, fix it before you write any Rust.

## Step 3: Pin the toolchain

`rust-toolchain.toml`:

```toml
[toolchain]
channel = "1.97.0"            # your current stable: rustc --version
components = ["rustfmt", "clippy"]
```

Pinned means the same compiler locally and in CI. Bump it on purpose in its own PR.

## Step 4: Workspace layout

```
shapelib-rs/
  *.c, *.h, CMakeLists.txt, tests/    C code, untouched
  Cargo.toml                          workspace root
  crates/
    shapelib-core/                    pure Rust logic, #![forbid(unsafe_code)], Miri runs here
    shapelib-ffi/                     extern "C" layer, staticlib linked into the C build
```

Why two crates: Miri can't run the C side, so keep the parsing logic free of FFI. `unsafe` then lives in one small crate that is easy to review.

```bash
mkdir -p crates/shapelib-core/src crates/shapelib-ffi/src
```

Root `Cargo.toml` (lints are from Mainmatter chapter 3, section 04, plus the pointer lints it recommends):

```toml
[workspace]
resolver = "3"
members = ["crates/*"]

[workspace.package]
version = "0.1.0"
edition = "2024"
rust-version = "1.97"
license = "MIT"
repository = "https://github.com/tasarma/shapelib-rs"
publish = false

[workspace.dependencies]
shapelib-core = { path = "crates/shapelib-core" }

[workspace.lints.rust]
unsafe_op_in_unsafe_fn = "deny"
missing_debug_implementations = "warn"

[workspace.lints.clippy]
undocumented_unsafe_blocks = "warn"
multiple_unsafe_ops_per_block = "warn"
unnecessary_safety_doc = "warn"
ptr_as_ptr = "warn"
ptr_cast_constness = "warn"
cast_ptr_alignment = "warn"
transmute_ptr_to_ptr = "warn"
borrow_as_ptr = "warn"
unwrap_used = "warn"
panic = "warn"

[profile.release]
debug = true          # symbols for gdb/lldb and profiling
```

`clippy.toml` (lets tests use `unwrap` and `panic`):

```toml
allow-unwrap-in-tests = true
allow-expect-in-tests = true
allow-panic-in-tests = true
```

`rustfmt.toml`:

```toml
edition = "2024"
```

`crates/shapelib-core/Cargo.toml`:

```toml
[package]
name = "shapelib-core"
description = "Pure-Rust Shapefile and DBF logic. No FFI, no unsafe."
version.workspace = true
edition.workspace = true
rust-version.workspace = true
license.workspace = true
publish.workspace = true

[lints]
workspace = true
```

`crates/shapelib-core/src/lib.rs`:

```rust
//! Pure-Rust Shapefile and DBF logic. Miri runs on this crate.
#![forbid(unsafe_code)]
```

`crates/shapelib-ffi/Cargo.toml`:

```toml
[package]
name = "shapelib-ffi"
description = "C ABI layer: exposes Rust ports of shapelib functions to C."
version.workspace = true
edition.workspace = true
rust-version.workspace = true
license.workspace = true
publish.workspace = true

[lib]
crate-type = ["staticlib", "rlib"]   # .a for the C build, rlib for Rust tests

[dependencies]
shapelib-core.workspace = true

[lints]
workspace = true
```

`crates/shapelib-ffi/src/lib.rs`:

```rust
//! C ABI layer. Every `unsafe` block needs a `// SAFETY:` comment.
```

Check:

```bash
cargo fmt --all -- --check
cargo clippy --workspace --all-targets -- -D warnings
cargo test --workspace
cargo build && ls target/debug/libshapelib_ffi.a
```

Don't wire the `.a` into CMake yet. That is the first story (F2), and you'll do it after reading chapter 3, section 01.

## Step 5: Dependency checks (cargo-deny)

```bash
cargo deny init      # writes deny.toml with the current format
```

Then edit `deny.toml`:
- `[licenses] allow = ["MIT", "Apache-2.0", "BSD-3-Clause", "ISC", "Unicode-3.0", "Zlib"]`
- `[bans] multiple-versions = "warn"`, `wildcards = "deny"`, `allow-wildcard-paths = true` (needed for the path dependency between your crates)
- `[sources] unknown-registry = "deny"`, `unknown-git = "deny"`

```bash
cargo deny check
```

## Step 6: One local command (`justfile`)

```make
default: ci

# Same checks as CI
ci: c-test fmt lint test doc deny

c-test:
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
    cmake --build build -j
    ctest --test-dir build --output-on-failure -E shp_bench

fmt:
    cargo fmt --all -- --check

lint:
    cargo clippy --workspace --all-targets -- -D warnings

test:
    cargo test --workspace

doc:
    RUSTDOCFLAGS="-D warnings" cargo doc --workspace --no-deps

deny:
    cargo deny check

miri:
    cargo +nightly miri test -p shapelib-core

bench-c:
    ctest --test-dir build -R shp_bench -V
```

Run `just` before every push.

## Step 7: Pre-commit hook (fast checks only)

`.githooks/pre-commit`:

```bash
#!/usr/bin/env bash
set -euo pipefail
cargo fmt --all -- --check
cargo clippy --workspace --all-targets -q -- -D warnings
```

```bash
chmod +x .githooks/pre-commit
git config core.hooksPath .githooks
```

## Step 8: CI (`.github/workflows/ci.yml`)

```yaml
name: CI
on:
  push:
    branches: [master]
  pull_request:

concurrency:
  group: ci-${{ github.ref }}
  cancel-in-progress: true

env:
  CARGO_TERM_COLOR: always

jobs:
  c-tests:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v5
      - run: cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
      - run: cmake --build build -j
      - run: ctest --test-dir build --output-on-failure -E shp_bench

  rust:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v5
      - run: rustup toolchain install      # installs the version in rust-toolchain.toml
      - uses: Swatinem/rust-cache@v2
      - run: cargo fmt --all -- --check
      - run: cargo clippy --workspace --all-targets -- -D warnings
      - run: cargo test --workspace
      - run: cargo doc --workspace --no-deps
        env:
          RUSTDOCFLAGS: -D warnings

  miri:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v5
      - uses: dtolnay/rust-toolchain@nightly
        with:
          components: miri
      - uses: Swatinem/rust-cache@v2
      - run: cargo +nightly miri test -p shapelib-core

  deny:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v5
      - uses: EmbarkStudios/cargo-deny-action@v2
```

Later stories add jobs here: the hybrid C+Rust build running the same `ctest`, an AddressSanitizer build, and a benchmark comparison. Add them when a story needs them, not now.

## Step 9: Dependabot (`.github/dependabot.yml`)

```yaml
version: 2
updates:
  - package-ecosystem: cargo
    directory: /
    schedule:
      interval: weekly
  - package-ecosystem: github-actions
    directory: /
    schedule:
      interval: weekly
```

## Step 10: Repo hygiene

- `.gitignore`: add `/target` and `/build`. **Commit `Cargo.lock`.** It keeps builds reproducible, and CI caches on it.
- README: add a short "Rust migration (learning fork)" section at the top. Say that it's a fork of OSGeo/shapelib, the goal, what is ported so far, how to run `just`, and that shapelib's licenses are unchanged.
- GitHub settings: protect `master`, require the 4 CI checks, allow squash merge only, delete branches after merge. One branch and one PR per story.

## Step 11: Commit and verify

```bash
just                       # all green locally
git add -A && git commit -m "Add Rust workspace, lints, CI and dependency checks"
git push -u origin setup/rust-workspace
# Open a PR, check that all 4 jobs pass, squash-merge
```

## Step 12: Adjust the Claude Code prompt

In the prompt, replace the F1 line with:

> **F1 Baseline and safety net:** Mostly done in setup (workspace, lints, CI, cargo-deny, `just`). The remaining work: document what the existing `ctest` golden tests and GoogleTest tests cover for the read paths, add tests where coverage is missing, save the `shp_bench` baseline, and add a Debug build guide for gdb/lldb.

Also tell Claude: "Don't create a new differential harness. Use the existing ctest suite and add tests to it."
