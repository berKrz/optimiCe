#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "io/io.h"

// The results file: opened by output_open after loading, closed by output_close. Rows are written
// by whichever thread holds the batch's print lock, in job order, so one writer at a time and the
// same file for any thread count. NULL when --output is off
static FILE* out;
static char* out_path;

static noreturn void die_errno(const char* what, const char* path) {
  die("%s '%s': %s", what, path, strerror(errno));
}

// --- Paths ---

static int is_dir(const char* path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// mkdir -p for every directory in `path` up to its last '/', so a file's parents, or a directory
// given with a trailing slash, exist afterwards. Components that already exist are fine
static void make_parents(const char* path) {
  char* p = xmalloc(strlen(path) + 1);
  strcpy(p, path);
  for (char* s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
    *s = '\0';
    if (mkdir(p, 0777) != 0 && errno != EEXIST) die_errno("cannot create directory", p);
    *s = '/';
  }
  free(p);
}

// The config file's name without its directory and a trailing ".toml"
UNITTEST char* config_stem(const char* config_path);
UNITTEST char* config_stem(const char* config_path) {
  const char* base = strrchr(config_path, '/');
  base             = base ? base + 1 : config_path;
  size_t n         = strlen(base);
  if (n > 5 && strcmp(base + n - 5, ".toml") == 0) n -= 5;
  char* stem = xmalloc(n + 1);
  memcpy(stem, base, n);
  stem[n] = '\0';
  return stem;
}

// Creates `<dir><stem>-<YYYYMMDD-HHMMSS>.csv` exclusively ("wx"), so it never replaces anything:
// if the name exists (same config, same second), tries -2, -3, ... up to -99
// `dir` is "" for the current directory, or ends in '/'
UNITTEST FILE* open_generated(const char* dir, const char* config_path, const struct tm* now);
UNITTEST FILE* open_generated(const char* dir, const char* config_path, const struct tm* now) {
  char* stem = config_stem(config_path);
  char  stamp[32];
  strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", now);

  size_t cap = strlen(dir) + strlen(stem) + strlen(stamp) + 16;
  free(out_path);  // a name from an earlier call
  out_path = xmalloc(cap);
  FILE* f  = NULL;
  for (int k = 1; k <= 99 && !f; k++) {
    if (k == 1) snprintf(out_path, cap, "%s%s-%s.csv", dir, stem, stamp);
    else snprintf(out_path, cap, "%s%s-%s-%d.csv", dir, stem, stamp, k);
    f = fopen(out_path, "wx");
    if (!f && errno != EEXIST) die_errno("cannot create", out_path);
  }
  if (!f) die("cannot create '%s': names up to -99 are already taken", out_path);
  free(stem);
  return f;
}

// --- Open / close ---

void output_open(const BatchInfo* info, const char* arg) {
  if (arg && !*arg) die_with_hint("--output was given an empty path");

  // A trailing slash means a directory, created if needed; a path that's already a directory
  // means the same without the slash; anything else is a file, overwritten if it exists
  if (!arg) {
    out = open_generated("", info->config_path, &info->started);
  } else if (arg[strlen(arg) - 1] == '/' || is_dir(arg)) {
    size_t n   = strlen(arg);
    char*  dir = xmalloc(n + 2);
    snprintf(dir, n + 2, "%s%s", arg, arg[n - 1] == '/' ? "" : "/");
    make_parents(dir);
    out = open_generated(dir, info->config_path, &info->started);
    free(dir);
  } else {
    make_parents(arg);
    out_path = xmalloc(strlen(arg) + 1);
    strcpy(out_path, arg);
    out = fopen(out_path, "w");
    if (!out) die_errno("cannot write", out_path);
  }
  fprintf(stderr, "Output: %s\n", out_path);

  for (int i = 0; batch_fields[i].name; i++) {
    fprintf(out, "# %s: ", batch_fields[i].name);
    batch_fields[i].write(out, info);
    fputc('\n', out);
  }
  for (int c = 0; job_columns[c].name; c++) fprintf(out, "%s%s", c ? "," : "", job_columns[c].name);
  fputc('\n', out);
  output_flush();
}

// One row per job, a value per column; no value needs quoting (see JobColumn)
// Flushed per row, so a batch that dies or is killed leaves every finished row on disk
void output_row(const JobView* job) {
  if (!out) return;
  for (int c = 0; job_columns[c].name; c++) {
    if (c) fputc(',', out);
    job_columns[c].write(out, job);
  }
  fputc('\n', out);
  output_flush();
}

void output_flush(void) {
  if (!out) return;
  if (fflush(out) != 0 || ferror(out)) die_errno("cannot write", out_path);
}

void output_close(void) {
  if (!out) return;
  output_flush();
  if (fclose(out) != 0) die_errno("cannot write", out_path);
  out = NULL;
  free(out_path);
  out_path = NULL;
}
