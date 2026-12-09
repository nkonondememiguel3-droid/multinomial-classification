// model.c
#include "model.h"
#include <stdio.h>
#include <string.h>

#define MODEL_MAGIC "VMBLAMDL" /* 8 bytes, no terminator stored */
#define MODEL_VERSION 1u

static FILE *
open_file (const char *path, const char *mode)
{
  FILE *fp = NULL;
#if defined(_WIN32)
  fopen_s (&fp, path, mode);
#else
  fp = fopen (path, mode);
#endif
  return fp;
}

bool
model_save (const char *path, uint32_t k, uint32_t w, uint32_t h, uint32_t c, const float *theta,
            const float *mean)
{
  FILE *fp = open_file (path, "wb");
  if (!fp)
    {
      perror ("fopen");
      return false;
    }

  const size_t d = (size_t)w * h * c;
  const uint32_t hdr[5] = { MODEL_VERSION, k, w, h, c };

  bool ok = fwrite (MODEL_MAGIC, 1, 8, fp) == 8 && fwrite (hdr, sizeof hdr[0], 5, fp) == 5
            && fwrite (theta, sizeof (float), (size_t)k * d, fp) == (size_t)k * d
            && fwrite (mean, sizeof (float), d, fp) == d;
  if (fclose (fp) != 0) /* fclose can fail on the final flush */
    ok = false;
  if (!ok)
    fprintf (stderr, "failed to write %s\n", path);
  return ok;
}

bool
model_load (const char *path, arena_t *arena, model_t *m)
{
  memset (m, 0, sizeof *m);

  FILE *fp = open_file (path, "rb");
  if (!fp)
    {
      perror ("fopen");
      return false;
    }

  char magic[8];
  uint32_t hdr[5];
  if (fread (magic, 1, 8, fp) != 8 || memcmp (magic, MODEL_MAGIC, 8) != 0
      || fread (hdr, sizeof hdr[0], 5, fp) != 5)
    {
      fprintf (stderr, "%s is not a model file.\n", path);
      fclose (fp);
      return false;
    }
  if (hdr[0] != MODEL_VERSION)
    {
      fprintf (stderr, "unsupported model version %u.\n", hdr[0]);
      fclose (fp);
      return false;
    }

  const uint32_t k = hdr[1], w = hdr[2], h = hdr[3], c = hdr[4];
  if (k < 1 || k > 1024 || w < 1 || w > 4096 || h < 1 || h > 4096 || c < 1 || c > 4)
    {
      fprintf (stderr, "corrupt model header.\n");
      fclose (fp);
      return false;
    }

  const size_t d = (size_t)w * h * c;
  float *theta = ARENA_PUSH_N (arena, float, (size_t)k *d);
  float *mean = ARENA_PUSH_N (arena, float, d);
  if (!theta || !mean)
    {
      fprintf (stderr, "arena out of memory.\n");
      fclose (fp);
      return false;
    }

  /* fread straight into arena memory: no temporary buffer, no copy */
  if (fread (theta, sizeof (float), (size_t)k * d, fp) != (size_t)k * d
      || fread (mean, sizeof (float), d, fp) != d)
    {
      fprintf (stderr, "model file is truncated.\n");
      fclose (fp);
      return false;
    }
  fclose (fp);

  m->k = k;
  m->w = w;
  m->h = h;
  m->c = c;
  m->theta = theta;
  m->mean = mean;
  return true;
}
