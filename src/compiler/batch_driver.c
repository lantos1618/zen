#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

#include "batch_driver.h"
#include "mac_link_driver.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char read_binary[] = "rb";
static const char skip_header[] = "-";

static const char error_module_input[] = "%s: invalid module input\n";
static const char error_allocate_snapshot[] = "zen-compiler: could not allocate snapshot for %s\n";
static const char error_registry_header[] =
    "zen-compiler: the generated registry requires its authored interface\n";
static const char error_allocate_queue[] = "zen-compiler: could not allocate batch queue\n";
static const char error_module_name[] = "zen-compiler: expected a module name in %s\n";
static const char error_duplicate_module[] = "zen-compiler: duplicate module: %s\n";
static const char error_allocate_batch[] = "zen-compiler: could not allocate module batch\n";
static const char error_missing_registry[] = "zen-compiler: include the generated registry as a batch input\n";

#ifdef ZEN_PROFILE_BUILD
static const char phase_inputs[] = "inputs";
static const char phase_projection[] = "projection";
static const char phase_registry[] = "registry";
static const char phase_discovery[] = "discovery";
static const char phase_compile[] = "compile";
#endif

// The driver owns files and schedules independent modules. Zen owns the AST,
// header projection, semantic checks and backend. No worker mutates the cache.
enum { WORKER_STACK = 8 * 1024 * 1024 };

struct batch_job {
    struct compiler_options options;
    struct module_input input;
    struct output_file *header;
    struct memory_interface *memory;
    struct cached_interface *projected;
    size_t work;
    struct zen_cst_result snapshot;
    struct zen_record_PreparedModule tree;
    struct zen_result_8_Artifact_CompileError *object;
    struct zen_res_record_CompileError error;
    bool generated_input, prefetch, built, ok;
};

// Only a requested header can fail discovery. If speculative parsing fails,
// let the loader report it in normal dependency order when first requested.
static struct cached_interface *prefetch_header(struct zen_record_SystemAllocator mem, const char *path) {
    FILE *input = fopen(path, read_binary);
    if (!input) return NULL;
    struct parsed_source source = {.mem = mem, .identity = identify_file(input)};
    const bool ready = source.identity.known && init_source(&source) && read_source(input, &source.buffer);
    fclose(input);
    if (!ready) goto fail;
    const struct zen_cst_result parsed = snapshot_source(&source);
    if (parsed.status != ZEN_CST_COPIED) goto fail;
    source.snapshot_length = parsed.byte_count;
    struct cached_interface *item = malloc(sizeof(*item));
    if (!item) goto fail;
    *item = (struct cached_interface){source, NULL, true};
    return item;
fail:
    release_source(source);
    return NULL;
}

static bool prepare_job(struct batch_job *job) {
    const struct module_input *input = &job->input;
    const struct zen_slice_u8 empty = {0};
    if (!zen_valid_module_inputs(snapshot_of(&input->source), snapshot_of(&input->header), empty)) {
        fprintf(stderr, error_module_input, job->options.input);
        return false;
    }
    job->tree = zen_prepare_module(input->source.mem, job->options.build.field_target_os, text_of(&input->source), snapshot_of(&input->source),
        text_of(&input->header), snapshot_of(&input->header), empty, empty);
    job->built = true;
    return true;
}

// Both paths consume the artifact. A snapshot takes ownership of its byte
// vector and borrows nothing from the module or the emitter that produced it.
static bool parse_artifact(struct parsed_source *source, const char *path, struct zen_record_Artifact artifact) {
    source->mem = zen_system_allocator();
    if (!init_source(source)) {
        zen_artifact_release(artifact);
        fprintf(stderr, error_allocate_snapshot, path);
        return false;
    }
    source->buffer.field_bytes = artifact.field_bytes;
    source->identity.memory = source;
    return accept_snapshot(source, path, snapshot_source(source));
}

static bool stage_artifact(struct batch_job *job, struct output_file *file, struct zen_record_Artifact artifact) {
    const int fd = open_output(file);
    if (fd < 0) {
        zen_artifact_release(artifact);
        return false;
    }
    job->error = zen_artifact_flush(artifact, (size_t)fd);
    return close_output(file, fd) && !job->error.present;
}

