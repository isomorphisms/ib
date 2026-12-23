#ifndef IB_ARENA_CAPACITY_H
#define IB_ARENA_CAPACITY_H

#include "appendfat_arena.h"
#include <errno.h>
#include <stdint.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define IB_ARENA_RESERVE (8U * 1024U * 1024U)
#define IB_ARENA_GROWTH (256U * 1024U)
#define IB_ARENA_METADATA (64U * 1024U)
#define IB_ARENA_NO_SPACE (-2)

static inline int ib_arena_error(int reason) {
    return reason == ENOSPC || reason == EDQUOT ? IB_ARENA_NO_SPACE : -1;
}

/* Check the volume actually holding the file. Use the unprivileged block
 * count, including room for the commit pointer, receipt and private locks. */
static inline int ib_arena_room(int fd, uint64_t extra) {
    struct statvfs space;
    if (fstatvfs(fd, &space) != 0) return ib_arena_error(errno);
    if (!space.f_frsize || extra > UINT64_MAX - IB_ARENA_RESERVE - IB_ARENA_METADATA)
        return -1;
    uint64_t needed = extra + IB_ARENA_RESERVE + IB_ARENA_METADATA;
    if (space.f_bavail <= (needed - 1U) / space.f_frsize) {
        errno = ENOSPC;
        return IB_ARENA_NO_SPACE;
    }
    return 0;
}

/* Requires the canonical exclusive writer lock. Never truncate, rename,
 * or publish an offset here. If interrupted during the zero-fill, the
 * next open takes the actual size from fstat and the old .used is intact.
 * The normal appendfat commit syncs all writes before advancing .used. */
static inline int ib_arena_prepare_append(appendfat_arena *arena, size_t length) {
    uint64_t used = appendfat_arena_committed(arena);
    uint64_t capacity = appendfat_arena_capacity(arena);
    if (!length || used > capacity || used != appendfat_arena_cursor(arena) ||
        length > (uint64_t)INT64_MAX - used) return -1;
    uint64_t end = used + length;
    uint64_t target = (end + IB_ARENA_GROWTH - 1U) & ~((uint64_t)IB_ARENA_GROWTH - 1U);
    int status = ib_arena_room(arena->arena_fd, end > capacity ? target - capacity : 0);
    if (status != 0 || end <= capacity) return status;
    uint64_t actual = 0;
    if (appendfat_arena_reserve_fd(arena->arena_fd, capacity, end,
                                   IB_ARENA_GROWTH, &actual) != 0) return ib_arena_error(errno);
    if (actual != target) return -1;
    arena->capacity = actual;
    return 0;
}

#endif
