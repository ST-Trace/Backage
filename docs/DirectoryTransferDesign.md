# Directory Transfer Design

## Scope

`TransferDirectory` is a separate operation from `TransferFile`.

- `TransferFile` accepts only a regular file.
- `TransferDirectory` accepts only a directory.
- The picker receives a `FilePickerKind` value:
  - `File`
  - `Directory`
  - `Any` (reserved; no current caller uses it)

The operation and the picker kind are independent parameters. A picker kind does
not silently convert a file into a directory or a directory into a file.

## Wire Ports

| Operation | Port |
| --- | --- |
| File transfer | TCP 3902 |
| Directory transfer | TCP 3903 |
| Discovery | UDP 3901 |

Both directory listeners bind IPv4 `0.0.0.0` and IPv6 `::` with
`v6_only=true`.

## Directory Manifest

The sender builds a complete manifest before connecting.

```cpp
struct DirectoryEntry {
    DirectoryEntryKind kind; // Directory or File
    std::string relative_path; // slash-separated, relative only
    std::uint64_t size;        // file bytes
    std::uint64_t modified_unix;
    std::string hash;          // BLAKE3 for files
};

struct DirectoryManifest {
    std::string root_name;
    std::uint64_t total_bytes;
    std::uint64_t file_count;
    std::uint64_t directory_count;
    std::vector<DirectoryEntry> entries;
};
```

Rules:

- Paths are relative and slash-separated.
- Absolute paths and `..` components are rejected.
- Symlinks are not followed.
- Every file is hashed before the offer is sent.
- Empty directories are explicit manifest entries.

## Protocol Frames

| ID | Frame | Purpose |
| --- | --- | --- |
| 2066 | `CTC_DIRECTORY_OFFER` | root name, counts, total bytes |
| 2067 | `CTC_DIRECTORY_ACCEPT` | receiver consent result |
| 2068 | `CTC_DIRECTORY_ENTRY` | one manifest entry |
| 2069 | `CTC_DIRECTORY_MANIFEST_END` | final counts |
| 2070 | `CTC_DIRECTORY_MANIFEST_ACK` | manifest validation result |
| 2071 | `CTC_DIRECTORY_FILE_BEGIN` | relative path, size, expected hash |
| 2072 | `CTC_DIRECTORY_FILE_CHUNK` | offset, length, raw bytes |
| 2073 | `CTC_DIRECTORY_FILE_END` | file completion marker |
| 2074 | `CTC_DIRECTORY_FILE_ACK` | per-file hash validation |
| 2075 | `CTC_DIRECTORY_END` | whole-tree completion counts |
| 2076 | `CTC_DIRECTORY_COMPLETE` | final receiver result |
| 2077 | `CTC_DIRECTORY_ERROR` | reserved error frame |

Each connection starts with the existing `CTC_CONNECTION_HELLO` exchange.

## Sender State Machine

```text
Idle
  -> Offering
  -> AwaitingConsent
  -> SendingManifest
  -> AwaitingManifestAck
  -> SendingFiles
  -> AwaitingComplete
  -> Completed
```

Any protocol, I/O, cancellation, or verification failure goes to `Failed`.
`Cancelled` is reported when the stop token closes the socket.

## Receiver State Machine

```text
Idle
  -> AwaitingConsent
  -> ReceivingManifest
  -> ValidatingManifest
  -> ReceivingFiles
  -> Finalizing
  -> Completed
```

Failure removes the staging tree.

## Integrity Rules

1. The receiver validates the offer, manifest end counts, total bytes, paths and
   duplicate paths before accepting file data.
2. The receiver writes into:

```text
<destination>/<root_name>.part/
```

3. Each file is hashed after writing and compared with the manifest hash.
4. A per-file ACK tells the sender whether that file is valid.
5. The staging directory is renamed to the final directory only after every
   file and every count is valid.
6. A failed transfer removes the complete staging directory.

## Task Records

`TransferTaskStore` stores both sending and receiving tasks in SQLite.

```cpp
enum class TransferTaskType : std::uint8_t {
    FileSend = 0,
    FileReceive = 1,
    DirectorySend = 2,
    DirectoryReceive = 3,
};

enum class TransferTaskStatus : std::uint8_t {
    Unknown = 0,
    Pending = 1, // 挂起 / in progress
    Success = 2,
    Failed = 3,
};

enum class TransferTaskInitiator : std::uint8_t {
    Local = 0,
    Remote = 1,
};
```

Table:

```sql
CREATE TABLE transfer_tasks (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    type INTEGER NOT NULL,
    status INTEGER NOT NULL,
    initiator INTEGER NOT NULL,
    peer_id TEXT NOT NULL DEFAULT '',
    peer_name TEXT NOT NULL DEFAULT '',
    local_path TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
);
```

`status` and `type` are persisted as integers. Code reads them back through the
enums above.

## Verification

`tests/TestDirectoryTransfer.cpp` covers:

- nested files
- empty directories
- manifest counts
- per-file hash validation
- final directory rename
- staging cleanup

`tests/TestClientCore.cpp` covers task insertion, status transition and loading.
