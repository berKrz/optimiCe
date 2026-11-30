#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "io/io.h"

void wait_for_enter(void) {
  if (!g_opts.interactive) return;
  printf("\n  [Press Enter to continue...]\n");
  while (getchar() != '\n');
}

void print_separator(void) {
  printf("\n");
  for (int i = 0; i < LINE_WIDTH / 2; i++) printf("- ");
  printf("\n\n");
}

void print_iteration_header(const StopState* st) {
  char buf[32];
  int  n = snprintf(buf, sizeof(buf), "=== Iteration %d ", st->iterations);
  printf("%s", buf);
  for (int i = n; i < LINE_WIDTH; i++) printf("=");
  printf("\n\n");
}

void fmt_exact(char* buf, double x) {
  // %.17g always reads back exactly; NaN never compares equal, so it falls through to there
  for (int p = 6; p <= 17; p++) {
    snprintf(buf, FMT_EXACT_LEN, "%.*g", p, x);
    if (strtod(buf, NULL) == x) return;
  }
}

void print_result(const RunResult* r) {
  for (int i = 0; i < LINE_WIDTH; i++) printf("=");
  printf("\n");

  char buf[32];
  int  n = snprintf(buf, sizeof(buf), "=== Final Result ");
  printf("%s", buf);
  for (int i = n; i < LINE_WIDTH; i++) printf("=");
  printf("\n\n");

  printf("Best solution:\n");
  printf("   pos: [ ");
  for (int d = 0; d < g_cfg.n_dims; d++) printf("%7.3f ", r->pos[d]);
  printf("]\n");
  char fit[FMT_EXACT_LEN];
  fmt_exact(fit, r->fitness);
  printf("   fitness = %s\n\n", fit);

  StopReason why = r->stop.reason;
  if (why == STOP_TARGET)
    printf("Stopped early: target fitness %g reached\n\n", g_cfg.target_fitness);
  else if (why == STOP_STAGNATION)
    printf("Stopped early: no improvement for %d iterations\n\n", g_cfg.stagnation);
  else if (why == STOP_ITERATIONS && g_cfg.budget == BUDGET_ITERATIONS)
    printf("Stopped: iteration budget of %d reached\n\n", g_cfg.iterations);
  else if (why == STOP_ITERATIONS)
    printf("Stopped early: iteration cap of %d reached\n\n", g_cfg.iterations);
  else if (why == STOP_EVALUATIONS && g_cfg.budget == BUDGET_EVALUATIONS)
    printf("Stopped: evaluation budget of %d reached\n\n", g_cfg.evaluations);
  else if (why == STOP_EVALUATIONS)
    printf("Stopped early: evaluation cap of %d reached\n\n", g_cfg.evaluations);

  printf("Iterations: %d\n", r->stop.iterations);
  printf("Evaluations: %" PRIu64, r->evaluations);
  if (r->skipped > 0)
    printf(" (%" PRIu64 " skipped: the %s ran out mid-iteration)", r->skipped,
           g_cfg.budget == BUDGET_EVALUATIONS ? "budget" : "evaluation cap");
  printf("\n");
  printf("Algorithm: %s    Seed: 0x%08x\n", g_cfg.algorithm->name, g_cfg.seed);
  for (int i = 0; i < LINE_WIDTH; i++) printf("=");
  printf("\n");
}

void print_vec(const double* v) {
  printf("[ ");
  for (int d = 0; d < g_cfg.n_dims; d++) printf("%7.3f ", v[d]);
  printf("]");
}

// --- Batch output ---

void print_batch_header(const Batch* batch, int n_threads) {
  printf("Batch: %d run%s x %d replicate%s = %d jobs    Base seed: 0x%08x\n", batch->n_runs,
         batch->n_runs == 1 ? "" : "s", batch->replicates, batch->replicates == 1 ? "" : "s",
         batch_jobs(batch), batch->seed);
  // The thread count depends on the machine, so it stays out of stdout
  fflush(stdout);
  fprintf(stderr, "Threads: %d\n", n_threads);
  printf("\n");
}

// Screen lines `len` characters take on a terminal `cols` wide; an empty line still takes one
static long screen_lines(int len, int cols) { return len <= cols ? 1 : (len + cols - 1) / cols; }

// Pads a value of `len` characters to `width`, then separates it from the next column
static int pad(int len, int width, int last) {
  if (last) return 0;
  int n = width > len ? width - len : 0;
  printf("%*s  ", n, "");
  return n + 2;
}

// Every column's title, capitalized and padded like the values below it
static int print_header(const JobTable* t) {
  int len = 0;
  for (int c = 0; job_columns[c].name; c++) {
    const char* name = job_columns[c].name;
    printf("%c%s", toupper((unsigned char) name[0]), name + 1);
    len += (int) strlen(name) + pad((int) strlen(name), t->widths[c], !job_columns[c + 1].name);
  }
  printf("\n");
  return len;
}

// Counts what was just printed, a line `len` long and the blank line after it, if any
static void count_lines(JobTable* t, int len) {
  if (t->spaced) printf("\n");
  if (!t->cols) return;
  t->lines += screen_lines(len, t->cols) + t->spaced;
}

JobTable job_table_begin(const Batch* batch) {
  int      n = 0;
  JobTable t = {0};
  while (job_columns[n].name) n++;
  t.widths = xmalloc((size_t) n * sizeof(int));

  // The widest row: every column at its widest, two spaces between each
  int row = 2 * (n - 1);
  for (int c = 0; c < n; c++) {
    int title    = (int) strlen(job_columns[c].name);
    int values   = job_columns[c].width(batch);
    t.widths[c]  = values > title ? values : title;
    row         += t.widths[c];
  }

  struct winsize ws;
  if (isatty(STDOUT_FILENO) && ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 &&
      ws.ws_row > 0) {
    t.cols   = ws.ws_col;
    t.rows   = ws.ws_row;
    t.spaced = row > t.cols;
  }
  count_lines(&t, print_header(&t));
  return t;
}

void print_job_line(JobTable* t, const JobView* job) {
  int len = 0;
  for (int c = 0; job_columns[c].name; c++) {
    int n  = job_columns[c].write(stdout, job);
    len   += n + pad(n, t->widths[c], !job_columns[c + 1].name);
  }
  printf("\n");
  count_lines(t, len);
}

// The header is still on screen when everything since it fits above the line the shell prompt
// takes once optimiCe exits
void job_table_end(JobTable* t) {
  if (t->cols && t->lines > t->rows - 1) print_header(t);
  free(t->widths);
  t->widths = NULL;
}
