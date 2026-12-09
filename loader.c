#include "loader.h"
#include "libcsv/csv.h"
#include "stb/stb_image.h"
#include "stb/stb_image_resize2.h"
#include "vmbla.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_COLS 4 /* filename,cat,dog,wild */
#define CHUNK_SIZE (64 * 1024)

typedef struct
{
  arena_t *strings;
  arena_t *samples;
  arena_t *images;
  arena_t *pixels;
  size_t row, col, nSamples;
  sample_t cur;
  bool failed;
  char dir[512];
} ctx_t;

static void on_field (void *field, size_t len, void *out);
static void on_row (int c, void *out);
static int is_space (unsigned char c);
static void load_image (ctx_t *ctx, const char *filename);

bool
dataset_load (dataset_t *dataset, const char *filename)
{
  static char chunk[CHUNK_SIZE];
  struct csv_parser csvPsr;
  bool csvReady = false, ok = false;
  FILE *fp = NULL;
  ctx_t ctx = { 0 };
  size_t n;

  memset (dataset, 0, sizeof (*dataset));

#if defined(_WIN32)
  fopen_s (&fp, filename, "rb");
#else
  fp = fopen (filename, "rb");
#endif
  if (!fp)
    {
      perror ("fopen");
      goto cleanup;
    }

  if (csv_init (&csvPsr, CSV_STRICT | CSV_STRICT_FINI | CSV_APPEND_NULL) != CSV_SUCCESS)
    {
      fprintf (stderr, "failed to initialize a csv parser.\n");
      goto cleanup;
    }
  csvReady = true;
  csv_set_space_func (&csvPsr, is_space);

  if (!arena_init (&dataset->strings, (size_t)4 << 30)
      || !arena_init (&dataset->samples, (size_t)4 << 30)
      || !arena_init (&dataset->images, (size_t)4 << 30)
      || !arena_init (&dataset->pixels, (size_t)4 << 30))
    {
      fprintf (stderr, "failed to initialize the strings arena.\n");
      goto cleanup;
    }
  ctx.strings = &dataset->strings;
  ctx.samples = &dataset->samples;
  ctx.images = &dataset->images;
  ctx.pixels = &dataset->pixels;

  const char *s1 = strrchr (filename, '/');
  const char *s2 = strrchr (filename, '\\');
  const char *sep = s1;
  if (s2 && (!sep || s2 > sep))
    sep = s2;
  size_t dl = sep ? (size_t)(sep - filename) + 1 : 0;
  if (dl >= sizeof ctx.dir)
    {
      fprintf (stderr, "dataset path too long.\n");
      goto cleanup;
    }
  memcpy (ctx.dir, filename, dl);
  ctx.dir[dl] = '\0';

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

  dataset->nSamples = ctx.nSamples;
  ok = true;

cleanup:
  if (fp)
    fclose (fp);
  if (csvReady)
    csv_free (&csvPsr);
  if (!ok) // ok = false
    dataset_destroy (dataset);

  return ok;
}

static bool
parse_flag (const char *s, uint8_t *dst)
{
  char *end;
  unsigned long v = strtoul (s, &end, 10);
  if (end == s || *end != '\0'
      || v > 1) // if there is no string(end = s); if after parsing the number there is another
                // string(*end != '\0'); or if the result of the conversion is different from the 1,
                // which is the only value accepted(v > 1).
    return false;
  *dst = (uint8_t)v;
  return true;
}

void
dataset_destroy (dataset_t *ds)
{
  arena_destroy (&ds->samples);
  arena_destroy (&ds->strings);
  arena_destroy (&ds->images);
  arena_destroy (&ds->pixels);
  ds->nSamples = 0;
}

/* Called once per field. With CSV_APPEND_NULL, `field` is NUL-terminated
   and `len` excludes the terminator. */
static void
on_field (void *field, size_t len, void *out)
{
  ctx_t *fieldCtx = out;
  const char *s = field;

  if (fieldCtx->failed)
    return;

  if (fieldCtx->row > 0) /* row 0 is the header: skip it */
    {
      switch (fieldCtx->col)
        {
        case 0: // filename
          {
            char *copy = arena_allocate (fieldCtx->strings, len + 1, 1);
            if (!copy)
              {
                fieldCtx->failed = true;
                return;
              }
            memcpy (copy, s, len + 1); // copy the filename into copy.
            fieldCtx->cur.filename = copy;
            break;
          }
        case 1:
          fieldCtx->failed = !parse_flag (s, &fieldCtx->cur.cat);
          break;
        case 2:
          fieldCtx->failed = !parse_flag (s, &fieldCtx->cur.dog);
          break;
        case 3:
          fieldCtx->failed = !parse_flag (s, &fieldCtx->cur.wild);
          break;
        default:
          fieldCtx->failed = true; /* too many columns */
        }
    }
  fieldCtx->col++;
}

/* Called at the end of every row. */
static void
on_row (int c, void *out)
{
  (void)c;
  ctx_t *rowCtx = out;

  if (rowCtx->failed || rowCtx->col == 0) /* error, or blank line */
    return;

  if (rowCtx->row > 0)
    {
      sample_t *slot = ARENA_PUSH (rowCtx->samples, sample_t);
      if (!slot || rowCtx->col != NUM_COLS)
        {
          rowCtx->failed = true;
          return;
        }
      *slot = rowCtx->cur;

      // load images.
      load_image (rowCtx, slot->filename);
      if (rowCtx->failed)
        return;

      rowCtx->nSamples++;
    }

  memset (&rowCtx->cur, 0, sizeof rowCtx->cur);
  rowCtx->row++;
  rowCtx->col = 0;
}

static void
load_image (ctx_t *ctx, const char *filename)
{
  char path[1024];
  int len = snprintf (path, sizeof path, "%s%s", ctx->dir, filename);
  if (len < 0 || (size_t)len >= sizeof path)
    {
      fprintf (stderr, "image path too long: %s\n", filename);
      ctx->failed = true;
      return;
    }
#ifdef NDEBUG
  printf ("loading ... %s ...\n", path);
#endif

  int w, h;
  uint8_t *src = stbi_load (path, &w, &h, NULL, IMG_C);
  if (!src)
    {
      fprintf (stderr, "failed to load %s: %s\n", path, stbi_failure_reason ());
      ctx->failed = true;
      return;
    }

  const size_t bytes = (size_t)IMG_W * IMG_H * IMG_C;
  uint8_t *dst = arena_allocate (ctx->pixels, bytes, 64);
  image_t *img = ARENA_PUSH (ctx->images, image_t);
  if (!dst || !img)
    {
      stbi_image_free (src);
      ctx->failed = true;
      return;
    }

  /* non-NULL output: stb writes into our arena slot and returns it (NULL on failure) */
  uint8_t *res = stbir_resize_uint8_srgb (src, w, h, 0, dst, IMG_W, IMG_H, 0, STBIR_RGB);
  stbi_image_free (src); /* the only heap buffer, alive for one image at a time */
  if (!res)
    {
      fprintf (stderr, "resize failed for %s\n", path);
      ctx->failed = true;
      return;
    }

  img->width = IMG_W;
  img->height = IMG_H;
  img->imgPixel = dst;
}

static int
is_space (unsigned char c)
{
  return c == CSV_SPACE || c == CSV_TAB;
}
