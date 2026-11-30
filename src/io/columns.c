#include <inttypes.h>
#include <stdio.h>

#include "io/io.h"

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

const JobColumn job_columns[] = {
    {"run",         write_run        },
    {"replicate",   write_replicate  },
    {"seed",        write_seed       },
    {"fitness",     write_fitness    },
    {"iterations",  write_iterations },
    {"evaluations", write_evaluations},
    {"stop",        write_stop       },
    {"position",    write_position   },
    {NULL,          NULL             },
};
