# AGENTS.md

Guidance for AI agents working in this repository.

- This is a Kode plugin (`../kode`). It follows Kode's
  `AGENTS.md` rules: C++23 and Qt 6.12, Kode's C++ rules (no raw owning
  pointers, no `shared_ptr`, no exceptions, brace initialization, Qt's
  integer types, `std::ranges`), `.clang-tidy` clean, qmllint clean, and
  the formatting of Kode's `tools/format-code.sh` (`.clang-format`,
  `.qmlformat.ini`). Respond in Portuguese; code, comments and commits are
  in English. Never add AI attribution trailers to commits.
- It sees only Kode's SDK (`Kode.Sdk`, `<Kode/Sdk/…>`), never Kode's own
  modules. Something it needs from Kode goes into the SDK first, in
  `../kode/sdk`.
- It adds to the CMake plugin (`../kode-cmake`) through the SDK's build
  extensions (`<Kode/Sdk/Builds.h>`) only, never its types.
- `README.md` describes the layout. Build and test as it says. Lint with
  `cmake --build build --target all_qmllint` and `clang-tidy -p build
  --config-file=.clang-tidy --extra-arg=-isysroot$(xcrun --show-sdk-path)
  <file>`.
