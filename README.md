# Backage

Backage is a C++26 cross-platform project for local-network peer discovery and
direct client-to-client file and directory transfer.

- Windows: client applications only (`BackageClientTui`, `BackageClientGui`,
  `BackageClientCli`).
- Linux: client applications plus the dedicated `BackageSever`.
- All project libraries are static libraries.
- File paths are handled as UTF-8 outside the filesystem API. On Windows they
  are converted to wide-character paths; on Linux they remain UTF-8 byte paths.

## Requirements

| Dependency | Version |
| --- | --- |
| CMake | 4.5 or newer |
| MSVC | Visual Studio 2026 Build Tools, x64 |
| GCC / Clang | C++26 support (`-std=c++26`) |
| Ninja / Make | Optional, depending on the generator |

## Quick Start

The normal Windows build has one build directory with two configurations:

```powershell
cmake --preset vs2026-x64

# Debug: runtime checks and warnings treated as errors
cmake --build --preset vs2026-debug
ctest --preset vs2026-test-debug

# Release: optimized build, warnings remain warnings
cmake --build --preset vs2026-release
ctest --preset vs2026-test-release
```

Linux:

```bash
cmake --preset linux-release
cmake --build --preset linux-build-release
ctest --preset linux-test
```

Without presets:

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Build outputs:

```text
build/vs2026-x64/bin/Debug/
build/vs2026-x64/bin/Release/
build/linux-release/bin/Release/
```

## Build Targets

| Target | Type | Default | CMake option | Description |
| --- | --- | --- | --- | --- |
| `BackageSever` | executable | Linux only | `BACKAGE_BUILD_SERVER` | Dedicated server; disabled on Windows |
| `BackageClientCli` | executable | ON | `BACKAGE_BUILD_CLIENT_CLI` | Command-line client |
| `BackageClientTui` | executable | ON | `BACKAGE_BUILD_CLIENT_TUI` | FTXUI terminal client |
| `BackageClientGui` | executable | ON | `BACKAGE_BUILD_CLIENT_GUI` | Win32 GUI / Linux placeholder |
| `backage_core` | static library | fixed | - | Logging and core support |
| `backage_protocol` | static library | fixed | - | Wire framing and message types |
| `backage_net` | static library | fixed | - | TCP, UDP, and local address helpers |
| `backage_discovery` | static library | fixed | - | UDP discovery and handshake |
| `backage_transfer` | static library | fixed | - | File and directory transfer |
| `backage_client_core` | static library | fixed | - | Client settings, peers, and task records |

`BackageSever` is intentionally spelled exactly as shown.

## Compiler Settings

### Debug

```text
MSVC:  /Od /RTC1 /sdl /Zi /W4 /WX /MTd
GCC:   -O0 -g3 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
```

Debug treats warnings as errors.

### Release

```text
MSVC:  /O2 /Ob2 /Oi /Ot /Oy /GF /Gy /Gw /GL
       /LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO /MT
GCC:   -O3 -DNDEBUG -ffunction-sections -fdata-sections
       -Wl,--gc-sections
```

Release does not treat warnings as errors.

### Static Linking

- `BUILD_SHARED_LIBS=OFF`
- MSVC static runtime: `/MT` in Release, `/MTd` in Debug
- MinGW: `-static -static-libgcc -static-libstdc++`

## C++26 Configuration

CMake 4.5 does not yet expose a usable C++26 standard feature for all supported
MSVC probes. `cmake/BackageCXX26.cmake` therefore uses C++23 as the CMake
feature level and supplies the real compiler option explicitly:

- MSVC: `/std:c++latest`
- GCC/Clang: `-std=c++26`

Module scanning is disabled (`CMAKE_CXX_SCAN_FOR_MODULES OFF`).

## Directory Structure

```text
Backage/
├── CMakeLists.txt
├── CMakePresets.json
├── LICENSE
├── README.md
├── cmake/
├── include/backage/
├── src/
├── apps/
├── tests/
├── thirdparty/
├── tools/
└── docs/
```

