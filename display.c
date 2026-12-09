// display.c
#include "display.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "stb/stb_image.h" /* declarations only; the implementation lives in loader.c */
#include "stb/stb_image_resize2.h"

#if defined(_WIN32)
#include <Windows.h>
static void
enable_ansi (void)
{
  SetConsoleOutputCP (CP_UTF8);
  HANDLE h = GetStdHandle (STD_OUTPUT_HANDLE);
  DWORD mode = 0;
  if (h != INVALID_HANDLE_VALUE && GetConsoleMode (h, &mode))
    SetConsoleMode (h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}
#else
static void
enable_ansi (void)
{
}
#endif

#define MAX_PER_ROW 8
#define NO_COLOR 0xFF000000u /* impossible 24-bit value: forces the first escape */

static const char HALF_BLOCK[] = "\xE2\x96\x80"; /* U+2580 upper half block */

typedef struct
{
  uint8_t *px; /* RGB, w * h * 3 bytes (heap, freed after printing) */
  int w, h;    /* h is always even */
} scaled_t;

static bool
scale_to_cols (const uint8_t *src, int sw, int sh, int cols, scaled_t *out)
{
  int w = cols;
  int h = (int)((long long)sh * cols / sw);
  if (h < 2)
    h = 2;
  h &= ~1; /* two pixel rows per terminal line */

  out->px = malloc ((size_t)w * (size_t)h * 3);
  if (!out->px)
    return false;

  /* sRGB-aware resize; Catmull-Rom when enlarging, Mitchell when shrinking */
  if (!stbir_resize_uint8_srgb (src, sw, sh, 0, out->px, w, h, 0, STBIR_RGB))
    {
      free (out->px);
      out->px = NULL;
      return false;
    }
  out->w = w;
  out->h = h;
  return true;
}

/* One terminal line = pixel rows y (foreground) and y+1 (background). */
static void
print_line (const scaled_t *im, int y)
{
  uint32_t lastFg = NO_COLOR, lastBg = NO_COLOR;
  for (int x = 0; x < im->w; x++)
    {
      const uint8_t *t = im->px + ((size_t)y * im->w + x) * 3;
      const uint8_t *b = im->px + ((size_t)(y + 1) * im->w + x) * 3;
      uint32_t fg = (uint32_t)t[0] << 16 | (uint32_t)t[1] << 8 | t[2];
      uint32_t bg = (uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2];

      if (fg != lastFg) /* only emit a color code when the color changes */
        {
          printf ("\x1b[38;2;%u;%u;%um", t[0], t[1], t[2]);
          lastFg = fg;
        }
      if (bg != lastBg)
        {
          printf ("\x1b[48;2;%u;%u;%um", b[0], b[1], b[2]);
          lastBg = bg;
        }
      fputs (HALF_BLOCK, stdout);
    }
  fputs ("\x1b[0m", stdout);
}

static const char *
class_name (const sample_t *s)
{
  return s->cat ? "cat" : s->dog ? "dog" : s->wild ? "wild" : "?";
}

void
display_images (const dataset_t *ds, size_t count, int perRow, int cols)
{
  if (count > ds->nSamples)
    count = ds->nSamples;
  if (perRow < 1)
    perRow = 1;
  if (perRow > MAX_PER_ROW)
    perRow = MAX_PER_ROW;
  if (cols < 8)
    cols = 8;

  enable_ansi ();

  const sample_t *rows = dataset_rows (ds);
  const image_t *imgs = (const image_t *)ds->images.base;
  scaled_t cell[MAX_PER_ROW];

  for (size_t first = 0; first < count; first += (size_t)perRow)
    {
      size_t last = first + (size_t)perRow;
      if (last > count)
        last = count;
      int k, n = (int)(last - first), maxH = 0;

      for (k = 0; k < n; k++)
        {
          const image_t *im = &imgs[first + (size_t)k];
          if (!scale_to_cols (im->imgPixel, im->width, im->height, cols, &cell[k]))
            {
              fprintf (stderr, "scaling failed for image %zu\n", first + (size_t)k);
              while (k-- > 0)
                free (cell[k].px);
              return;
            }
          if (cell[k].h > maxH)
            maxH = cell[k].h;

          char label[32];
          snprintf (label, sizeof label, "[%zu] %s", first + (size_t)k,
                    class_name (&rows[first + (size_t)k]));
          printf ("%-*s  ", cols, label);
        }
      putchar ('\n');

      for (int y = 0; y < maxH; y += 2)
        {
          for (k = 0; k < n; k++)
            {
              if (y < cell[k].h)
                print_line (&cell[k], y);
              else
                printf ("%*s", cols, "");
              fputs ("  ", stdout);
            }
          putchar ('\n');
        }
      putchar ('\n');

      for (k = 0; k < n; k++)
        free (cell[k].px);
    }
  fflush (stdout);
}

bool
display_file (const char *path, int cols)
{
  int w, h;
  uint8_t *src = stbi_load (path, &w, &h, NULL, 3);
  if (!src)
    {
      fprintf (stderr, "cannot load %s: %s\n", path, stbi_failure_reason ());
      return false;
    }

  scaled_t im;
  bool ok = scale_to_cols (src, w, h, cols < 8 ? 8 : cols, &im);
  stbi_image_free (src);
  if (!ok)
    return false;

  enable_ansi ();
  printf ("%s (%dx%d source)\n", path, w, h);
  for (int y = 0; y < im.h; y += 2)
    {
      print_line (&im, y);
      putchar ('\n');
    }
  fflush (stdout);
  free (im.px);
  return true;
}
