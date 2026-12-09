#include "loader.h"
#include "model.h"
#include "vmbla.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define K 3
#define D ((size_t)IMG_W * IMG_H * IMG_C)
#define EPOCHS 400
#define ALPHA 0.01f

static uint64_t rng_state = 88172645463325252ULL; /* xorshift64 */
static uint64_t
rng_next (void)
{
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return rng_state;
}

static double /* uniform in (0,1) */
rng_uniform (void)
{
  return (double)((rng_next () >> 11) + 1) / 9007199254740993.0;
}

static double /* standard normal, Box-Muller */
rng_gauss (void)
{
  const double two_pi = 6.283185307179586;
  return sqrt (-2.0 * log (rng_uniform ())) * cos (two_pi * rng_uniform ());
}

static int
label_of (const sample_t *sample)
{
  return sample->cat ? 0 : sample->dog ? 1 : 2;
}

static void
evaluate (const char *name, const dataset_t *ds, const float *theta, const float *mean, float *x,
          size_t conf[K][K]) /* conf may be NULL */
{
  const image_t *imgs = (const image_t *)ds->images.base;
  const sample_t *rows = dataset_rows (ds);
  size_t correct = 0;
  double loss = 0.0;

  for (size_t m = 0; m < ds->nSamples; m++)
    {
      for (size_t p = 0; p < D; p++)
        x[p] = imgs[m].imgPixel[p] * (1.0f / 255.0f) - mean[p];

      float t[K], mx;
      int best = 0;
      for (int j = 0; j < K; j++)
        {
          const float *tj = theta + (size_t)j * D;
          float dot = 0.0f;
          for (size_t p = 0; p < D; p++)
            dot += tj[p] * x[p];
          t[j] = dot;
        }
      mx = t[0];
      for (int j = 1; j < K; j++)
        if (t[j] > mx)
          {
            mx = t[j];
            best = j;
          }
      float sum = 0.0f;
      for (int j = 0; j < K; j++)
        sum += expf (t[j] - mx);

      const int y = label_of (&rows[m]);
      loss += -(double)(t[y] - mx) + log ((double)sum);
      correct += (best == y);
      if (conf)
        conf[y][best]++;
    }
  printf ("%s: loss %.4f  acc %.1f%% (%zu samples)\n", name, loss / (double)ds->nSamples,
          100.0 * (double)correct / (double)ds->nSamples, ds->nSamples);
}

static void
print_confusion (size_t conf[K][K])
{
  static const char *names[K] = { "cat", "dog", "wild" };
  printf ("confusion matrix (rows = true, columns = predicted)\n%8s", "");
  for (int c = 0; c < K; c++)
    printf ("%8s", names[c]);
  printf ("\n");
  for (int r = 0; r < K; r++)
    {
      printf ("%8s", names[r]);
      for (int c = 0; c < K; c++)
        printf ("%8zu", conf[r][c]);
      printf ("\n");
    }
}

