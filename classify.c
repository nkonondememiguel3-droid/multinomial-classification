// classify.c
#include "display.h"
#include "model.h"
#include "vmbla.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "stb/stb_image.h"
#include "stb/stb_image_resize2.h"

int
main (int argc, char **argv)
{
  if (argc < 3)
    {
      fprintf (stderr, "usage: %s <model.bin> <image>\n", argv[0]);
      return EXIT_FAILURE;
    }

  int status = EXIT_FAILURE;
  arena_t arena = { 0 };
  uint8_t *src = NULL;

  if (!arena_init (&arena, (size_t)256 << 20))
    {
      fprintf (stderr, "failed to initialize the arena.\n");
      return EXIT_FAILURE;
    }

  model_t model;
  if (!model_load (argv[1], &arena, &model))
    goto cleanup;

  const size_t d = (size_t)model.w * model.h * model.c;

  int sw, sh;
  src = stbi_load (argv[2], &sw, &sh, NULL, (int)model.c);
  if (!src)
    {
      fprintf (stderr, "cannot load %s: %s\n", argv[2], stbi_failure_reason ());
      goto cleanup;
    }

  uint8_t *small = ARENA_PUSH_N (&arena, uint8_t, d);
  float *x = ARENA_PUSH_N (&arena, float, d);
  if (!small || !x)
    {
      fprintf (stderr, "arena out of memory.\n");
      goto cleanup;
    }

  /* identical to training: sRGB resize, divide by 255, subtract the training mean */
  if (!stbir_resize_uint8_srgb (src, sw, sh, 0, small, (int)model.w, (int)model.h, 0, STBIR_RGB))
    {
      fprintf (stderr, "resize failed.\n");
      goto cleanup;
    }
  for (size_t p = 0; p < d; p++)
    x[p] = small[p] * (1.0f / 255.0f) - model.mean[p];

  /* forward pass with the stable softmax from your notes */
  float t[1024], prob[1024], mx;
  int best = 0;
  for (uint32_t j = 0; j < model.k; j++)
    {
      const float *tj = model.theta + (size_t)j * d;
      float dot = 0.0f;
      for (size_t p = 0; p < d; p++)
        dot += tj[p] * x[p];
      t[j] = dot;
    }
  mx = t[0];
  for (uint32_t j = 1; j < model.k; j++)
    if (t[j] > mx)
      {
        mx = t[j];
        best = (int)j;
      }
  float sum = 0.0f;
  for (uint32_t j = 0; j < model.k; j++)
    {
      prob[j] = expf (t[j] - mx);
      sum += prob[j];
    }

  display_file (argv[2], 64);

  static const char *names[3] = { "cat", "dog", "wild" };
  printf ("\n");
  for (uint32_t j = 0; j < model.k; j++)
    {
      prob[j] /= sum;
      char label[16];
      snprintf (label, sizeof label, "class %u", j);
      printf ("%c %-6s %5.1f%%  ", (int)j == best ? '>' : ' ', model.k == 3 ? names[j] : label,
              100.0 * prob[j]);
      for (int b = 0; b < (int)(prob[j] * 40.0f + 0.5f); b++)
        putchar ('#');
      putchar ('\n');
    }

  status = EXIT_SUCCESS;

cleanup:
  if (src)
    stbi_image_free (src);
  arena_destroy (&arena);
  return status;
}
