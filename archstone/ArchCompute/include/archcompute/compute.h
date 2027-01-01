#ifndef ARCHCOMPUTE_COMPUTE_H
#define ARCHCOMPUTE_COMPUTE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Version 1: native uint32_t words, including IEEE binary32 bit patterns. */
#define AC_ABI_VERSION 1u
typedef enum ac_type { AC_U32=1, AC_F32=2 } ac_type;
typedef enum ac_op {
    AC_INPUT=0, AC_ADD=1, AC_SUB=2, AC_MUL=3, AC_AND=4, AC_OR=5,
    AC_XOR=6, AC_MIN=7, AC_MAX=8, AC_SUM=9
} ac_op;
#define AC_OP_BIT(op) (UINT64_C(1) << (unsigned)(op))
#define AC_TYPE_BIT(type) (UINT64_C(1) << (unsigned)(type))
typedef enum ac_kind { AC_CPU=1, AC_GPU=2, AC_NPU=3, AC_FPGA=4, AC_DSP=5,
    AC_ASIC=6, AC_DPU=7, AC_MCU=8, AC_REMOTE=9, AC_VIRTUAL=10, AC_OTHER=11 } ac_kind;
typedef enum ac_access { AC_RUNTIME=1, AC_NATIVE=2, AC_USER_DRIVER=3,
    AC_KERNEL_DRIVER=4, AC_REMOTE_ACCESS=5, AC_SIMULATED=6 } ac_access;
typedef struct ac_resource {
    uint32_t struct_size, abi_version;
    const char *id, *domain, *label;
    ac_kind kind; ac_access access;
    uint64_t type_mask, op_mask, memory_bytes, max_words;
    double latency_ns, ns_per_word, transfer_ns_per_word;
} ac_resource;
/* Borrowed arrays valid only during the call. For sum, output has one word.
 * For other operations, output has count words. For sum, b == NULL.
 * All other operations have two count-word inputs. Return zero on success.
 * Callbacks for distinct domains may run concurrently. No exception may
 * cross the C boundary. Providers are trusted native code, NOT a sandbox. */
typedef int (*ac_execute_fn)(void *user, ac_type type, ac_op op, size_t count,
    const uint32_t *a, const uint32_t *b, uint32_t *out, char *error, size_t error_cap);
typedef void (*ac_release_fn)(void *user);
typedef struct ac_provider {
    uint32_t struct_size, abi_version;
    ac_resource resource;
    void *user;
    ac_execute_fn execute;
    ac_release_fn release;
} ac_provider;
typedef struct ac_engine ac_engine;
typedef struct ac_program ac_program;
typedef struct ac_plan ac_plan;
typedef struct ac_result ac_result;
typedef struct ac_binding { const char *name; const uint32_t *words; size_t count; } ac_binding;
typedef struct ac_placement_candidate {
    const char *resource;
    size_t count;
    uint64_t score; /* quantized predicted cost per word */
} ac_placement_candidate;
/* Single control thread; select an index, negative rejects the proposed plan.
 * The callback cannot change the candidate table. It cannot coexist with
 * synth_selection, which requires the minimum candidate. */
typedef int (*ac_choose_fn)(void *user, size_t node,size_t offset,ac_type,ac_op,
                            const ac_placement_candidate *,size_t);
typedef struct ac_options {
    uint32_t struct_size, abi_version;
    size_t tile_words, max_live_bytes;
    int parallel, use_profiles, integer_proofs, synth_selection;
    const char *only_resource; /* NULL permits all registered resources */
    ac_choose_fn choose; void *choose_user;
} ac_options;
typedef struct ac_tile {
    size_t node, offset, count;
    const char *resource; double estimated_ns;
} ac_tile;
typedef struct ac_sample {
    size_t node, offset, count; const char *resource; uint64_t elapsed_ns;
} ac_sample;
uint32_t ac_abi_version(void);
const char *ac_last_error(void); /* per-thread, valid until the next API call */
void ac_options_init(ac_options *);
ac_engine *ac_engine_create(void);
void ac_engine_free(ac_engine *);
int ac_engine_add_cpu(ac_engine *, int simd);
int ac_engine_add_parallel_cpu(ac_engine *, unsigned threads); /* 0 = bounded auto */
/* Takes ownership of user only after successful registration. */
int ac_engine_register(ac_engine *, const ac_provider *);
int ac_engine_discover_opencl(ac_engine *, size_t *added);
int ac_opencl_available(void);
int ac_engine_discover_vulkan(ac_engine *, size_t *added);
int ac_vulkan_available(void);
/* Registers visible eligible NVIDIA devices. A missing driver or disabled
 * build reports an error; no visible CUDA devices succeeds with *added == 0. */