// Each worker owns its input and any adjacent header. Importers borrow the
// snapshot once projection has joined, so the file cache needs no locking.
static bool load_memory_input(struct batch_job *job) {
    struct compiler_options options = job->options;
    options.cache = NULL;
    const enum input_mode mode = job->generated_input ? GENERATED_MODULE : DEFERRED_MODULE;
    if (!load_input(&options, &job->input, options.input, mode)) return false;
    if (options.header) {
        job->options.header = options.header;
        job->memory->source = job->input.header;
        job->memory->source.borrowed = true;
    } else if (job->generated_input) {
        fputs(error_registry_header, stderr);
        return false;
    }
    return true;
}

static bool project_interface(struct batch_job *job) {
    if (job->memory && !load_memory_input(job)) return false;
    if (job->generated_input) return true;
    struct module_input *input = &job->input;
    job->snapshot = snapshot_source(&input->source);
    if (job->snapshot.status != ZEN_CST_COPIED) return false;
    input->source.snapshot_length = job->snapshot.byte_count;
    if (job->memory && job->options.header) return true;
    if (!job->memory && !job->header->path) return true;
    if (!prepare_job(job)) return false;
    const struct zen_result_8_Artifact_CompileError header = zen_render_header(input->source.mem,
        &job->tree, text_of(&input->source), text_of(&input->header));
    if (!header.present) {
        job->error = (struct zen_res_record_CompileError){true, header.value.error};
        return false;
    }
    if (job->memory) {
        struct parsed_source *projected = &job->memory->source;
        if (!parse_artifact(projected, job->memory->path, header.value.ok)) return false;
        input->header.identity = projected->identity;
        return true;
    }
    if (!stage_artifact(job, job->header, header.value.ok)) return false;
    if (job->prefetch) job->projected = prefetch_header(input->source.mem, job->header->temporary_path);
    return true;
}

// The registry runs after interface projection and before resolving imports for
// the rest of the batch. Its two outputs are staged like all other artifacts.
static bool stage_registry(struct batch_job *job, struct batch_job *generated) {
    struct module_input *input = &job->input;
    if (!load_input(&job->options, input, job->options.input, STANDALONE_SOURCE) ||
        !load_catalog(&job->options, input)) return false;
    const struct zen_result_13_RegistryFiles_CompileError result = zen_render_registry(
        job->options.build.field_target_os, text_of(&input->source), snapshot_of(&input->source), imported_ast(job->options.cache, &input->catalog));
    if (!result.present) {
        report_compile_error(&job->options, &input->catalog, result.value.error);
        return false;
    }
    const struct zen_record_RegistryFiles files = result.value.ok;
    if (job->memory) {
        if (!parse_artifact(&job->memory->source, job->memory->path, files.field_types)) {
            zen_artifact_release(files.field_dispatch);
            return false;
        }
        return parse_artifact(&generated->input.source, generated->options.input, files.field_dispatch);
    }
    if (!stage_artifact(job, job->header, files.field_types)) {
        zen_artifact_release(files.field_dispatch);
        return false;
    }
    return stage_artifact(job, &job->options.destination, files.field_dispatch);
}

static void release_job(struct batch_job *job) {
    if (job->built) zen_release_prepared(job->tree);
    release_input(job->input);
    job->built = false;
    job->input = (struct module_input){0};
}

static bool emit_module(struct batch_job *job) {
    const struct module_input *input = &job->input;
    if (!job->built && !prepare_job(job)) return false;
    const struct zen_result_8_Artifact_CompileError result = zen_render_prepared(input->source.mem,
        job->options.output, job->options.build, job->options.extract_header, argument(job->options.input), &job->tree, text_of(&input->source), text_of(&input->header),
        imported_ast(job->options.cache, &input->catalog));
    if (!result.present) {
        job->error = (struct zen_res_record_CompileError){true, result.value.error};
        return false;
    }
    if (job->object) *job->object = result;
    else if (!stage_artifact(job, &job->options.destination, result.value.ok)) return false;
    // Discovery has finished. Other workers borrow only from the shared arena.
    release_job(job);
    return true;
}

// Ordinary --batch publishes each result before loading the next module.
int compile_cached(struct compiler_options options) {
    struct batch_job job = {.options = options};
    const bool ok = load_input(&job.options, &job.input, options.input, MODULE) &&
        load_catalog(&job.options, &job.input) && emit_module(&job) && publish_output(&job.options.destination);
    if (job.error.present) report_compile_error(&job.options, &job.input.catalog, job.error.value);
    discard_output(job.options.destination, !ok);
    release_job(&job);
    return ok ? 0 : 1;
}

struct batch_pass {
    struct batch_job **order;
    size_t count;
    atomic_size_t next;
    bool (*run)(struct batch_job *);
};

