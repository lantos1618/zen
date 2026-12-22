#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include "driver.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>

// Borrowed views in batch_host.zh. Prepared trees, artifacts and the staged
// arrays must stay at stable addresses across parallel passes.
struct batch_job {
    struct compiler_options options;
    struct module_input input;
    struct output_file header;
    struct parsed_source projected;
    size_t path;
    struct { bool native, memory, generated, prefetch; size_t directory, owner, compiler; } flags;
    struct { size_t work; bool ok, reused; } status;
    struct zen_cst_result snapshot;
    struct {
        uint32_t tag;
        union {
            struct zen_record_CompileError compile;
            struct { const char *path; int32_t code; } write;
        } value;
    } error;
};

struct prepared { bool present; struct zen_record_PreparedModule value; };
struct artifact { bool present; struct zen_record_Artifact value; };
struct slot { struct batch_job job; struct prepared tree; };
struct batch {
    struct output_file *headers;
    struct memory_interface *memory;
    struct artifact *objects;
    struct slot slots[];
};

void zen_batch_free(struct batch *batch) {
    free(batch->headers);
    free(batch->memory);
    free(batch->objects);
    free(batch);
}

struct batch *zen_batch_new(size_t count, size_t objects, bool memory) {
    if (count > (SIZE_MAX - sizeof(struct batch)) / sizeof(struct slot)) return NULL;
    struct batch *batch = calloc(1, sizeof(*batch) + count * sizeof(struct slot));
    if (!batch) return NULL;
    if (memory) batch->memory = calloc(count, sizeof(*batch->memory));
    else batch->headers = calloc(count, sizeof(*batch->headers));
    if (objects) batch->objects = calloc(objects, sizeof(*batch->objects));
    if ((!batch->memory && !batch->headers) || (objects && !batch->objects)) {
        zen_batch_free(batch);
        return NULL;
    }
    return batch;
}

struct batch_job zen_batch_read(const struct batch *batch, size_t index) { return batch->slots[index].job; }
void zen_batch_write(struct batch *batch, size_t index, struct batch_job job) {
    batch->slots[index].job = job;
    if (batch->memory) batch->memory[index] = (struct memory_interface){(char *)job.path, job.projected};
    else batch->headers[index] = job.header;
}

void zen_batch_set_cache(struct compiler_options *options, struct parse_cache *cache) { options->cache = cache; }
void zen_batch_cache(const struct batch *batch, struct parse_cache *cache, size_t count, size_t parsed) {
    cache->memory = count ? batch->memory : NULL;
    cache->staged = count ? batch->headers : NULL;
    cache->staged_count = count;
    cache->parsed += parsed;
}

bool zen_batch_prefetch(struct parse_cache *cache, struct parsed_source source) {
    struct cached_interface *item = malloc(sizeof(*item));
    if (!item) return false;
    *item = (struct cached_interface){source, cache->first, true};
    cache->first = item;
    return true;
}

void zen_batch_store_object(struct batch *batch, size_t index, struct zen_record_Artifact artifact) {
    batch->objects[index] = (struct artifact){true, artifact};
}
struct artifact zen_batch_take_object(struct batch *batch, size_t index) {
    struct artifact result = batch->objects[index];
    batch->objects[index] = (struct artifact){0};
    return result;
}
void zen_batch_store_tree(struct batch *batch, size_t index, struct zen_record_PreparedModule tree) {
    batch->slots[index].tree = (struct prepared){true, tree};
}
struct prepared zen_batch_take_tree(struct batch *batch, size_t index) {
    struct prepared tree = batch->slots[index].tree;
    batch->slots[index].tree.present = false;
    return tree;
}

void zen_batch_adopt(struct parsed_source *source, struct zen_record_Artifact artifact) {
    source->buffer.field_bytes = artifact.field_bytes;
    source->identity.memory = source->snapshot;
}

// The only shared mutation during a pass is the atomic queue cursor.
struct entry { size_t index, work; };
struct queue {
    struct entry *order;
    struct batch *batch;
    size_t count;
    atomic_size_t next;
    bool emit;
};

size_t zen_batch_next(struct queue *queue) {
    size_t i = atomic_fetch_add_explicit(&queue->next, 1, memory_order_relaxed);
    return i < queue->count ? queue->order[i].index + 1 : 0;
}

void zen_batch_worker(size_t queue, size_t batch, bool emit);

static void *worker(void *data) {
    struct queue *queue = data;
    zen_batch_worker((uintptr_t)queue, (uintptr_t)queue->batch, queue->emit);
    return NULL;
}

static int largest_first(const void *a, const void *b) {
    size_t left = ((const struct entry *)a)->work, right = ((const struct entry *)b)->work;
    return (left < right) - (left > right);
}

bool zen_batch_parallel(struct batch *batch, size_t count, size_t workers, bool emit) {
    enum { MAX_WORKERS = 64, STACK_BYTES = 8 * 1024 * 1024 };
    if (!workers || workers > MAX_WORKERS) return false;
    struct entry *order = calloc(count, sizeof(*order));
    if (!order) return false;
    for (size_t i = 0; i < count; ++i) order[i] = (struct entry){i, batch->slots[i].job.status.work};
    if (workers > 1) qsort(order, count, sizeof(*order), largest_first);
    struct queue queue = {.order = order, .batch = batch, .count = count, .emit = emit};
    pthread_t threads[MAX_WORKERS - 1];
    size_t started = 0;
    pthread_attr_t attr;
    if (workers > 1 && !pthread_attr_init(&attr)) {
        if (!pthread_attr_setstacksize(&attr, STACK_BYTES)) {
            while (started + 1 < workers && started + 1 < count &&
                   !pthread_create(&threads[started], &attr, worker, &queue)) ++started;
        }
        pthread_attr_destroy(&attr);
    }
    worker(&queue);
    for (size_t i = 0; i < started; ++i) pthread_join(threads[i], NULL);
    free(order);
    return true;
}