int ac_engine_discover_cuda(ac_engine *, size_t *added);
int ac_cuda_available(void); /* build support only */
int ac_ipc_available(void);
int ac_engine_add_virtual(ac_engine *, const ac_resource *);
int ac_engine_add_kernel_device(ac_engine *, const ac_resource *, const char *path);
int ac_engine_add_ipc(ac_engine *, const ac_resource *, int read_fd, int write_fd, int timeout_ms);
int ac_ipc_serve_cpu(int read_fd,int write_fd,int simd,size_t max_requests,int timeout_ms);
size_t ac_engine_resource_count(const ac_engine *);
int ac_engine_resource(const ac_engine *, size_t, ac_resource *);
ac_program *ac_program_parse(const char *, size_t);
void ac_program_free(ac_program *);
ac_plan *ac_engine_plan(ac_engine *, const ac_program *, const ac_options *);
void ac_plan_free(ac_plan *);
size_t ac_plan_tile_count(const ac_plan *);
int ac_plan_tile(const ac_plan *, size_t, ac_tile *);
/* Plan proof strings are borrowed. A proof covers tile bounds, not hardware correctness. */
const char *ac_plan_tile_proof(const ac_plan *, size_t);
const char *ac_plan_selection_proof(const ac_plan *, size_t);
size_t ac_plan_score_count(const ac_plan *, size_t tile);
int ac_plan_score(const ac_plan *, size_t tile,size_t candidate,const char **resource,uint64_t *score);
int ac_engine_verify_plan(ac_engine *, const ac_program *, const ac_plan *, const ac_options *);
ac_result *ac_engine_run(ac_engine *, const ac_program *, const ac_plan *,
    const ac_binding *, size_t, const ac_options *);
void ac_result_free(ac_result *);
size_t ac_result_count(const ac_result *);
const char *ac_result_name(const ac_result *, size_t);
const uint32_t *ac_result_words(const ac_result *, size_t, size_t *, ac_type *);
size_t ac_result_sample_count(const ac_result *);
int ac_result_sample(const ac_result *, size_t, ac_sample *);
int ac_engine_save_profiles(ac_engine *, const char *directory);
int ac_engine_load_profiles(ac_engine *, const char *directory);

/* LibEvt DAG extension. The capability query is present even in builds without
 * LibEvt. ac_dag_loop is a native LibEvt evt_loop; an existing native loop
 * with workers can also be supplied to submit_dag. All operations except
 * job_cancel are owner-thread only. Callbacks must not reenter the control API. */
typedef struct evt_loop ac_dag_loop;
typedef struct ac_dag_job ac_dag_job;
enum ac_dag_status { AC_DAG_PENDING=0, AC_DAG_READY=1, AC_DAG_CANCELLED=2 };
int ac_dag_available(void);
/* Zero selects LibEvt's default for either bound. The caller owns the loop. */
ac_dag_loop *ac_dag_loop_create(unsigned workers, size_t max_pending);
/* wait=0 pumps without blocking, wait=1 may wait for one loop iteration.
 * Returns 0 on success or -1 on error; keep pumping until your jobs are ready. */
int ac_dag_loop_pump(ac_dag_loop *, int wait);
/* Fails without destroying a busy loop, including pending posts and work.
 * A caller using its own LibEvt loop must also keep it alive through delivery. */
int ac_dag_loop_free(ac_dag_loop *);
/* Copies program, plan and bindings before returning. The provider snapshot
 * retains registered user data until the last native reference is released.
 * release can run on a worker; no more execute calls use that data afterward. */
ac_dag_job *ac_engine_submit_dag(ac_engine *, ac_dag_loop *, const ac_program *,
    const ac_plan *, const ac_binding *, size_t, const ac_options *);
/* Thread-safe request, returns 0 or -1. Running calls drain; completion or
 * failure may win the race. Synchronize cancellation with handle destruction. */