`docs/` contains design documents and task records, including
`docs/DirectoryTransferDesign.md`.

## Third-Party Dependencies

Most third-party libraries are Git submodules. SQLite is kept directly in the
repository as its amalgamation files.

Submodules:

```text
thirdparty/asio
thirdparty/BLAKE3
thirdparty/doctest
thirdparty/FTXUI
thirdparty/glaze
thirdparty/quill
thirdparty/wasm-micro-runtime
thirdparty/webview
```

Direct files:

```text
thirdparty/sqlite/sqlite3.c
thirdparty/sqlite/sqlite3.h
thirdparty/sqlite/shell.c
thirdparty/sqlite/sqlite3ext.h
```

Clone with submodules:

```bash
git clone --recurse-submodules git@github.com:ST-Trace/Backage.git
```

Update an existing checkout:

```bash
git submodule update --init --recursive
```

Third-party build options are defined in `thirdparty/CMakeLists.txt`:

| Option | Default | Description |
| --- | --- | --- |
| `BACKAGE_WITH_ASIO` | ON | Expose Asio headers |
| `BACKAGE_WITH_GLAZE` | ON | Expose glaze headers |
| `BACKAGE_WITH_FTXUI` | ON | Build FTXUI static libraries |
| `BACKAGE_WITH_WAMR` | ON | Build WAMR static library |
| `BACKAGE_WITH_QUILL` | ON | Expose Quill headers |
| `BACKAGE_WITH_SQLITE3` | ON | Build SQLite static library |
| `BACKAGE_WITH_BLAKE3` | ON | Build BLAKE3 static library |
| `BACKAGE_WITH_DOCTEST` | ON | Expose doctest and main |

## Application Overview

### Main Screen

The TUI main screen provides Online, Local, Settings, and Exit.

### Local Discovery

- UDP port `3901`
- IPv4 multicast group `239.255.0.39`
- IPv6 multicast group `ff02::3c5f:b27a:85ad` by default
- Discovery listens on both IPv4 and IPv6
- Manual peers are stored in SQLite in four lists:
  Anonymous IPv4, Anonymous IPv6, Real-name IPv4, Real-name IPv6
- Anonymous and real-name handshakes are supported

### File Transfer

- TCP port `3902`
- Dual-stack IPv4/IPv6 listener
- Asio coroutine data path (`asio::awaitable`, `co_spawn`)
- 64 KiB application chunks
- One chunk in flight at a time for backpressure
- BLAKE3 content hash
- Receiver writes a `.part` file before renaming
- Receiver writes a `.info` JSON sidecar with sender, size, hash, and time
- Connect timeout: 10 seconds
- Network/file operation timeout: 30 seconds
- Send cancellation and graceful server shutdown

### Directory Transfer

- TCP port `3903`
- Directory manifest with relative paths, types, sizes, modification times,
  and per-file BLAKE3
- Receiver stages the tree in `<root>.part`
- Manifest validation, per-file hash validation, and final rename
- State machine:

```text
Idle -> Offering -> AwaitingConsent -> SendingManifest
     -> AwaitingManifestAck -> SendingFiles -> AwaitingComplete
     -> Completed
```

Any failure goes to `Failed`; cancellation goes to `Cancelled`.

### Transfer Task Records

SQLite table `transfer_tasks` stores both send and receive tasks:

```text
type / status / initiator / peer_id / peer_name / local_path / note /
created_at / updated_at
```

Task types:

```text
FileSend = 0
FileReceive = 1
DirectorySend = 2
DirectoryReceive = 3
```

Status values are stored as integers:

```text
Unknown = 0
Pending = 1
Success = 2
Failed = 3
```

### Local Hash Calculation

The Local page provides file/directory hash calculation:

- File: BLAKE3 plus a `.info` file.
- Directory: `<folder>_directory_hash.txt` and
  `<folder>_directory_state.txt`.

The directory hash report uses a tree layout. Every file line is followed by
`-<BLAKE3>`. The state file records the completion time and the BLAKE3 of the
directory hash file.

### Async Network

