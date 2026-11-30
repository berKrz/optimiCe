#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "io/io.h"

// --- Values ---

static int write_run(FILE* f, const JobView* job) { return fprintf(f, "%s", job->label); }

static int write_replicate(FILE* f, const JobView* job) { return fprintf(f, "%d", job->replicate); }

static int write_seed(FILE* f, const JobView* job) { return fprintf(f, "0x%08x", job->seed); }

static int write_fitness(FILE* f, const JobView* job) {
  char num[FMT_EXACT_LEN];
  fmt_exact(num, job->res->fitness);
  return fprintf(f, "%s", num);
}

static int write_iterations(FILE* f, const JobView* job) {
  return fprintf(f, "%d", job->res->stop.iterations);
}

static int write_evaluations(FILE* f, const JobView* job) {
  return fprintf(f, "%" PRIu64, job->res->evaluations);
}

static int write_skipped(FILE* f, const JobView* job) {
  return fprintf(f, "%" PRIu64, job->res->skipped);
}

static int write_stop(FILE* f, const JobView* job) {
  return fprintf(f, "%s", enum_name(stop_reason_table, job->res->stop.reason));
}

// Coordinates separated by spaces, which keeps the position one value whatever n_dims is
static int write_position(FILE* f, const JobView* job) {
  char num[FMT_EXACT_LEN];
  int  n = 0;
  for (int d = 0; d < job->n_dims; d++) {
    fmt_exact(num, job->res->pos[d]);
    n += fprintf(f, "%s%s", d ? " " : "", num);
  }
  return n;
}

// --- Widths ---

// Digits of a non-negative count
static int digits(uint64_t n) {
  int d = 1;
  while (n >= 10) n /= 10, d++;
  return d;
}

static int width_run(const Batch* batch) {
  int w = 0;
  for (int k = 0; k < batch->n_runs; k++) {
    int len = (int) strlen(batch->runs[k].label);
    if (len > w) w = len;
  }
  return w;
}

static int width_replicate(const Batch* batch) { return digits((uint64_t) batch->replicates - 1); }

static int width_seed(const Batch* batch) {
  (void) batch;
  return 10;
}

static int width_fitness(const Batch* batch) {
  (void) batch;
  return FMT_EXACT_WIDTH;
}

// A run never goes past its iteration cap; without one, nothing bounds the count but its type
static int width_iterations(const Batch* batch) {
  int w = 0;
  for (int k = 0; k < batch->n_runs; k++) {
    int cap = batch->runs[k].cfg.iterations;
    int len = cap > 0 ? digits((uint64_t) cap) : digits(INT32_MAX);
    if (len > w) w = len;
  }
  return w;
}

// Only the exact cutoff keeps the count within the evaluation cap: the iteration cutoff finishes
// the iteration that went over, by as much as it takes
static int width_evaluations(const Batch* batch) {
  int w = 0;
  for (int k = 0; k < batch->n_runs; k++) {
    const Config* cfg = &batch->runs[k].cfg;
    int           len = cfg->evaluations > 0 && cfg->evaluation_cutoff == CUTOFF_EXACT ?
                            digits((uint64_t) cfg->evaluations) :
                            digits(UINT64_MAX);
    if (len > w) w = len;
  }
  return w;
}

// Only the exact cutoff skips evaluations, and only with an evaluation cap; how many it skips in
// the iteration that ran out depends on the algorithm, so nothing bounds the count but its type
static int width_skipped(const Batch* batch) {
  for (int k = 0; k < batch->n_runs; k++) {
    const Config* cfg = &batch->runs[k].cfg;
    if (cfg->evaluations > 0 && cfg->evaluation_cutoff == CUTOFF_EXACT) return digits(UINT64_MAX);
  }
  return 1;
}

static int width_stop(const Batch* batch) {
  (void) batch;
  int w = 0;
  for (int s = 0; stop_reason_table[s].name; s++) {
    int len = (int) strlen(stop_reason_table[s].name);
    if (len > w) w = len;
  }
  return w;
}

// Every coordinate at its widest, a space between each
static int width_position(const Batch* batch) {
  int w = 0;
  for (int k = 0; k < batch->n_runs; k++) {
    int len = batch->runs[k].cfg.n_dims * (FMT_EXACT_WIDTH + 1) - 1;
    if (len > w) w = len;
  }
  return w;
}

// A column named `name`, written by write_<name> and sized by width_<name>
#define JOB_COLUMN(name, values, desc) \
  { #name, write_##name, width_##name, values, desc }

const JobColumn job_columns[] = {
    JOB_COLUMN(run, NULL,
               "The run's label: its algorithm and its place among that algorithm's runs"),
    JOB_COLUMN(replicate, NULL, "Replicate number, from 0"),
    JOB_COLUMN(seed, NULL, "The job's seed, in hex; setting `seed` to it reproduces the job"),
    JOB_COLUMN(fitness, NULL, "Best fitness found"),
    JOB_COLUMN(iterations, NULL, "Iterations completed"),
    JOB_COLUMN(evaluations, NULL,
               "Fitness evaluations used, not counting any the exact cutoff skipped"),
    JOB_COLUMN(skipped, NULL, "Evaluations the exact cutoff skipped in the last iteration"),
    JOB_COLUMN(stop, stop_reason_table, "Why the run stopped"),
    JOB_COLUMN(position, NULL, "The best position, its coordinates separated by spaces"),
    {NULL},
};