int ac_dag_job_cancel(ac_dag_job *);
/* PENDING or READY (including failed and cancelled jobs), or -1 on error. */
int ac_dag_job_poll(const ac_dag_job *);
/* Nonblocking, one-shot if ready: READY transfers an owning *out, CANCELLED
 * reports cancellation, -1 reports failure via ac_last_error. *out is NULL
 * otherwise. PENDING does not consume the job. */
int ac_dag_job_take_result(ac_dag_job *, ac_result **out);
/* Requests cancellation and discards the handle without pumping or waiting.
 * Pump the loop to drain abandoned work before freeing it. Returns 0 or -1. */
int ac_dag_job_free(ac_dag_job *);

typedef struct ac_api {
    uint32_t struct_size, abi_version;
    ac_engine *(*create)(void);
    void (*destroy)(ac_engine *);
    int (*register_provider)(ac_engine *, const ac_provider *);
    ac_program *(*parse)(const char *, size_t);
    void (*free_program)(ac_program *);
    ac_plan *(*plan)(ac_engine *, const ac_program *, const ac_options *);
    void (*free_plan)(ac_plan *);
    ac_result *(*run)(ac_engine *, const ac_program *, const ac_plan *, const ac_binding *, size_t, const ac_options *);
    void (*free_result)(ac_result *);
    const char *(*error)(void);
    /* Append-only v1 extension. Check struct_size before accessing these. */
    void (*options_init)(ac_options *);
    int (*add_cpu)(ac_engine *, int);
    int (*add_parallel_cpu)(ac_engine *, unsigned);
    int (*discover_opencl)(ac_engine *, size_t *);
    int (*opencl_available)(void);
    int (*ipc_available)(void);
    int (*add_virtual)(ac_engine *, const ac_resource *);
    int (*add_kernel_device)(ac_engine *, const ac_resource *, const char *);
    int (*add_ipc)(ac_engine *, const ac_resource *, int, int, int);
    int (*ipc_serve_cpu)(int, int, int, size_t, int);
    size_t (*resource_count)(const ac_engine *);
    int (*resource)(const ac_engine *, size_t, ac_resource *);
    size_t (*tile_count)(const ac_plan *);
    int (*tile)(const ac_plan *, size_t, ac_tile *);
    const char *(*tile_proof)(const ac_plan *, size_t);
    const char *(*selection_proof)(const ac_plan *, size_t);
    size_t (*score_count)(const ac_plan *, size_t);
    int (*score)(const ac_plan *, size_t, size_t, const char **, uint64_t *);
    int (*verify_plan)(ac_engine *, const ac_program *, const ac_plan *, const ac_options *);
    size_t (*result_count)(const ac_result *);
    const char *(*result_name)(const ac_result *, size_t);
    const uint32_t *(*result_words)(const ac_result *, size_t, size_t *, ac_type *);
    size_t (*sample_count)(const ac_result *);
    int (*sample)(const ac_result *, size_t, ac_sample *);
    int (*save_profiles)(ac_engine *, const char *);
    int (*load_profiles)(ac_engine *, const char *);
    int (*discover_vulkan)(ac_engine *, size_t *);
    int (*vulkan_available)(void);
    int (*dag_available)(void);
    ac_dag_loop *(*dag_loop_create)(unsigned, size_t);
    int (*dag_loop_pump)(ac_dag_loop *, int);
    int (*dag_loop_free)(ac_dag_loop *);
    ac_dag_job *(*submit_dag)(ac_engine *, ac_dag_loop *, const ac_program *,
        const ac_plan *, const ac_binding *, size_t, const ac_options *);
    int (*dag_job_cancel)(ac_dag_job *);
    int (*dag_job_poll)(const ac_dag_job *);
    int (*dag_job_take_result)(ac_dag_job *, ac_result **);
    int (*dag_job_free)(ac_dag_job *);
    int (*discover_cuda)(ac_engine *, size_t *);
    int (*cuda_available)(void);
} ac_api;
/* Exact version negotiation. The returned immutable table has static lifetime.
 * struct_size is its actual size; later libraries may append v1 fields. */
const ac_api *ac_get_api(uint32_t version);
#ifdef __cplusplus
}
#endif
#endif
