# KrakenFS

KrakenFS is a high-performance, simple, and highly scalable distributed blob/object storage system modeled after SeaweedFS. 

It is designed to store billions of files efficiently by separating metadata management (handled by the Master and Filer nodes) from the actual blob/file data (handled by the Volume nodes). By storing files sequentially inside large volume files, it avoids the overhead of file system metadata (such as inodes) for individual small files.

## High-Level Architecture

```
                 +-------------------+          +---------------------------+
                 |     Kraken CLI    |          | Kraken Windows Client C++ |
                 |     (Go CLI)      |          | (CfAPI / Windows Explorer)|
                 +---------+---------+          +-------------+-------------+
                           |                                  |
            +--------------+--------------+                   |
            |                             |                   |
    (Filer API)                     (Master API)      (Direct TLS / CfAPI)
            v                             v                   |
  +------------------+           +------------------+         |
  |   Kraken Filer   +---------->+   Kraken Master  |<--------+
  +--------+---------+           +--------+---------+
           |                              ^
           | (Direct HTTP Upload/Download)| (Heartbeat / Registration)
           v                              |
  +--------+---------+                    |
  |   Kraken Volume  +--------------------+
  +------------------+
```

### Components

1. **Kraken Master (`krakenmaster`)**
   - Coordinates active volume servers.
   - Allocates new file IDs (FIDs) to clients.
   - Directs clients/Filer to the appropriate volume servers for read, write, and delete operations.
   - Monitors node health via periodic heartbeats.

2. **Kraken Volume (`krakenvolume`)**
   - Handles physical data storage.
   - Stores data blobs sequentially inside single large volume files (e.g. `volume_1.dat`).
   - Maintains an in-memory index loaded from a companion index file (`volume_1.idx`) for $O(1)$ lookups.
   - Provides REST APIs to read, write, and delete blocks of data.

3. **Kraken Filer (`krakenfiler`)**
   - Provides a file system layout (directories and paths) on top of raw File IDs.
   - Translates traditional file system hierarchy (e.g. `/docs/report.pdf`) into corresponding File IDs.
   - Transparently handles the negotiation with the Master and multi-part upload/download to/from Volume servers.

4. **Kraken CLI (`kraken-cli`)**
   - User-facing command-line interface to interact with the Filer, Master, and Volume servers.
   - Supports operations like upload, download, deletion, directory listings, and status verification.

5. **Kraken Windows Sync Client (`windows-client/`)**
   - Windows-native **C++20** Cloud Files sync client.
   - Runs as a Windows Service and exposes KrakenFS objects inside **Windows Explorer** using the **Windows Cloud Files API (`CfAPI`)**.
   - Features on-demand lazy hydration/dehydration, resumable chunked transfers with exponential backoff, crash-safe SQLite WAL metadata, DPAPI credential security, TLS/mTLS, ETW telemetry, and **NeuralCache** predictive on-device caching.

---

## Technical Specifications

### File ID (FID) Format
Every file stored in KrakenFS is represented by a unique string ID:
`[VolumeID],[FileKey],[Cookie]`
- **VolumeID**: 32-bit integer identifying the target volume container.
- **FileKey**: 64-bit integer pointing to the specific file sequence inside the volume.
- **Cookie**: 32-bit random cookie generated at file creation to prevent unauthorized lookups.

### Storage Layout (`.dat` and `.idx`)
A Volume node stores files in pairs of `.dat` and `.idx` files.

#### Data File (`.dat`) Format
Each file entry is appended sequentially in the following byte layout:
- `Size` (4 bytes): Total length of the record (excluding these 4 bytes)
- `FileKey` (8 bytes): Unique ID of the file
- `Cookie` (4 bytes): Security cookie
- `DataSize` (4 bytes): Length of the actual payload
- `Data` (`DataSize` bytes): The raw binary content of the file

#### Index File (`.idx`) Format
Each index entry corresponds to a file in the data file and is 16 bytes:
- `FileKey` (8 bytes): Unique ID of the file
- `Offset` (4 bytes): Offset in the `.dat` file (represented in 8-byte intervals)
- `Size` (4 bytes): Length of the record in the `.dat` file

This architecture allows KrakenFS to load the entire index into memory (16 bytes per file) for instant lookup of any file on disk.

---

## API Endpoints

### Master Node API
- `POST /dir/assign`: Requests a new file key and target volume server assignment.
- `GET /dir/lookup?volumeId=<id>`: Retrives the volume server URL hosting the specified volume.
- `POST /volume/join`: Registers a volume server with the master.
- `GET /dir/status`: Returns cluster status and registered volume servers.

### Volume Node API
- `POST /<volume_id>/<file_key>?cookie=<cookie>`: Uploads a raw data block.
- `GET /<volume_id>/<file_key>?cookie=<cookie>`: Downloads the file content.
- `DELETE /<volume_id>/<file_key>?cookie=<cookie>`: Deletes the file (marks it as deleted in index).

### Filer Node API
- `POST /path/to/file`: Uploads a file under the specified path.
- `GET /path/to/file`: Downloads the file at the specified path.
- `DELETE /path/to/file`: Deletes the file at the specified path.
- `GET /path/to/dir/`: Returns list of files and subdirectories inside the directory.

---

## Getting Started

To launch a simple local KrakenFS cluster:

1. **Launch the entire cluster using PowerShell**:
   ```powershell
   ./start_cluster.ps1
   ```
   This script will automatically start:
   - A **Master server** on port `9333`
   - **Volume Server 1** on port `8080` (hosting volumes `1` and `2`)
   - **Volume Server 2** on port `8081` (hosting volumes `3` and `4`)
   - A **Filer Server** on port `8888` (storing metadata in `./metadata.json`)

2. **Interact with the cluster using the CLI**:
   ```bash
   # Upload a file
   go run cmd/kraken-cli/main.go upload -filer=http://localhost:8888 -file=sample.txt -path=/docs/notes.txt

   # Download the file
   go run cmd/kraken-cli/main.go download -filer=http://localhost:8888 -path=/docs/notes.txt -out=downloaded.txt

   # List the directory contents
   go run cmd/kraken-cli/main.go list -filer=http://localhost:8888 -path=/docs

   # Delete a file
   go run cmd/kraken-cli/main.go delete -filer=http://localhost:8888 -path=/docs/notes.txt

   # Check the cluster health status
   go run cmd/kraken-cli/main.go status -master=http://localhost:9333
   ```

---

## Concurrency Safety & Limits

- **Thread-Safety**: All file offset calculations, write indexing, and directory metadata edits are wrapped in standard Go `sync.RWMutex` locks.
- **Volume Size Protection**: Individual volumes have a maximum size limit of `8 GB` (`MaxVolumeSize` constant) configured inside the storage engine to prevent disk storage overflow.
