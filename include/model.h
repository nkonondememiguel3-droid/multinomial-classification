// model.h
#ifndef MODEL_H
#define MODEL_H

#include "vmbla.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  uint32_t k, w, h, c; /* classes, image width, height, channels */
  float *theta;        /* k * (w*h*c) weights, points into the arena */
  float *mean;         /* w*h*c training mean, points into the arena */
} model_t;

bool model_save (const char *path, uint32_t k, uint32_t w, uint32_t h, uint32_t c,
                 const float *theta, const float *mean);
bool model_load (const char *path, arena_t *arena, model_t *m);

#endif // MODEL_H
