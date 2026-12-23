# Third-Party Dependencies

The third-party libraries are managed as separate Git submodules under this
directory. CMake never downloads source code during configuration.

## Current Dependencies

| Directory | Type | CMake target | Status |
| --- | --- | --- | --- |
| `asio/` | header-only | `Backage::Asio` | integrated, `ASIO_STANDALONE` |
| `glaze/` | header-only | `Backage::Glaze` | integrated |
| `FTXUI/` | source, static library | `Backage::FTXUI` | integrated |
| `wasm-micro-runtime/` | source, static library | `Backage::WAMR` | integrated, interpreter mode |
| `quill/` | header-only | `Backage::Quill` | integrated, C++ async logger |
| `sqlite/` | amalgamation source, static library | `Backage::SQLite3` | integrated |
| `BLAKE3/` | source, static library | `Backage::BLAKE3` | integrated, pure C |
| `doctest/` | test framework | `Backage::Doctest` | integrated |
| `webview/` | source | not integrated | pending GUI decision |

SQLite is kept directly in the main repository as amalgamation files. The
other libraries are Git submodules.

Build all integrated third-party static libraries on Windows:

```powershell
cmake --build --preset vs2026-release --target backage_thirdparty_all
```

On Linux:

```bash
cmake --preset linux-release
cmake --build --preset linux-build-release --target backage_thirdparty_all
```

Libraries are placed under the normal per-configuration output directories.

## Third-Party Options

| Option | Default | Description |
| --- | --- | --- |
| `BACKAGE_WITH_ASIO` | ON | Expose Asio headers |
| `BACKAGE_WITH_GLAZE` | ON | Expose glaze headers |
| `BACKAGE_WITH_FTXUI` | ON | Build the three FTXUI static libraries |
| `BACKAGE_WITH_WAMR` | ON | Build the WAMR static library |
| `BACKAGE_WITH_QUILL` | ON | Expose Quill headers |
| `BACKAGE_WITH_SQLITE3` | ON | Build SQLite static library |
| `BACKAGE_WITH_BLAKE3` | ON | Build BLAKE3 static library |
| `BACKAGE_WITH_DOCTEST` | ON | Expose doctest and main |

Asio, glaze, and Quill are header-only and do not produce standalone `.lib`
files, but they are compiled into the executables that use them.

## CMake Target Usage

```cmake
target_link_libraries(BackageClientTui PRIVATE Backage::FTXUI)
target_link_libraries(BackageSever PRIVATE Backage::WAMR)
```

## Rules

- All third-party libraries are static or header-only.
- Project targets must not link shared third-party libraries.
- Third-party source is not downloaded at configure time.
