# Dependencies

Machine-readable inventory: [sbom.cdx.json](sbom.cdx.json) (CycloneDX 1.6).
The `deps/sbom` test checks the vendored files against the hashes recorded
there, so the SBOM cannot silently go stale. Update both together.

## Vendored (compiled into pasic.so)

| Component | Version | License | Location | Used for |
|---|---|---|---|---|
| [miniaudio](https://github.com/mackron/miniaudio) | 0.11.26 (commit `877ea4a`) | Unlicense OR MIT-0 | `third_party/miniaudio/` (unmodified) | Audio output for `PLAY`, `SOUND`, `BEEP` (console capability, DESIGN.md §14.9) |

miniaudio is a single C file. `src/runtime/miniaudio_impl.cpp` compiles it with
decoding, encoding, the engine, and the null backend disabled. It loads the
platform's audio system at run time with `dlopen()`, so neither building nor
loading pasic.so needs audio libraries; without them, PASIC plays silently.

Updating: download `miniaudio.h` and `LICENSE` from a release tag, replace the
files, update the version, commit, and hashes in `sbom.cdx.json`,
`third_party/miniaudio/README.md`, and this file, then run the tests.

## Statically linked (compiled into pasic.so)

| Component | Version | License | Used for |
|---|---|---|---|
| [libc++, libc++abi](https://libcxx.llvm.org) (LLVM) | 21.1.8 (as packaged in the build image, `libc++-21-dev`) | Apache-2.0 WITH LLVM-exception | The C++ standard library, used through `import std;` |

The extension links libc++ statically and hides its symbols
(`-static-libstdc++ -Wl,--exclude-libs,ALL`, `pasic.so` exports only
`get_module`), so it can share a process with PHP and extensions that use
libstdc++, and hosts need no libc++ package. The LLVM exception waives the
Apache-2.0 attribution requirements for these runtime library parts in
binary form. The `pasic` CLI and the unit tests link libc++ dynamically.

## Build and host requirements (not distributed)

| Dependency | Version | License | Purpose |
|---|---|---|---|
| PHP (`php8.4-dev`, `php8.4-cli`) | 8.4 | PHP-3.01 | Headers for the extension; host that runs it |
| C++ compiler | clang (tested with 21), C++23 with named modules | — | Build |
| libc++ with module sources (`libc++-dev`, `libc++abi-dev`) | matching clang | Apache-2.0 WITH LLVM-exception | Standard library and its `std` module |
| CMake, Ninja | CMake 3.28+ | — | Build (Ninja is required for modules) |
| pthreads, libdl, libm | system | — | Linked for miniaudio's audio thread and `dlopen()` |

## Optional at run time

| Library | Platform | Purpose |
|---|---|---|
| libpulse (PipeWire or PulseAudio), libasound (ALSA), JACK | Linux | Audio output |
| PHP's PDO SQLite driver (`php8.4-sqlite3`, PHP-3.01; SQLite is public domain) | any | Only for `examples/addressbook.bas` and its test, which is skipped without it |
| Common PHP extensions: mbstring, intl (ICU), XML (libxml2), cURL, BCMath, GMP, zip (libzip), readline (libedit); opcache | any | Enabled in the development container for PHP interop and examples; PASIC itself needs none of them |
| CoreAudio | macOS | Audio output |
| WASAPI / DirectSound / WinMM | Windows | Audio output |

The development container also includes valgrind (GPL-2.0) and gdb (GPL-3.0)
for checking the extension; they are tools, not dependencies.

The development container includes `libpulse0` and `libasound2t64`, so
`./pasic-run` can play sound through the host's PipeWire or PulseAudio
server.
