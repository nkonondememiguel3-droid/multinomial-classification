#include "libcsv/csv.h"
#include "vmbla.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_SIZE (64 * 1024)
#define NUM_COLS 4 /* filename,cat,dog,wild */

typedef struct
{
  const char *filename; /* points into the strings arena */
  uint8_t cat, dog, wild;
} sample_t;

typedef struct
{
  arena_t *strings;
  arena_t *samples;
  size_t row;      /* 0 = header */
  size_t col;      /* column within the current row */
  size_t nSamples; /* data rows stored */
  sample_t cur;    /* row being assembled */
  bool failed;     /* set by callbacks; they can't abort the parser */
} ctx_t;

static void on_field (void *field, size_t len, void *out);
static void on_row (int c, void *out);
static int is_space (unsigned char c);

int
main (void)
{
  int status = EXIT_FAILURE;
  struct csv_parser csvPsr;
  bool csvReady = false, stringsReady = false, samplesReady = false;
  FILE *fp = NULL;
  arena_t strings = { 0 }, samples = { 0 };
  ctx_t ctx = { 0 };
  static char chunk[CHUNK_SIZE];
  size_t n;

  if (csv_init (&csvPsr, CSV_STRICT | CSV_STRICT_FINI | CSV_APPEND_NULL) != CSV_SUCCESS)
    {
      fprintf (stderr, "failed to initialize a csv parser.\n");
      goto cleanup;
    }
  csvReady = true;
  csv_set_delim (&csvPsr, CSV_COMMA);
  csv_set_space_func (&csvPsr, is_space);

  if (!arena_init (&strings, (size_t)4 << 30))
    {
      fprintf (stderr, "failed to initialize the strings arena.\n");
      goto cleanup;
    }
  stringsReady = true;

  if (!arena_init (&samples, (size_t)4 << 30))
    {
      fprintf (stderr, "failed to initialize the samples arena.\n");
      goto cleanup;
    }
  samplesReady = true;

  ctx.strings = &strings;
  ctx.samples = &samples;

#if defined(_WIN32)
  fopen_s (&fp, "../dataset/train/_classes.csv", "rb");
#else
  fp = fopen ("dataset/train/_classes.csv", "rb");
#endif
  if (!fp)
    {
      perror ("fopen");
      goto cleanup;
    }

  while ((n = fread (chunk, 1, CHUNK_SIZE, fp)) > 0)
    {
      if (csv_parse (&csvPsr, chunk, n, on_field, on_row, &ctx) != n || ctx.failed)
        {
          fprintf (stderr, "parse error near data row %zu: %s\n", ctx.row,
                   ctx.failed ? "bad or unexpected field" : csv_strerror (csv_error (&csvPsr)));
          goto cleanup;
        }
    }
  if (ferror (fp))
    {
      perror ("fread");
      goto cleanup;
    }
  if (csv_fini (&csvPsr, on_field, on_row, &ctx) != 0 || ctx.failed)
    {
      fprintf (stderr, "parse error at end of file.\n");
      goto cleanup;
    }

  /* The samples arena IS the array. */
  const sample_t *rows = (const sample_t *)samples.base;
  uint64_t cats = 0, dogs = 0, wilds = 0;
  for (size_t i = 0; i < ctx.nSamples; i++)
    {
      cats += rows[i].cat;
      dogs += rows[i].dog;
      wilds += rows[i].wild;
    }

  printf ("%zu samples: %" PRIu64 " cat, %" PRIu64 " dog, %" PRIu64 " wild\n", ctx.nSamples, cats,
          dogs, wilds);
  for (size_t i = 0; i < ctx.nSamples && i < 5; i++)
    printf ("  [%zu] %s  cat=%u dog=%u wild=%u\n", i, rows[i].filename, rows[i].cat, rows[i].dog,
            rows[i].wild);

  printf ("strings: used=%zu committed=%zu | samples: used=%zu committed=%zu\n", strings.used,
          strings.committed, samples.used, samples.committed);

  status = EXIT_SUCCESS;

cleanup:
  if (fp)
    fclose (fp);
  if (samplesReady)
    arena_destroy (&samples); /* frees every sample and string in 2 calls */
  if (stringsReady)
    arena_destroy (&strings);
  if (csvReady)
    csv_free (&csvPsr);
  return status;
}

static bool
parse_flag (const char *s, uint8_t *dst)
{
  char *end;
  unsigned long v = strtoul (s, &end, 10);
  if (end == s || *end != '\0' || v > 1)
    return false;
  *dst = (uint8_t)v;
  return true;
}

/* Called once per field. With CSV_APPEND_NULL, `field` is NUL-terminated
   and `len` excludes the terminator. */
static void
on_field (void *field, size_t len, void *out)
{
  ctx_t *ctx = out;
  const char *s = field;

  if (ctx->failed)
    return;

  if (ctx->row > 0) /* row 0 is the header: skip it */
    {
      switch (ctx->col)
        {
        case 0:
          {
            char *copy = arena_allocate (ctx->strings, len + 1, 1);
            if (!copy)
              {
                ctx->failed = true;
                return;
              }
            memcpy (copy, s, len + 1);
            ctx->cur.filename = copy;
            break;
          }
        case 1:
          ctx->failed = !parse_flag (s, &ctx->cur.cat);
          break;
        case 2:
          ctx->failed = !parse_flag (s, &ctx->cur.dog);
          break;
        case 3:
          ctx->failed = !parse_flag (s, &ctx->cur.wild);
          break;
        default:
          ctx->failed = true; /* too many columns */
        }
    }
  ctx->col++;
}

/* Called at the end of every row. */
static void
on_row (int c, void *out)
{
  (void)c;
  ctx_t *ctx = out;

  if (ctx->failed || ctx->col == 0) /* error, or blank line */
    return;

  if (ctx->row > 0)
    {
      sample_t *slot = ARENA_PUSH (ctx->samples, sample_t);
      if (!slot || ctx->col != NUM_COLS)
        {
          ctx->failed = true;
          return;
        }
      *slot = ctx->cur;
      ctx->nSamples++;
    }

  memset (&ctx->cur, 0, sizeof ctx->cur);
  ctx->row++;
  ctx->col = 0;
}

static int
is_space (unsigned char c)
{
  return c == CSV_SPACE || c == CSV_TAB;
}
