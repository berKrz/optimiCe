#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config/config.h"
#include "core/core.h"
#include "io/io.h"

int batch_jobs(const Batch* batch) { return batch->n_runs * batch->replicates; }

// Copies a run's two configs into this thread's g_cfg and algorithm cfg
static void load_run(const RunConfig* rc) {
  const Algorithm* algo = rc->cfg.algorithm;
  g_cfg_rw              = rc->cfg;
  memcpy(algo->cfg_base(), rc->algo_cfg, algo->cfg_size);
}

static uint32_t job_seed(const Batch* batch, int r) { return batch->seed + (uint32_t) r; }

UNITTEST void run_job(const Batch* batch, int j, RunResult* out);
UNITTEST void run_job(const Batch* batch, int j, RunResult* out) {
  const RunConfig* rc = &batch->runs[j / batch->replicates];
  int              r  = j % batch->replicates;

  char where[64];
  snprintf(where, sizeof(where), "%s, replicate %d", rc->label, r);

  load_run(rc);
  g_cfg_rw.seed = job_seed(batch, r);
  g_where       = where;
  rng_init(g_cfg.seed);
  evaluations_reset();
  rc->cfg.algorithm->run(out);
  out->evaluations = evaluations();
  out->skipped     = evaluations_skipped();
  g_where          = NULL;
}

// --- Multi-job output ---

// Keeps job lines in job order while jobs finish in any order
typedef struct {
  const Batch*     batch;
  const RunResult* results;
  char*            done;    // done[j] = 1 once job j has finished
  int              cursor;  // next job to print
  JobTable         table;
} Printer;

// Job j's finished result, as the terminal and the results file see it
static JobView job_view(const Batch* batch, int j, const RunResult* res) {
  const RunConfig* rc = &batch->runs[j / batch->replicates];
  int              r  = j % batch->replicates;
  return (JobView) {.label     = rc->label,
                    .replicate = r,
                    .seed      = job_seed(batch, r),
                    .n_dims    = rc->cfg.n_dims,
                    .res       = res};
}

// Marks job j finished and prints every line the cursor can now reach: a line is printed once all
// jobs before it have finished, so lines come out in job order as soon as they can
static void job_finished(Printer* p, int j) {
  const Batch* batch = p->batch;
  int          total = batch_jobs(batch);
  p->done[j]         = 1;

  while (p->cursor < total && p->done[p->cursor]) {
    // The job's terminal line, then its row in the --output file, if any: both in job order
    JobView job = job_view(batch, p->cursor, &p->results[p->cursor]);
    print_job_line(&p->table, &job);
    output_row(&job);
    p->cursor++;
  }
  fflush(stdout);
}

// --- Worker pool ---

// Every job is known up front, so the pool is a shared counter: each worker takes the next job
// number, runs it, and takes another until none remain
// A job only touches its own thread's state (g_cfg, the algorithm's cfg, the RNG, g_where) and
// its own results[j], so workers never wait for each other; the mutex only guards the printer

typedef struct {
  const Batch*    batch;
  RunResult*      results;
  Printer*        printer;
  atomic_int      next;  // next job to hand out
  pthread_mutex_t print_lock;
} Pool;

static void* worker(void* arg) {
  Pool* pool  = arg;
  int   total = batch_jobs(pool->batch);

  for (;;) {
    int j = atomic_fetch_add(&pool->next, 1);
    if (j >= total) break;

    run_job(pool->batch, j, &pool->results[j]);

    pthread_mutex_lock(&pool->print_lock);
    job_finished(pool->printer, j);
    pthread_mutex_unlock(&pool->print_lock);
  }
  return NULL;
}

// More threads than cores only adds switching overhead for CPU-bound jobs
static int thread_count(int total) {
  long cores = sysconf(_SC_NPROCESSORS_ONLN);
  if (cores < 1) cores = 1;
  return total < cores ? total : (int) cores;
}

static void run_pool(Pool* pool, int n_threads) {
  atomic_init(&pool->next, 0);
  if (pthread_mutex_init(&pool->print_lock, NULL) != 0) die("could not create a mutex");

  if (n_threads == 1) {
    worker(pool);  // nothing to share the work with: run it on the calling thread
  } else {
    pthread_t* threads = xmalloc((size_t) n_threads * sizeof(pthread_t));
    for (int i = 0; i < n_threads; i++)
      if (pthread_create(&threads[i], NULL, worker, pool) != 0)
        die("could not start a worker thread");
    for (int i = 0; i < n_threads; i++) pthread_join(threads[i], NULL);
    free(threads);
  }

  pthread_mutex_destroy(&pool->print_lock);
}

// --- Entry point ---

void run_batch(const Batch* batch) {
  int total = batch_jobs(batch);

  // One pos buffer for every job, each slice sized by its run's n_dims
  size_t n_pos = 0;
  for (int k = 0; k < batch->n_runs; k++)
    n_pos += (size_t) batch->runs[k].cfg.n_dims * batch->replicates;

  RunResult* results = xcalloc((size_t) total, sizeof(RunResult));
  double*    pos     = xmalloc(n_pos * sizeof(double));
  char*      done    = xcalloc((size_t) total, 1);

  size_t off = 0;
  for (int j = 0; j < total; j++) {
    results[j].pos  = pos + off;
    off            += (size_t) batch->runs[j / batch->replicates].cfg.n_dims;
  }

  if (total == 1) {
    // Single job: per-iteration output, then the full footer (g_cfg still holds the job's config)
    run_job(batch, 0, &results[0]);
    print_result(&results[0]);
    JobView job = job_view(batch, 0, &results[0]);
    output_row(&job);
  } else {
    int n_threads = thread_count(total);
    print_batch_header(batch, n_threads);

    Printer printer = {
        .batch = batch, .results = results, .done = done, .table = job_table_begin(batch)};
    Pool pool = {.batch = batch, .results = results, .printer = &printer};
    run_pool(&pool, n_threads);
    job_table_end(&printer.table);
  }

  free(done);
  free(pos);
  free(results);
}

void dump_batch(const Batch* batch) {
  printf("# batch\n");
  printf("seed           = 0x%08x%s\n", batch->seed, batch->seed_generated ? "  (generated)" : "");
  printf("replicates     = %d\n", batch->replicates);

  for (int k = 0; k < batch->n_runs; k++) {
    printf("\n# run %s\n", batch->runs[k].label);
    load_run(&batch->runs[k]);
    dump_config();
  }
}

void free_batch(Batch* batch) {
  for (int k = 0; k < batch->n_runs; k++) free(batch->runs[k].algo_cfg);
  free(batch->runs);
  batch->runs   = NULL;
  batch->n_runs = 0;
}
