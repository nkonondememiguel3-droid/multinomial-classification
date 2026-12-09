#ifndef loader_h
#define loader_h

#include "vmbla.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  const char *filename; /* points into the strings arena */
  uint8_t *imgPixel;
  uint8_t cat, dog, wild;
} sample_t;

typedef struct
{
  arena_t strings; // responsible for holding strings in memory.
  arena_t samples; // responsible for holding the samples in memory. an array of samples.
  size_t nSamples;
} dataset_t;

extern bool dataset_load (dataset_t *dataset, const char *filename);
extern void dataset_destroy (dataset_t *dataset);

/* return the array of samples stored in memory. */
static inline const sample_t *
dataset_rows (const dataset_t *dataset)
{
  return (const sample_t *)dataset->samples.base;
}

#endif // loader_h