- TCP: Asio `awaitable` and `co_spawn` through `AsyncTcpClient` and
  `AsyncTcpListener`
- UDP discovery: coroutine `async_receive_from` and `async_send_to`
- Synchronous TCP/UDP interfaces remain available for simple cases and tests

### Logging

Quill is used as the C++ logging library.

- New log file per launch:
  `logs/<program>_YYYYMMDD_HHMMSS_mmm_<pid>.log`
- Format: `timestamp [level] message`
- Debug CLI/server: console and file
- Debug TUI/GUI: file only to avoid corrupting the UI
- Release: file only
- Environment variables:
  - `BACKAGE_LOG_DIR`
  - `BACKAGE_LOG_LEVEL` (`trace`, `debug`, `info`, `warning`, `error`, `off`)
  - `BACKAGE_LOG_CONSOLE=1` for Debug console output

## Protocol

Header definitions: `include/backage/protocol/Message.hpp`

```cpp
typedef struct alignas(16) BackageHeader {
    std::uint32_t Magic;
    std::uint32_t Type;
    std::uint64_t Length;
} BackageHeader;
```

- 16-byte fixed header
- Little-endian fields, encoded explicitly
- `Magic` identifies the sender:
  - `BakC = 0x436B6142`
  - `BakS = 0x536B6142`
- `Type` uses `BackgeType`
- Maximum payload: 1 MiB
- `Decode` returns `Consumed` for stream framing

### BackgeType

`BackgeType` is a strongly typed `enum class`. Client-to-client transfer IDs
use the `CTC_*` range:

```text
2048..2055  general CTC operations
2056        connection hello
2057..2065  file transfer
2066..2077  directory transfer
```

### Chunking and Buffering

- File and directory chunks carry 64 KiB of content per frame.
- The Backage frame header is separate from the TCP segmentation performed by
  the operating system.

## Network Interfaces

| Class | Purpose | Main methods |
| --- | --- | --- |
| `TcpClient` | Connected TCP client | `Connect`, `Send`, `Receive`, `Close`, `IsOpen` |
| `TcpListener` | TCP accept loop | `Listen`, `Accept`, `Close`, `LocalPort` |
| `UdpSocket` | Connectionless UDP | `Bind`, `SendTo`, `ReceiveFrom`, `Close` |

## Firewall

Windows firewall scripts are in `tools/`:

```text
tools/RegisterBackageFirewall.cmd
tools/RemoveBackageFirewall.cmd
```

`Register` scans for `BackageClient*.exe` next to the script; when run from
`tools`, it recursively scans the project `build` directory. It creates inbound
UDP/TCP allow rules for every discovered client.

`Remove` removes all rules whose names contain `BackageClient`.

Both scripts require an Administrator command prompt.

For discovery and transfer, allow:

```text
UDP 3901
TCP 3902
TCP 3903
```

## CMake Options

| Option | Default | Description |
| --- | --- | --- |
| `BUILD_TESTING` | ON | Build and register CTest tests |
| `CMAKE_INSTALL_PREFIX` | Platform default | Installation prefix |

Install:

```powershell
cmake --install build/vs2026-x64 --config Release
```

## Testing

CTest currently contains 8 tests:

```text
backage.protocol
backage.command_line
backage.client_core
backage.net
backage.discovery
backage.blake3
backage.transfer
backage.directory_transfer
```

They cover protocol framing, command-line handling, client settings and manual
peers, synchronous/asynchronous networking, UDP discovery, anonymous/real-name
handshakes, BLAKE3 vectors, file transfer, directory transfer, and task
records.

## Known Limitations

- C++26 support on MSVC is currently `/std:c++latest` preview mode.
- `BackageClientGui` uses Win32 on Windows and is a console placeholder on
  Linux. `thirdparty/webview` is not wired into the GUI build.
- C++ modules (`import std`) are not used; module scanning is disabled.
- Directory transfer is currently sequential per file and does not support
  resume.
- Custom receive paths and full verification policies are not implemented yet.
- The current release does not use Werror; Debug treats warnings as errors,
  Release allows warnings.