int
main (void)
{

  dataset_t dataset;
  if (!dataset_load (&dataset, "../dataset/train/_classes.csv"))
    {
      fprintf (stderr, "failed to load the dataset.\n");
      return EXIT_FAILURE;
    }
  dataset_t validationDataset;
  if (!dataset_load (&validationDataset, "../dataset/valid/_classes.csv"))
    {
      fprintf (stderr, "failed to load the dataset.\n");
      return EXIT_FAILURE;
    }

  arena_t data = { 0 }, params = { 0 };
  if (!arena_init (&data, (size_t)2 << 30) || !arena_init (&params, (size_t)64 << 20))
    {
      fprintf (stderr, "failed to initialize the arenas.\n");
      goto cleanup;
    }

  const image_t *imgs = (const image_t *)dataset.images.base; // contiguouse row-major image pixels.
  size_t totalSamples = dataset.nSamples;
  float *imgInputs = ARENA_PUSH_N (&data, float, totalSamples *D);
  float *weigths = ARENA_PUSH_N (&params, float, K *D);
  float *imgGradiens = ARENA_PUSH_N (&params, float, K *D);
  int *responses = ARENA_PUSH_N (&params, int, totalSamples); // this is y or phi_j
  if (!imgInputs || !weigths || !imgGradiens || !responses)
    {
      fprintf (stderr, "out of arena memory (commit failed).\n");
      goto cleanup;
    }

  const sample_t *rows = dataset_rows (&dataset);

  // normalize the entire dataset.
  for (size_t m = 0; m < totalSamples; m++)
    {
      const uint8_t *mImg = imgs[m].imgPixel;
      float *mImgPixels = imgInputs + m * D; // the images are layouted out in a row major base in
                                             // memory. we point to that area and set values.
      for (size_t pixel = 0; pixel < D; pixel++)
        mImgPixels[pixel] = mImg[pixel] * (1.0f / 255.0f);
      responses[m] = label_of (&rows[m]);
    }
  float *mean = ARENA_PUSH_N (&params, float, D);
  if (!mean)
    {
      fprintf (stderr, "out of arena memory.\n");
      goto cleanup;
    }

  /* mean over the dataset (fresh arena pages are zero) */
  for (size_t m = 0; m < totalSamples; m++)
    for (size_t p = 0; p < D; p++)
      mean[p] += imgInputs[m * D + p];
  for (size_t p = 0; p < D; p++)
    mean[p] /= (float)totalSamples;

  /* subtract it */
  for (size_t m = 0; m < totalSamples; m++)
    for (size_t p = 0; p < D; p++)
      imgInputs[m * D + p] -= mean[p];

  // xavier initialization.
  const double sigma = sqrt (2.0 / ((double)D + K));
  for (size_t k = 0; k < (size_t)K * D; k++)
    weigths[k] = (float)(sigma * rng_gauss ());

  printf ("samples=%zu imageSize=%zu classes=%d  alpha=%g  sigma=%.4f\n", totalSamples, D, K,
          (double)ALPHA, sigma);

  float *xbuf = ARENA_PUSH_N (&params, float, D);

  // training loop.
  for (size_t epoch = 0; epoch < EPOCHS; epoch++)
    {
      memset (imgGradiens, 0, sizeof (float) * K * D);
      double loss = 0.0;
      size_t correct = 0.0;

      for (size_t m = 0; m < totalSamples; m++) // image m out of the total sample of images.
        {
          const float *mImg
              = imgInputs + m * D;            // image m pixels out of the total sample of images.
          const int mResponse = responses[m]; // the label of the image m out of the total images.

          // forward per channels.
          float t[K]; // the logits t_j
          for (int j = 0; j < K; j++)
            {
              const float *tJ = weigths + (size_t)j * D; // obtain the tJ weights.

              float dot = 0.0f;
              for (size_t d = 0; d < D; d++)
                dot += tJ[d] * mImg[d];

              t[j] = dot;
            }

          // the probability of obtaining label mResponse given an input image mImg.
          int best = 0;
          float tMax = t[0];
          for (int j = 0; j < K; j++)
            {
              if (t[j] > tMax)
                {
                  tMax = t[j];
                  best = j;
                }
            }

          float e[K], sum = 0.0f;
          for (int j = 0; j < K; j++)
            {
              e[j] = expf (t[j] - tMax);
              sum += e[j];
            }

          // compute the loss.
          loss += -(double)(t[mResponse] - tMax) + log ((double)sum);
          correct += (best == mResponse);

          // compute the gradient for the image.
          for (int j = 0; j < K; j++)
            {
              const float d = e[j] / sum - (j == mResponse ? 1.0f : 0.0f);
              float *gradientJ = imgGradiens + (size_t)j * D;
              for (size_t p = 0; p < D; p++)
                gradientJ[p] += d * mImg[p];
            }
        }

      // update the weights.
      const float step = ALPHA / (float)totalSamples;
      for (size_t k = 0; k < K * D; k++)
        weigths[k] -= step * imgGradiens[k];

      // echoing the loss
      if (epoch == 1 || epoch % 10 == 0)
        {
          printf ("epoch %3d loss %.4f  train acc %.1f%%\n", epoch, loss / (double)totalSamples,
                  100.0 * (double)correct / (double)totalSamples);
          evaluate ("  valid", &validationDataset, weigths, mean, xbuf, NULL);
        }
    }

  // save the model

  if (!model_save ("model.bin", K, IMG_W, IMG_H, IMG_C, weigths, mean))
    fprintf (stderr, "could not save the model.\n");

  /* final, one-time test evaluation: same weights, same TRAINING mean */
  dataset_t test;
  if (dataset_load (&test, "../dataset/test/_classes.csv"))
    {
      size_t conf[K][K] = { { 0 } };
      printf ("\nfinal result (epoch %d)\n", EPOCHS);
      evaluate ("test", &test, weigths, mean, xbuf, conf);
      print_confusion (conf);
      dataset_destroy (&test);
    }
  else
    fprintf (stderr, "failed to load the test set.\n");

  printf ("data arena: %zu MB used, params arena: %zu KB used\n", data.used >> 20,
          params.used >> 10);

cleanup:
  arena_destroy (&data);
  arena_destroy (&params);
  dataset_destroy (&dataset);
  dataset_destroy (&validationDataset);
  dataset_destroy (&test);

  return EXIT_SUCCESS;
}
