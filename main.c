#include "vmbla.h"
#include <stdio.h>
#include <stdlib.h>

#include "display.h"
#include "loader.h"

int
main (void)
{
  setvbuf (stdout, NULL, _IOFBF, 1 << 16);

  dataset_t dataset;
  if (!dataset_load (&dataset, "../dataset/train/_classes.csv"))
    {
      fprintf (stderr, "failed to load the dataset.\n");
      return EXIT_FAILURE;
    }

  printf ("pixels arena: used=%zu MB, committed=%zu MB\n", dataset.pixels.used >> 20,
          dataset.pixels.committed >> 20);

  // display_images (&dataset, 10, 1, 120);
  char path[1024];
  snprintf (path, sizeof path, "../dataset/train/%s", dataset_rows (&dataset)[900].filename);
  display_file (path, 130);

  dataset_destroy (&dataset);
  return EXIT_SUCCESS;
}
