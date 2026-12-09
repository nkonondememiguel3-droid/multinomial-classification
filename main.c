#include "vmbla.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "loader.h"

int
main (void)
{
  dataset_t dataset;
  if (!dataset_load (&dataset, "../dataset/train/_classes.csv"))
    {
      fprintf (stderr, "failed to load the dataset.\n");
      return EXIT_FAILURE;
    }

  /* The samples arena IS the array. */
  const sample_t *rows = dataset_rows (&dataset);
  uint64_t cats = 0, dogs = 0, wilds = 0;
  for (size_t i = 0; i < dataset.nSamples; i++)
    {
      cats += rows[i].cat;
      dogs += rows[i].dog;
      wilds += rows[i].wild;
    }

  printf ("%zu samples: %" PRIu64 " cat, %" PRIu64 " dog, %" PRIu64 " wild\n", dataset.nSamples,
          cats, dogs, wilds);
  for (size_t i = 0; i < dataset.nSamples && i < 5; i++)
    printf ("  [%zu] %s  cat=%u dog=%u wild=%u\n", i, rows[i].filename, rows[i].cat, rows[i].dog,
            rows[i].wild);

  return EXIT_SUCCESS;
}
