#include <criterion/criterion.h>
#include <criterion/new/assert.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "unittest.h"

// What a results file value can never contain: it would need quoting
#define FORBIDDEN ",\"\n"

static void expect_clean(const char* text, const char* what) {
  cr_expect(strpbrk(text, FORBIDDEN) == NULL, "%s '%s' contains ',', '\"' or a newline", what,
            text);
}

// --- Names the values come from ---

Test(columns, names_are_clean) {
  for (int c = 0; job_columns[c].name; c++) expect_clean(job_columns[c].name, "column name");
  for (int a = 0; algorithms[a]; a++) expect_clean(algorithms[a]->name, "algorithm name");
  for (int s = 0; stop_reason_table[s].name; s++)
    expect_clean(stop_reason_table[s].name, "stop reason");

  // Batch fields are `# name: value` comment lines, where only a newline would break the file
  for (int i = 0; batch_fields[i].name; i++)
    cr_expect(strchr(batch_fields[i].name, '\n') == NULL,
              "batch field name '%s' contains a newline", batch_fields[i].name);
}

// --- Every column's values ---

static const double extremes[] = {
    NAN, INFINITY, -INFINITY, -0.0, 0.0, DBL_TRUE_MIN, DBL_MIN, DBL_MAX, -DBL_MAX, 1.0 / 3.0,
};
#define N_EXTREMES ((int) (sizeof(extremes) / sizeof(extremes[0])))

// Writes every column of `job` and checks each value, and that `write` returns its length
static void check_job(const JobView* job) {
  for (int c = 0; job_columns[c].name; c++) {
    char*  text = NULL;
    size_t len  = 0;
    FILE*  f    = open_memstream(&text, &len);
    cr_assert(f != NULL);
    int n = job_columns[c].write(f, job);
    cr_assert(eq(int, fclose(f), 0));
    cr_expect(eq(int, n, (int) len), "column '%s' returned %d for '%s'", job_columns[c].name, n,
              text);
    expect_clean(text, job_columns[c].name);
    free(text);
  }
}

// A label for every algorithm, every stop reason, extreme fitness values and an extreme position
Test(columns, values_are_clean) {
  double pos[N_EXTREMES];
  memcpy(pos, extremes, sizeof(pos));

  for (int a = 0; algorithms[a]; a++) {
    char label[64];
    snprintf(label, sizeof(label), "%s-%d", algorithms[a]->name, INT32_MAX);
    for (int s = 0; stop_reason_table[s].name; s++) {
      for (int x = 0; x < N_EXTREMES; x++) {
        RunResult res = {
            .fitness     = extremes[x],
            .pos         = pos,
            .stop        = {.iterations = INT32_MAX, .reason = stop_reason_table[s].value},
            .evaluations = UINT64_MAX,
            .skipped     = UINT64_MAX,
        };
        JobView job = {.label     = label,
                       .replicate = INT32_MAX,
                       .seed      = UINT32_MAX,
                       .n_dims    = N_EXTREMES,
                       .res       = &res};
        check_job(&job);
      }
    }
  }
}
