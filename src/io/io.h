#pragma once

#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "core/core.h"

// --- Command line (args.c) ---

// What the command line asked main to do
typedef struct {
  const char* config_path;  // -f
  int         dump_config;  // -d
  int         output;       // -o was given
  const char* output_path;  // its argument; NULL when -o came bare: a name is generated
} Args;

// Parses the command line and nothing more: it loads no config and opens no file
// --interactive goes to g_opts, the rest is returned
// Answers --help and --list itself and exits; dies on an invalid command line
Args parse_args(int argc, char** argv);

// --- Config file (load.c) ---

// Parses, merges and validates every [[run]]; the TOML tree is freed on return
Batch load_batch(const char* filename);

// --- Results ---

// One finished job, as every results writer sees it: built once by the batch runner and handed to
// the terminal and the results file alike
typedef struct {
  const char*      label;      // the run's label, e.g. pso-1
  int              replicate;  // from 0
  uint32_t         seed;       // the seed the job ran with
  int              n_dims;     // length of res->pos
  const RunResult* res;
} JobView;

// --- Result columns (columns.c) ---

// One value of a finished job: the results file and the terminal table write every column, in
// table order
// `write` prints the value and returns the number of characters it printed. A value never contains
// ',', '"' or a newline, so the results file needs no quoting: tests/unit/test-columns.c enforces
// it for every column and every name the values come from
// `width` is the most characters the column's values can take in `batch`, so every row of the
// terminal table aligns
typedef struct {
  const char* name;  // the results file's header; capitalized, the terminal table's title
  int (*write)(FILE* f, const JobView* job);
  int (*width)(const Batch* batch);
  const EnumEntry* values;  // the names its values come from, NULL for free values: for the docs
  const char*      desc;    // for the docs
} JobColumn;

extern const JobColumn job_columns[];  // ends with {NULL}

// --- Batch fields (info.c) ---

// What every output says about the batch as a whole, gathered once before it runs
typedef struct {
  const Batch* batch;
  const char*  config_path;  // as given on the command line
  uint32_t     cksum;        // the config file's POSIX cksum...
  uint64_t     size;         // ...and its length in bytes, the two numbers `cksum FILE` prints
  struct tm    started;      // local time: the date in every output and in generated file names
} BatchInfo;

// Reads the config file for its cksum and takes the time; dies when the file can't be read
BatchInfo batch_info(const Batch* batch, const char* config_path);

// One fact about the batch: the results file writes every field as a `# name: value` line, the
// terminal as a list. `write` prints the value and returns the number of characters it printed;
// a value never contains a newline
typedef struct {
  const char* name;  // capitalized, the terminal's title
  int (*write)(FILE* f, const BatchInfo* info);
  const char* desc;  // for the docs
} BatchField;

extern const BatchField batch_fields[];  // ends with {NULL}

// --- Results file (output.c) ---

// output_open picks the path from `arg`:
//   NULL:                                      a generated name in the current directory
//   a trailing slash or an existing directory: a generated name inside it
//   anything else:                             that file
// It creates missing directories, prints the path to stderr and writes the header: the batch
// fields, then the column names
// output_row writes one job's row. Every write is checked: a failure dies naming the file
// Without output_open, the other three do nothing
void output_open(const BatchInfo* info, const char* arg);
void output_row(const JobView* job);
void output_flush(void);
void output_close(void);

// --- Terminal (report.c) ---

// Writes the shortest %g form of x, from 6 to 17 significant digits, that reads back as exactly x
// For final results, so a printed value identifies the double. Starting at 6 matches plain %g
// whenever that was already exact
// At most FMT_EXACT_WIDTH characters, e.g. -1.2345678901234567e-308
#define FMT_EXACT_LEN   32
#define FMT_EXACT_WIDTH 24
void fmt_exact(char* buf, double x);

// The result block of a single job: every column, one per line under its title
void print_result(const JobView* job);

// The batch fields, one per line under their titles, then a blank line
void print_batch_info(const BatchInfo* info);

// The thread count goes to stderr: it depends on the machine, and stdout shouldn't
void print_threads(int n_threads);

// A batch's job lines, as a table with a row per job and a column per job_columns entry
// In a terminal, whose size is read once by job_table_begin: when the widest row the batch can
// produce doesn't fit, every row is followed by a blank line; when the header has scrolled off the
// screen by job_table_end, it's printed again as a footer. Elsewhere, the header alone
typedef struct {
  int* widths;  // per column: the widest of its title and its values; the last is never padded
  int  cols;    // terminal size, both 0 when stdout isn't a terminal
  int  rows;
  int  spaced;  // a blank line after the header and every row
  long lines;   // screen lines taken since the header, the header's own included
} JobTable;

JobTable job_table_begin(const Batch* batch);  // prints the header
void     print_job_line(JobTable* t, const JobView* job);
void     job_table_end(JobTable* t);  // prints the footer when it's needed
