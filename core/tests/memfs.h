/* memfs: an in-memory hal_fs with FAT semantics for host tests.
 * - rename refuses an existing destination;
 * - a power cut keeps bytes written in place, but a file that grew keeps only its size as of its last
 *   fsync (FatFS updates the directory entry on f_sync);
 * - faults: cut the power after a byte budget or at the Nth change to the disk, or fail write or read calls. */
#ifndef MEMFS_H
#define MEMFS_H
#include <stdint.h>

#include "hal_fs.h"

hal_fs_t *memfs_new(void);
void memfs_free(hal_fs_t *fs);
void memfs_reset(hal_fs_t *fs);                         /* delete everything, clear faults */
/* Power cut after `bytes` more bytes are written: the write that crosses the budget is applied up to
 * the budget, then every operation fails until memfs_power_cycle. -1 disables. */
void memfs_cut_after_bytes(hal_fs_t *fs, int64_t bytes);
/* Every write call fails (returns -1) from the Nth call on (1-based); 0 disables. Not a power cut. */
void memfs_fail_writes_from(hal_fs_t *fs, int64_t nth);
/* `count` write calls fail with a disk error, then the disk works again. The error sticks to its handle, as
 * FatFS's fp->err does: every later call on the handle fails, its close fails too, and bytes not yet synced
 * are lost. Only opening the file again gets past it. (memfs_fail_writes_from does not stick: a full disk.) */
void memfs_fail_writes(hal_fs_t *fs, int64_t nth, int64_t count);
/* `count` read calls fail from the Nth read on (1-based). Not sticky: a second try reads the data. */
void memfs_fail_reads(hal_fs_t *fs, int64_t nth, int64_t count);
/* Power cut just before the Nth change to the disk (1-based: a create, truncate, write, sync, close after a
 * write, rename or remove). 0 disables. memfs_ops counts those changes since memfs_reset. */
void memfs_cut_at_op(hal_fs_t *fs, int64_t nth);
int64_t memfs_ops(hal_fs_t *fs);
void memfs_power_cycle(hal_fs_t *fs);                   /* apply the cut: truncate to synced sizes */
int memfs_exists(hal_fs_t *fs, const char *path);
int memfs_open_handles(hal_fs_t *fs);                    /* handles open now */
int64_t memfs_file_size(hal_fs_t *fs, const char *path);
/* Direct access for tests: returns a pointer to the file bytes, or NULL. */
const uint8_t *memfs_data(hal_fs_t *fs, const char *path, uint32_t *len);
int memfs_put(hal_fs_t *fs, const char *path, const void *data, uint32_t len); /* create, synced */
int64_t memfs_bytes_written(hal_fs_t *fs);
int memfs_count(hal_fs_t *fs, const char *dir_prefix);
void memfs_set_free(hal_fs_t *fs, int64_t bytes);          /* what free_bytes reports; -1 = 4 GB */
#endif