static void *run_worker(void *data) {
    struct batch_pass *pass = data;
    for (;;) {
        const size_t i = atomic_fetch_add_explicit(&pass->next, 1, memory_order_relaxed);
        if (i >= pass->count) return NULL;
        struct batch_job *job = pass->order[i];
        job->ok = pass->run(job);
    }
}

// Local source needs both semantic checking and emission. Imports need
// declaration checks only. Estimate work once, without copying header text.
static size_t module_work(const struct module_input *input) {
    size_t bytes = 2 * text_of(&input->source).len;
    const struct zen_slice_u8 ranges = text_of(&input->catalog);
    for (size_t i = 0; i < ranges.len; i += sizeof(struct zen_record_ImportedRange)) {
        struct zen_record_ImportedRange range;
        memcpy(&range, ranges.bytes + i, sizeof range);
        bytes += range.field_text.field_end - range.field_text.field_begin;
    }
    return bytes;
}

// Keep the jobs themselves in argument order for diagnostics and publication.
static int largest_first(const void *a, const void *b) {
    const size_t left = (*(struct batch_job *const *)a)->work;
    const size_t right = (*(struct batch_job *const *)b)->work;
    return (left < right) - (left > right);
}

// The calling thread also drains the queue, even if the OS refuses a worker.
static bool run_pass(struct batch_job *jobs, size_t count, size_t workers, bool (*run)(struct batch_job *)) {
    struct batch_job **order = calloc(count, sizeof(*order));
    if (!order) {
        fputs(error_allocate_queue, stderr);
        return false;
    }
    for (size_t i = 0; i < count; ++i) order[i] = &jobs[i];
    if (workers > 1) qsort(order, count, sizeof(*order), largest_first);
    struct batch_pass pass = {.order = order, .count = count, .next = 0, .run = run};
    pthread_t threads[MAX_WORKERS - 1];
    size_t started = 0;
    pthread_attr_t attr;
    if (workers > 1 && !pthread_attr_init(&attr)) {
        if (!pthread_attr_setstacksize(&attr, WORKER_STACK)) {
            while (started + 1 < workers && started + 1 < count &&
                   !pthread_create(&threads[started], &attr, run_worker, &pass)) ++started;
        }
        pthread_attr_destroy(&attr);
    }
    run_worker(&pass);
    for (size_t i = 0; i < started; ++i) pthread_join(threads[i], NULL);
    free(order);
    for (size_t i = 0; i < count; ++i) {
        struct batch_job *job = &jobs[i];
        if (job->ok) continue;
        if (!job->generated_input && job->input.source.snapshot && job->snapshot.status != ZEN_CST_COPIED)
            accept_snapshot(&job->input.source, job->options.input, job->snapshot);
        if (job->error.present) report_compile_error(&job->options, &job->input.catalog, job->error.value);
        return false;
    }
    return true;
}

static bool bind_interface(struct batch_job *job, size_t index, const char *path, bool is_header) {
    struct memory_interface *modules = job->options.cache->memory;
    const char *slash = strrchr(path, '/');
    struct zen_slice_u8 name = argument(slash ? slash + 1 : path);
    if (is_header) {
        name = interface_name(path);
    } else {
        const size_t stem = zen_source_stem(name);
        name.len = stem == name.len ? 0 : stem;
    }
    if (!name.len) {
        fprintf(stderr, error_module_name, path);
        return false;
    }
    job->memory = &modules[index];
    job->memory->path = module_path(job->options.directory, name);
    if (!job->memory->path) return false;
    for (size_t i = 0; i < index; ++i) {
        if (!strcmp(modules[i].path, job->memory->path)) {
            fprintf(stderr, error_duplicate_module, path);
            return false;
        }
    }
    return true;
}

enum batch_width batch_input_width(const struct mac_build *build) {
    if (!build) return SOURCE_OUTPUT_AND_HEADER;
    return build->memory ? SOURCE_ONLY : SOURCE_AND_DESTINATION;
}

