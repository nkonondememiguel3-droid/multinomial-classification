// display.h
#ifndef DISPLAY_H
#define DISPLAY_H

#include "loader.h"
#include <stdbool.h>
#include <stddef.h>

/* Show the first `count` cached images, up to 8 side by side, each `cols`
   terminal columns wide (height follows the aspect ratio, 2 pixel rows per line). */
void display_images (const dataset_t *ds, size_t count, int perRow, int cols);

/* Decode an image file at full resolution and show it `cols` columns wide. */
bool display_file (const char *path, int cols);

#endif // DISPLAY_H
