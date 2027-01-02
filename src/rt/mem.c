#include "mem.h"
#include <sys/mman.h>

// Stats are per thread like the free lists, since they're only for diagnostics and every allocation updates them
static _Thread_local int alloc_count = 0;
static _Thread_local size_t alloc_total = 0;
static _Thread_local size_t alloc_used = 0;
static _Thread_local size_t alloc_peak = 0;
static _Thread_local size_t alloc_recycled = 0;

// Per-thread free lists indexed by allocation size. Thread-local means the
// hot path (small allocs/frees) is fully lock-free with no cross-thread contention.
// Blocks freed on one thread are not reused by another
static _Thread_local void *recycled[MEM_MAX_RECYCLED];

// Comes from the system, which has cleared it already. calloc clears it again once bigger blocks were freed
enum { CHUNK_SIZE = 256 * 1024 };

static _Thread_local char *chunk, *chunk_end;
static _Thread_local void *chunks;

static void update_peak(void) {
    if (alloc_used > alloc_peak)
        alloc_peak = alloc_used;
}

void *mem_alloc(size_t size) {
    assert(size > 0);
    alloc_count += 1;

    if (size >= sizeof(void *) && size < MEM_MAX_RECYCLED && recycled[size] != NULL) {
        // Pop from free list — first word of each recycled block stores the next pointer
        void *block = recycled[size];
        recycled[size] = *(void **)block;
        memset(block, 0x0, size); // Re-zero to match calloc semantics
        alloc_used += size;
        alloc_recycled -= size;
        update_peak();
        return block;
    }

    if (MEM_MAX_RECYCLED > 1 && size >= sizeof(void *) && size < MEM_MAX_RECYCLED) {
        size_t needed = (size + sizeof(size_t) + 7) & ~(size_t)7;

        // Many small ones at once
        if ((size_t)(chunk_end - chunk) < needed) {
            size_t *more = mmap(NULL, CHUNK_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

            if (more == MAP_FAILED)
                ERR("Unable to allocate mem!");

            *(void **)more = chunks;
            chunks = more;
            chunk = (char *)(more + 1);
            chunk_end = (char *)more + CHUNK_SIZE;
        }

        size_t *small = (size_t *)(void *)chunk;

        chunk += needed;
        *small = size;
        alloc_total += size;
        alloc_used += size;
        update_peak();
        return small + 1;
    }

    size_t *header = calloc(1, size + sizeof(size_t));

    if (header == NULL)
        ERR("Unable to allocate mem!");

    *header = size; // Size header
    alloc_total += size;
    alloc_used += size;
    update_peak();
    return header + 1;
}

void mem_free(void *block) {
    if (block != NULL) {
        size_t size = *((size_t *)block - 1);
        alloc_count -= 1;

        if (size >= sizeof(void *) && size < MEM_MAX_RECYCLED) {
            // Push onto free list — first word stores next pointer; requires size >= sizeof(void *)
            *(void **)block = recycled[size];
            recycled[size] = block;
            alloc_used -= size;
            alloc_recycled += size;

        } else {
            free((size_t *)block - 1);
            alloc_used -= size;
        }
    }
}

// Releases the calling thread's recycler — each thread owns its own,
// so callers on different threads free independent sets of blocks
void mem_free_recycled(void) {
    if (MEM_MAX_RECYCLED > 1) {
        while (chunks != NULL) {
            void *next = *(void **)chunks;
            munmap(chunks, CHUNK_SIZE);
            chunks = next;
        }

        for (int i = 0; i < MEM_MAX_RECYCLED; i++)
            recycled[i] = NULL;

        alloc_recycled = 0;
        chunk = chunk_end = NULL;
        return;
    }

    for (int i = 0; i < MEM_MAX_RECYCLED; i++) {
        void *current = recycled[i];

        while (current != NULL) {
            recycled[i] = *(void **)current;
            free((size_t *)current - 1);
            alloc_recycled -= i;
            current = recycled[i];
        }
    }
}

void *mem_resize(void *old, size_t size) {
    if (old == NULL)
        return mem_alloc(size);

    assert(size > 0);
    size_t *old_header = (size_t *)old - 1;
    size_t old_size = *old_header;

    if (size == old_size)
        return old;

    if (size >= sizeof(void *) && size < MEM_MAX_RECYCLED && recycled[size] != NULL) {
        // Serve new size from recycler, copy data, then recycle or free old
        void *block = recycled[size];
        recycled[size] = *(void **)block;
        size_t copy_size = old_size < size ? old_size : size;
        memcpy(block, old, copy_size);

        if (size > old_size)
            memset((char *)block + old_size, 0, size - old_size); // Zero-init growth

        alloc_recycled -= size;

        if (old_size >= sizeof(void *) && old_size < MEM_MAX_RECYCLED) {
            *(void **)old = recycled[old_size];
            recycled[old_size] = old;
            alloc_recycled += old_size;

        } else {
            free(old_header);
        }

        if (size > old_size) {
            alloc_total += size - old_size;
            alloc_used += size - old_size;

        } else {
            alloc_used -= old_size - size;
        }

        update_peak();
        return block;
    }

    if (MEM_MAX_RECYCLED > 1 && (old_size < MEM_MAX_RECYCLED || size < MEM_MAX_RECYCLED)) {
        void *block = mem_alloc(size);

        memcpy(block, old, old_size < size ? old_size : size);
        mem_free(old);
        return block;
    }

    size_t *header = realloc(old_header, size + sizeof(size_t));

    if (header == NULL)
        ERR("Unable to resize mem!");

    *header = size;

    if (size > old_size) {
        memset((char *)(header + 1) + old_size, 0, size - old_size); // Zero-init growth
        alloc_total += size - old_size;
        alloc_used += size - old_size;

    } else {
        alloc_used -= old_size - size;
    }

    update_peak();
    return header + 1;
}

int mem_alloc_count(void) {
    return alloc_count;
}

size_t mem_alloc_total(void) {
    return alloc_total;
}

size_t mem_alloc_used(void) {
    return alloc_used;
}

size_t mem_alloc_peak(void) {
    return alloc_peak;
}

size_t mem_alloc_recycled(void) {
    return alloc_recycled;
}
