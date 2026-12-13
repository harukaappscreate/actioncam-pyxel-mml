#ifndef PYXEL_MML_H
#define PYXEL_MML_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PM_PMML_MAGIC           0x4C4D4D50u
#define PM_PMML_VERSION         1u

#define PM_AUDIO_CLOCK_RATE     1789773u
#define PM_NOTE_INTERP_CLOCKS   1431
#define PM_CTRL_INTERVAL_CLOCKS 29829
#define PM_MAX_VOICES           24
#define PM_MAX_SLOTS            16
#define PM_SHORT_WF_MAX         64
#define PM_SCOPE_POINTS         120

enum {
  PM_OP_TEMPO     = 1,
  PM_OP_QUANTIZE  = 2,
  PM_OP_TONE      = 3,
  PM_OP_VOLUME    = 4,
  PM_OP_TRANSPOSE = 5,
  PM_OP_DETUNE    = 6,
  PM_OP_ENV       = 7,
  PM_OP_ENV_SET   = 8,
  PM_OP_VIB       = 9,
  PM_OP_VIB_SET   = 10,
  PM_OP_GLI       = 11,
  PM_OP_GLI_SET   = 12,
  PM_OP_NOTE      = 13,
  PM_OP_REST      = 14,
  PM_OP_RPT_START = 15,
  PM_OP_RPT_END   = 16
};

typedef struct {
  uint32_t wfOff;
  uint32_t wfLen;
  uint8_t mode;
  int16_t gainFixed;
} PyToneDef;

typedef struct {
  int32_t durTicks;
  int16_t targetFixed;
} PyEnvSeg;

typedef struct {
  uint8_t op;
  uint8_t d;
  int16_t a;
  uint16_t b;
  int16_t c;
} PyMmlCmd;

typedef struct {
  char label[10];
  uint32_t cmdStart;
  uint32_t cmdCount;
} PyChannelDef;

typedef struct {
  char title[20];
  int16_t gainFixed;
  uint16_t toneOffset;
  uint16_t toneCount;
  uint16_t chStart;
  uint16_t chCount;
  uint32_t durMs;
} PySongDef;

typedef struct {
  const int8_t *wave_pool;
  uint32_t wave_count;
  const PyToneDef *tone_pool;
  uint16_t tone_count;
  const PyEnvSeg *env_pool;
  uint16_t env_count;
  const PyMmlCmd *cmd_pool;
  uint32_t cmd_count;
  const PyChannelDef *ch_pool;
  uint16_t ch_count;
  const PySongDef *songs;
  uint16_t song_count;
} PyMmlSongBank;

/* Flat binary container header for future microSD .pmml loading */
typedef struct {
  uint32_t magic;       /* 'PMML' = 0x4C4D4D50 LE */
  uint16_t version;     /* 1 */
  uint16_t song_count;
  uint32_t wave_count;
  uint16_t tone_count;
  uint16_t env_count;
  uint32_t cmd_count;
  uint16_t ch_count;
  uint16_t reserved;
} PyMmlFileHeader;

typedef struct {
  bool defined;
  int16_t initFixed;
  uint16_t segStart;
  int16_t segCount;
} PySlotEnv;

typedef struct {
  bool defined;
  int16_t delayTicks;
  int16_t periodTicks;
  int16_t depthCents;
} PySlotVib;

typedef struct {
  bool defined;
  bool autoOffset;
  bool autoDur;
  int16_t offsetCents;
  int16_t durTicks;
} PySlotGli;

typedef struct {
  uint32_t idx;
  uint16_t count;
  uint64_t startClock;
} PyRptPoint;

typedef struct {
  bool active;
  bool playing;
  uint32_t cmdStart;
  uint32_t cmdCount;
  uint32_t cmdIdx;
  uint16_t toneOffset;
  uint16_t toneCount;

  /* Oscillator */
  uint32_t wfOff;
  uint32_t wfLen;
  uint32_t wfIdx;
  uint16_t lfsr;
  uint8_t tapBit;
  int32_t oscSample;
  bool useLocalWf;
  int8_t localWf[PM_SHORT_WF_MAX];

  /* MML state (pure integer / fixed-point) */
  uint32_t clocksPerTick;
  int32_t gatePermille;
  int32_t volFixed;
  int32_t songGainFixed;
  int16_t transpose;
  int32_t detuneCents;
  int32_t lastMidiCents;
  bool hasLastMidi;
  int32_t toneGainFixed;
  int32_t velBaseFixed;
  int32_t velCacheFixed;

  /* Envelopes & LFOs */
  PySlotEnv envSlots[PM_MAX_SLOTS];
  PySlotVib vibSlots[PM_MAX_SLOTS];
  PySlotGli gliSlots[PM_MAX_SLOTS];
  bool envEnabled;
  int16_t envInitFixed;
  uint16_t envSegStart;
  int16_t envSegCount;
  int16_t envSegIdx;
  int32_t envSegStartClocks;
  int32_t envCurLvl;

  bool vibEnabled;
  int16_t vibDelay;
  int16_t vibPeriod;
  int16_t vibDepthCents;

  bool gliEnabled;
  bool gliAutoOffset;
  bool gliAutoDur;
  int32_t gliOffsetCents;
  int16_t gliDurTicks;
  bool gliPendingAuto;
  int16_t gliPendingDur;

  uint16_t vibPitchQ15;
  uint16_t gliPitchQ15;

  /* Clocks & gain smoothing */
  uint64_t soundElapsedClocks;
  int64_t noteDurClocks;
  int32_t remNoteClocks;
  int32_t elapsedNoteClocks;
  uint32_t playbackClocks;
  int32_t nextModTickClock;
  uint32_t baseFreqQ8;
  int32_t sampleClocks;
  int32_t sampleRemClocks;
  int32_t ctrlElapsedClocks;
  int32_t lastGain;
  int32_t interpStartGain;
  int32_t interpEndGain;
  bool hasInterpStart;
  bool hasInterpEnd;
  int16_t currentMidiNote;

  PyRptPoint rpts[6];
  uint8_t rptDepth;
} PyVoice;

typedef struct {
  PyMmlSongBank bank;
  PyVoice voices[PM_MAX_VOICES];
  uint32_t sample_rate;
  int32_t clk_base;
  int32_t clk_rem;
  int32_t clk_den;
  int32_t inv_win_q16_lo;
  int32_t inv_win_q16_hi;
  int32_t clk_err;
  int32_t hp_integrator_q8;

  int cur_song;
  bool playing;
  bool loop_enabled;
  bool ch_mute[PM_MAX_VOICES];
  uint8_t ch_level[PM_MAX_VOICES];
  int16_t ch_note[PM_MAX_VOICES];
  int16_t scope_snap[PM_SCOPE_POINTS];
  uint32_t scope_decim;
  uint32_t elapsed_samples;
} PyMmlEngine;

void pm_init(PyMmlEngine *eng, const PyMmlSongBank *bank, uint32_t sample_rate);
void pm_set_sample_rate(PyMmlEngine *eng, uint32_t sample_rate);
void pm_set_song_bank(PyMmlEngine *eng, const PyMmlSongBank *bank);
bool pm_load_pmml_buffer(PyMmlSongBank *out, const void *buf, size_t len);
void pm_load_song(PyMmlEngine *eng, int song_idx);
void pm_render_pcm(PyMmlEngine *eng, int16_t *dst, int sample_count);
uint32_t pm_elapsed_ms(const PyMmlEngine *eng);

#endif /* PYXEL_MML_H */
