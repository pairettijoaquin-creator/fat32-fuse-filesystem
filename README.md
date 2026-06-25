# BigBrother FS — A FAT32 Filesystem in Userspace (FUSE)

## Overview

FUSE (Filesystem in Userspace) is a Linux kernel interface that lets a process implement a full filesystem without kernel code. The kernel routes VFS calls (open, read, write, unlink…) to a userspace daemon via the `/dev/fuse` device. This approach makes development and debugging far simpler than a kernel module: crashes don't bring down the system, standard debuggers work, and the filesystem can be developed and tested without rebooting.

This project extends a FAT32 FUSE driver with two new capabilities: transparent activity logging and file/directory deletion. Every read, write, and delete on the mounted volume is silently appended to a hidden log file — invisible to users browsing the filesystem, and invisible to any other tool that mounts the same FAT image.

## Features

- **Hidden activity logging** — reads, writes, and deletes are logged with a timestamp, username, filepath, and operation type. Log entries survive unmount/remount cycles because they are persisted to the disk image.
- **Orphan-cluster steganography** — the log directory (`/bb`) and its log file (`fs.log`) are stored in a FAT cluster marked as `BAD_SECTOR` (`0x0FFFFFF7`). Standard FAT tools (fsck, Windows Explorer, macOS Finder) skip bad-sector clusters entirely; the log is only accessible through this driver.
- **Hidden from `ls`** — even within our own FUSE mount, the `/bb` directory and `/bb/fs.log` are excluded from `readdir` output, so they don't appear in normal directory listings.
- **`unlink` and `rmdir` support** — files and empty directories can be deleted. All clusters in the chain are freed in the FAT table and the directory entry is marked with `0xE5` (the FAT deletion sentinel), consistent with the on-disk format.

## Architecture

| File | Responsibility |
|---|---|
| `fat_fuse.c` | Entry point. Defines the `fuse_operations` dispatch table and calls `fuse_main`. |
| `fat_fuse_ops.c` | FUSE operation implementations (`read`, `write`, `readdir`, `unlink`, `rmdir`, etc.) and the `fat_fuse_log_activity()` function that writes to the hidden log. |
| `fat_volume.c` | Mounts the FAT image: reads the BIOS Parameter Block and boot sector, memory-maps the FAT table, and constructs the root `fat_tree`. |
| `fat_table.c` | FAT table abstraction — cluster chain traversal, free cluster allocation, marking clusters as EOC / free / bad-sector, and reading/writing entries atomically to disk and the in-memory map. |
| `fat_file.c` | File and directory abstraction — cluster-aware `pread`/`pwrite`, directory entry serialization, `fat_file_delete` (cluster chain freeing + `0xE5` dentry mark). |
| `fat_fs_tree.c` | In-memory directory tree: a hybrid BST + linked-list structure that supports O(log n) path lookup and linear sibling traversal. |
| `hierarchy_tree.c` | Generic tree implementation used internally by `fat_fs_tree`. |
| `fat_filename_util.c` | 8.3 filename parsing and construction. |
| `big_brother.c` | Hidden logging module: orphan-cluster creation and discovery, log directory initialization, and `fs.log` file creation within the orphan cluster. |

## Design Decisions

### The Orphan Cluster Technique

The core of the logging system relies on a FAT property: the `BAD_SECTOR` marker (`0x0FFFFFF7`). When FAT tools scan a volume, they skip any cluster whose FAT entry is `0x0FFFFFF7`, treating it as physically bad storage. We exploit this to hide an entire directory.

On first mount, `bb_init_log_dir()` checks whether an orphan cluster already exists on the image:

```c
// big_brother.c
u32 search_bb_orphan_dir_cluster(fat_volume vol) {
    const u32 MAX_SCAN = 10000;
    for (u32 c = 3; c < MAX_SCAN; ++c) {
        if (!fat_table_cluster_is_bad_sector(c)) continue;
        if (bb_verify_orphan_directory(vol, c))   return c;
    }
    return 0;
}
```

This scans the FAT looking for any cluster marked as bad-sector that also contains a directory entry for `fs.log` — our signature. If found, the cluster is re-adopted into the in-memory tree as `/bb`. If not found (first ever mount of a fresh image), `bb_create_orphan_directory()` grabs a free cluster, sets its FAT entry to `FAT_CLUSTER_BAD_SECTOR`, and writes the `/bb` directory structure and a `fs.log` dentry into that cluster's data area.