int compile_batch(struct compiler_options options, char **paths, size_t modules, size_t workers,
                  char **registry, struct mac_build *build) {
    const size_t count = modules + (registry != NULL);
    struct batch_job *jobs = calloc(count, sizeof(*jobs));
    struct output_file *headers = calloc(count, sizeof(*headers));
    struct zen_result_8_Artifact_CompileError *objects = build ? calloc(modules, sizeof(*objects)) : NULL;
    const bool memory = build && build->memory;
    struct memory_interface *interfaces = memory ? calloc(count, sizeof(*interfaces)) : NULL;
    options.cache->memory = interfaces;
    const size_t width = batch_input_width(build);
    struct batch_job *generated = NULL;
    bool ok = jobs && headers && (!build || objects) && (!memory || interfaces);
    if (!ok) fputs(error_allocate_batch, stderr);
    for (size_t i = 0; ok && i < modules; ++i, paths += width) {
        struct batch_job *job = &jobs[i];
        job->options = options;
        job->options.input = paths[0];
        if (build) job->object = &objects[i];
        else job->options.destination.path = paths[1];
        job->header = &headers[i];
        job->prefetch = registry && workers > 1;
        job->generated_input = registry && !strcmp(paths[0], registry[REGISTRY_SOURCE_PATH]);
        if (job->generated_input) generated = job;
        if (memory) {
            ok = bind_interface(job, i, paths[0], false);
            struct stat info;
            if (workers > 1 && !job->generated_input && !stat(paths[0], &info) && info.st_size > 0)
                job->work = (size_t)info.st_size;
            continue;
        }
        if (strcmp(paths[width - 1], skip_header)) headers[i].path = paths[width - 1];
        if (job->generated_input && job->header->path) {
            fputs(error_registry_header, stderr);
            ok = false;
        } else if (!job->generated_input) {
            ok = prepare_output(job->header, true) && load_input(&job->options, &job->input, paths[0], DEFERRED_MODULE);
        }
    }
    if (ok && registry && !generated) {
        fputs(error_missing_registry, stderr);
        ok = false;
    }
    if (ok && !memory) {
        for (size_t i = 0; i < modules; ++i) jobs[i].work = text_of(&jobs[i].input.source).len;
    }
    build_phase(phase_inputs);
    if (ok) ok = run_pass(jobs, modules, workers, project_interface);
    // Transfer successful projections even when a later job failed.
    for (size_t i = 0; jobs && i < modules; ++i) {
        struct cached_interface *item = jobs[i].projected;
        if (!item) continue;
        item->next = options.cache->first;
        options.cache->first = item;
    }
    build_phase(phase_projection);
    options.cache->staged = memory ? NULL : headers;
    options.cache->staged_count = count;
    if (ok && registry) {
        struct batch_job *job = &jobs[modules];
        job->options = options;
        job->options.input = registry[REGISTRY_IMPORTS_PATH];
        job->header = &headers[modules];
        if (memory) {
            ok = bind_interface(job, modules, registry[REGISTRY_OUTPUTS_PATH], true);
        } else {
            job->options.destination.path = registry[REGISTRY_SOURCE_PATH];
            job->header->path = registry[REGISTRY_OUTPUTS_PATH];
            ok = prepare_output(job->header, true);
        }
        if (ok) ok = stage_registry(job, generated);
    }
    if (memory && ok) options.cache->parsed += count;
    build_phase(phase_registry);
    for (size_t i = 0; ok && i < modules; ++i) {
        struct batch_job *job = &jobs[i];
        if (!memory && job->generated_input)
            ok = load_input(&job->options, &job->input, jobs[modules].options.destination.temporary_path, MODULE);
        if (ok) ok = load_catalog(&job->options, &job->input);
        if (ok && workers > 1) job->work = module_work(&job->input);
    }
    build_phase(phase_discovery);
    if (ok) ok = run_pass(jobs, modules, workers, emit_module);
    build_phase(phase_compile);
    if (ok && build) ok = stage_mac(build, objects, modules);
    for (size_t i = 0; objects && i < modules; ++i) {
        if (objects[i].present) zen_artifact_release(objects[i].value.ok);
    }
    free(objects);
    for (size_t i = 0; jobs && headers && i < count; ++i) {
        release_job(&jobs[i]);
    }
    for (size_t i = 0; interfaces && i < count; ++i) {
        release_source(interfaces[i].source);
        free(interfaces[i].path);
    }
    free(interfaces);
    for (size_t i = 0; ok && i < count; ++i) {
        ok = publish_output(&jobs[i].options.destination) && publish_output(&headers[i]);
    }
    if (ok && build) ok = publish_output(&build->output);
    if (build) discard_output(build->output, !ok);
    for (size_t i = 0; jobs && headers && i < count; ++i) {
        discard_output(jobs[i].options.destination, !ok);
        discard_output(headers[i], !ok);
    }
    free(headers);
    free(jobs);
    return ok ? 0 : 1;
}
