# Development

## Repository layout and compatibility

Keep mechanical moves in their own commit so changes to the implementation can be reviewed separately.

Preserve the SwiftPM product and module names, public C APIs, and the exports of `ou-render.wasm`.
When moving DSP code, preserve operation
order, floating-point precision, rounding and random-number behavior.

## Build and test

Run the native tests with SwiftPM. After a C or C++ change, run both sanitizers separately.

```sh
swift test
swift test --sanitize address
swift test --sanitize thread
```

On Linux, XCTest itself leaks. Use `swift test --sanitize address --disable-xctest` there; the tests do not need XCTest.

Rebuild `wasm/ou-render.wasm` and commit it with the source change. This needs Node.js and the version of Zig that
[wasm/requirements.txt](wasm/requirements.txt) pins. Install Zig once, and again when that file changes:

```sh
python3 -m venv .venv
.venv/bin/pip install -r wasm/requirements.txt
```

Then run these from the repository root.

```sh
ZIG=".venv/bin/python -m ziglang" wasm/build.sh
node wasm/test-phrase.mjs
node wasm/test-separation.mjs
node wasm/test.mjs
```

Without `ZIG`, the script takes `zig` from the `PATH`. It stops if the version is another one.
`wasm/build.sh` also writes `wasm/ou-render.LICENSES.txt`. After a change to the notices or licenses alone, run
`node wasm/build-licenses.mjs` and commit the result. Do not edit the file by hand.

To compare synthesis against OpenUtau's bundled worldline.wasm, run `node wasm/compare.mjs /path/to/OpenUtau`.

The CLASSIC tests use synthetic audio. Native and wasm outputs should match for simple and convergence.
Coalesce and Hifisampler allow small rounding differences from math library functions.

For every pull request and push to `main`, [CI](.github/workflows/ci.yml) runs the Swift tests on Linux, builds the package
with the oldest supported Swift version, and fails if the files in `wasm/` do not match a fresh build. The
[wasm tests](.github/workflows/wasm.yml) and the comparison with OpenUtau run when `wasm/` or a test fixture changes.
If they do not match on `main`, CI also opens a pull request that updates them. Its checks start after someone approves them there.
Nothing is built for Apple platforms, so run `swift test` on a Mac as well.

## Updating upstream code

The OpenUtau import and ports are based on `0fe7964`, which the wasm workflow names too. Check [the upstream revisions and local changes](THIRD_PARTY_NOTICES.md)
before updating. Keep the independent `natural_spline` implementation in place of upstream's GPL spline.h, and preserve WORLD's
thread-local random state for parallel synthesis.

Keep OpenUtau imports and ports in `OpenUtau/` and vendored dependencies in `Vendor/`, with libgvps inside libpyin.
Use vendor APIs where possible. Keep `Sources/Shared` independent of the other components and reserve it for
original MIT-licensed code. Record upstream revisions, local patches and attribution in the third-party notices.

## Hifisampler license boundary

Keep the Apache-2.0-derived implementation and its adaptations under `Hifisampler/`. Preserve the file-level
notices for the other upstream sources there and mark changes to Apache-licensed files. See the
[component license](Hifisampler/LICENSE) and [third-party notices](THIRD_PARTY_NOTICES.md).

As a project rule, keep the other library targets buildable without COuHifisampler. Hifisampler can use original
MIT-licensed utilities from `Sources/Shared`. Keep code copied or translated from Hifisampler out of that directory,
`OpenUtau/` and `Vendor/`, even when the same operation would be useful in another target.

Keep Hifisampler-specific Swift tests and their fixtures in `Hifisampler/Tests/`. Both are distributed under Apache-2.0.
When adding upstream test code or fixtures, record their source and preserve their license and notices.
