#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

// Use the client's declarations so changes to allocator layout need no C mirror.
#include "arena_threads.c"

enum { workers = 8, slots = 32, rounds = 32, capacity = workers * slots + 1 };
typedef struct { struct zen_record_ArenaAllocator mem; uint8_t first; } Job;
static atomic_int ready, filled;
static atomic_bool closed;

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "arena check failed: %s\n", #test); exit(1); } } while (0)

static void *worker(void *input) {
    const Job job = *(const Job *)input;
    struct zen_record_Held held[slots];
    atomic_fetch_add(&ready, 1);
    while (atomic_load(&ready) < workers) sched_yield();
    for (int i = 0; i < slots; ++i) held[i] = zen_hold(job.mem, job.first + i);
    atomic_fetch_add(&filled, 1);
    // Race lookups with close without exhausting the final byte.
    while (!atomic_load(&closed)) zen_can_allocate(job.mem, 0);
    CHECK(!zen_can_allocate(job.mem, 1));
    for (int i = 0; i < slots; ++i) CHECK(zen_verify(held[i], job.first + i));
    // Independent owners contend for reusable slots after the shared owner closes.
    for (int i = 0; i < slots; ++i) {
        struct zen_res_record_Arena fresh = zen_arena(capacity);
        CHECK(fresh.present && zen_check_reuse(fresh.value, job.mem, capacity));
    }
    return NULL;
}

int main(void) {
    for (int round = 0; round < rounds; ++round) {
        struct zen_res_record_Arena owner = zen_arena(capacity);
        CHECK(owner.present);
        const struct zen_record_ArenaAllocator mem = zen_arena_allocator(&owner.value);
        pthread_t threads[workers];
        Job jobs[workers];
        ready = filled = 0;
        closed = false;
        for (int i = 0; i < workers; ++i) {
            jobs[i] = (Job){mem, i * slots};
            CHECK(!pthread_create(&threads[i], NULL, worker, &jobs[i]));
        }
        while (atomic_load(&filled) < workers) sched_yield();
        CHECK(!zen_arena_reset(&owner.value));
        zen_arena_release(owner.value);
        closed = true;
        for (int i = 0; i < workers; ++i) CHECK(!pthread_join(threads[i], NULL));

        struct zen_res_record_Arena fresh = zen_arena(capacity);
        CHECK(fresh.present && zen_check_reuse(fresh.value, mem, capacity));
    }
    puts("Concurrent arena allocations, close and stale handles passed.");
    return 0;
}