From that point on, the cluster is a live, writable directory — accessed normally through our driver — but completely invisible to any other FAT implementation.

### Hiding from Our Own `ls`

Even within the FUSE mount, `/bb` must not appear in directory listings. We filter it in `fat_fuse_readdir()`:

```c
// fat_fuse_ops.c
if ((name && strcmp(name, BB_DIRNAME) == 0) ||
    (path && strcmp(path, BB_DIRNAME) == 0)) {
    child++;
    continue;
}
```

The same check runs for `BB_LOG_FILE`. The file remains accessible by absolute path (`cat /mnt/bb/fs.log`) but is invisible to `ls`.

### Log Format

Each log entry written by `fat_fuse_log_activity()` has the form:

```
DD-MM-YYYY HH:MM\tUSER\tFILEPATH\tOPERATION\n
```

Recursion is prevented by checking `bb_is_log_filepath()` at the top of `fat_fuse_log_activity()` — writes to `fs.log` itself don't trigger further log writes.

### `unlink` and `rmdir`

`fat_file_delete()` walks the entire cluster chain starting from `file->start_cluster`, setting each entry to `FAT_CLUSTER_FREE` in both the in-memory FAT map and on disk. It then sets `dentry->base_name[0] = 0xE5` and persists the updated directory entry to the parent's cluster via `write_dir_entry()`. After disk and in-memory state are consistent, `fat_tree_delete()` removes the node from the in-memory tree.

## Our Contribution

Based on the diff between `v0-skeleton` and `v1.0`, we implemented:

- **`big_brother.c`** — written almost entirely from scratch. The skeleton provided only three stub predicate functions (`bb_is_log_file_dentry`, `bb_is_log_filepath`, `bb_is_log_dirpath`) and commented-out function signatures as hints. We implemented: `bb_create_new_log_files`, `bb_init_log_dir`, `bb_create_orphan_directory`, `bb_create_bb_directory_in_cluster`, `search_bb_orphan_dir_cluster`, and `bb_verify_orphan_directory`.
- **`fat_fuse_ops.c`** — uncommented and implemented `fat_fuse_log_activity()` (the skeleton had it fully commented out), wired `bb_init_log_dir()` into `fat_fuse_init()`, added the hide-from-readdir filter in `fat_fuse_readdir()`, hooked `fat_fuse_log_activity()` into `fat_fuse_read()`, `fat_fuse_write()`, and the new deletion ops, and implemented `fat_fuse_unlink()` and `fat_fuse_rmdir()` from scratch.
- **`fat_file.c`** — implemented `fat_file_delete()` (absent from the skeleton), fixed a null-parent guard in `fat_file_pread()`, and corrected the `nentries` tracking order in `parse_dir_entries_in_cluster()`.
- **`fat_fuse.c`** — registered `.unlink` and `.rmdir` in the `fuse_operations` struct.

## Build & Run

**Dependencies:**

```bash
sudo apt-get install libfuse-dev libglib2.0-dev
```

**Build:**

```bash
make
```

**Mount a FAT32 image:**

```bash
mkdir mnt
./fat-fuse path/to/image.img ./mnt
```

**Unmount:**

```bash
fusermount -u ./mnt
```

**Run in foreground (useful for debugging):**

```bash
./fat-fuse -f path/to/image.img ./mnt
```

**Create a test FAT32 image from scratch:**

```bash
dd if=/dev/zero of=test.img count=35 bs=1M
mkfs.vfat -F 32 test.img
```

**Run tests:**

```bash
# Data structure unit tests
make test-ht
make test-ft

# Filesystem integration tests
bash tests/test_fs.sh ./mnt path/to/image.img

# Logging system tests
bash tests/test_logging.sh ./mnt path/to/image.img
```

## Known Limitations

- FAT32 only; no VFAT / long filename support (8.3 names only).
- Single-threaded (FUSE `-s` flag).
- Directory clusters are not extended when full (no second cluster for a directory with many entries).
- Filenames longer than 8 characters are silently truncated, causing a subsequent lookup failure.

## Course Context

Operating Systems — FaMAF, Universidad Nacional de Córdoba  
Lab 3: BigBrother FS  
Team: 4 members
