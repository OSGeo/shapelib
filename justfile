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
