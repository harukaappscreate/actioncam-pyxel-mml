#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/pyxel_mml.h"
#include "../core/songs_builtin.h"
#include "../core/ui_162x132.h"

static void write_wav(const char *path, const int16_t *pcm, uint32_t count, uint32_t sr) {
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  uint32_t dataBytes = count * 2u;
  uint32_t riffSize = 36u + dataBytes;
  uint16_t fmt = 1u, ch = 1u, bps = 16u, align = 2u;
  uint32_t fmtSize = 16u, byteRate = sr * 2u;

  fwrite("RIFF", 1, 4, f);
  fwrite(&riffSize, 4, 1, f);
  fwrite("WAVEfmt ", 1, 8, f);
  fwrite(&fmtSize, 4, 1, f);
  fwrite(&fmt, 2, 1, f);
  fwrite(&ch, 2, 1, f);
  fwrite(&sr, 4, 1, f);
  fwrite(&byteRate, 4, 1, f);
  fwrite(&align, 2, 1, f);
  fwrite(&bps, 2, 1, f);
  fwrite("data", 1, 4, f);
  fwrite(&dataBytes, 4, 1, f);
  fwrite(pcm, 2, count, f);
  fclose(f);
}

static void write_ppm(const char *path, const uint8_t *fb) {
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  fprintf(f, "P6\n%d %d\n255\n", UI_W, UI_H);
  for (int i = 0; i < UI_W * UI_H; i++) {
    uint32_t rgb = PYXEL_PALETTE_RGB[fb[i] & 15u];
    uint8_t px[3] = {
      (uint8_t)((rgb >> 16) & 0xFFu),
      (uint8_t)((rgb >> 8) & 0xFFu),
      (uint8_t)(rgb & 0xFFu)
    };
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}

static int render_and_check(const PyMmlSongBank *bank, int songIdx, uint32_t sr, uint32_t secs,
                            const char *wavPath, uint8_t *fbOutTracker, uint8_t *fbOutScope) {
  PyMmlEngine eng;
  pm_init(&eng, bank, sr);
  pm_load_song(&eng, songIdx);

  uint32_t totalSamples = sr * secs;
  int16_t *pcm = (int16_t *)malloc((size_t)totalSamples * sizeof(int16_t));
  if (!pcm) { fprintf(stderr, "oom\n"); return 1; }

  const int chunk = 1024;
  uint32_t pos = 0;
  uint32_t snapAt = sr * 3u;
  bool snapped = false;

  while (pos < totalSamples) {
    int n = (totalSamples - pos > (uint32_t)chunk) ? chunk : (int)(totalSamples - pos);
    pm_render_pcm(&eng, pcm + pos, n);
    pos += (uint32_t)n;
    if (!snapped && pos >= snapAt && fbOutTracker) {
      PyUiState ui = { false, 85u, true };
      ui_render_162x132(fbOutTracker, &eng, &ui);
      if (fbOutScope) {
        ui.full_scope = true;
        ui_render_162x132(fbOutScope, &eng, &ui);
      }
      snapped = true;
    }
  }

  int32_t peak = 0;
  double sumSq = 0.0;
  uint32_t nonZero = 0;
  uint32_t clipped = 0;
  for (uint32_t i = 0; i < totalSamples; i++) {
    int32_t v = pcm[i];
    int32_t a = v < 0 ? -v : v;
    if (a > peak) peak = a;
    if (a > 0) nonZero++;
    if (v == 32767 || v == -32768) clipped++;
    sumSq += (double)v * (double)v;
  }
  double rms = sqrt(sumSq / (double)totalSamples);

  printf("%-19s @ %5u Hz (%2us) -> peak=%5d rms=%7.1f active=%.1f%% clipped=%u -> %s\n",
         bank->songs[songIdx].title, sr, secs, peak, rms,
         100.0 * (double)nonZero / (double)totalSamples, clipped, wavPath);

  write_wav(wavPath, pcm, totalSamples, sr);
  free(pcm);

  if (peak < 1000 || rms < 200.0 || clipped > totalSamples / 100u) {
    fprintf(stderr, "Audio sanity check failed for %s\n", wavPath);
    return 1;
  }
  return 0;
}

static int check_ui_colors(const uint8_t *fb) {
  uint16_t seen = 0;
  for (int i = 0; i < UI_W * UI_H; i++) seen |= (uint16_t)(1u << (fb[i] & 15u));
  int colorCount = 0;
  for (int b = 0; b < 16; b++) if ((seen >> b) & 1u) colorCount++;
  return colorCount;
}

int main(void) {
  uint8_t fbTracker[UI_W * UI_H];
  uint8_t fbScope[UI_W * UI_H];

  PyMmlSongBank bank = pm_builtin_bank();
  int rc = 0;
  rc |= render_and_check(&bank, 0, 22050u, 8u, "out/neon_drift_22k.wav", fbTracker, fbScope);
  rc |= render_and_check(&bank, 1, 22050u, 8u, "out/skyline_pulse_22k.wav", NULL, NULL);

  write_ppm("out/ui_tracker.ppm", fbTracker);
  write_ppm("out/ui_scope.ppm", fbScope);
  int colors = check_ui_colors(fbTracker);
  printf("UI 162x132 colors used=%d -> out/ui_tracker.ppm, out/ui_scope.ppm\n", colors);
  return (rc != 0 || colors < 4) ? 1 : 0;
}
