#include "pyxel_mml.h"

#include <stddef.h>

static void pm_memzero(void *dst, size_t n) {
  uint8_t *p = (uint8_t *)dst;
  for (size_t i = 0; i < n; i++) p[i] = 0;
}

static void pm_memcpy_bytes(void *dst, const void *src, size_t n) {
  uint8_t *d = (uint8_t *)dst;
  const uint8_t *s = (const uint8_t *)src;
  for (size_t i = 0; i < n; i++) d[i] = s[i];
}

/* 440 * 2^((midi - 69)/12) * 256 (Q8 frequency in Hz * 256) */
static const uint32_t MIDI_FREQ_Q8[128] = {
  2093,2217,2349,2489,2637,2794,2960,3136,3322,3520,3729,3951,4186,4435,4699,4978,
  5274,5588,5920,6272,6645,7040,7459,7902,8372,8870,9397,9956,10548,11175,11840,12544,
  13290,14080,14917,15804,16744,17740,18795,19912,21096,22351,23680,25088,26580,28160,29834,31609,
  33488,35479,37589,39824,42192,44701,47359,50175,53159,56320,59669,63217,66976,70959,75178,79649,
  84385,89402,94719,100351,106318,112640,119338,126434,133952,141918,150356,159297,168769,178805,189437,200702,
  212636,225280,238676,252868,267905,283835,300713,318594,337539,357610,378874,401403,425272,450560,477352,505737,
  535809,567670,601425,637188,675077,715219,757749,802807,850544,901120,954703,1011473,1071618,1135340,1202851,1274376,
  1350154,1430439,1515497,1605613,1701088,1802240,1909407,2022946,2143237,2270680,2405702,2548752,2700309,2860878,3030994,3211227
};

/* 2^(k / 256) * 32768 for k = 0..256 */
static const uint32_t EXP2_Q15[257] = {
  32768,32857,32946,33035,33125,33215,33305,33395,33486,33576,33667,33759,33850,33942,34034,34126,
  34219,34312,34405,34498,34591,34685,34779,34874,34968,35063,35158,35253,35349,35445,35541,35637,
  35734,35831,35928,36025,36123,36221,36319,36417,36516,36615,36715,36814,36914,37014,37114,37215,
  37316,37417,37518,37620,37722,37824,37927,38030,38133,38236,38340,38444,38548,38653,38757,38863,
  38968,39074,39180,39286,39392,39499,39606,39714,39821,39929,40037,40146,40255,40364,40473,40583,
  40693,40804,40914,41025,41136,41248,41360,41472,41584,41697,41810,41923,42037,42151,42265,42380,
  42495,42610,42726,42841,42958,43074,43191,43308,43425,43543,43661,43780,43898,44017,44137,44256,
  44376,44497,44617,44738,44859,44981,45103,45225,45348,45471,45594,45718,45842,45966,46091,46216,
  46341,46467,46593,46719,46846,46973,47100,47228,47356,47484,47613,47742,47871,48001,48131,48262,
  48393,48524,48655,48787,48920,49052,49185,49319,49452,49586,49721,49856,49991,50126,50262,50399,
  50535,50672,50810,50947,51085,51224,51363,51502,51642,51782,51922,52063,52204,52346,52488,52630,
  52773,52916,53059,53203,53347,53492,53637,53782,53928,54074,54221,54368,54515,54663,54811,54960,
  55109,55258,55408,55558,55709,55860,56012,56163,56316,56468,56622,56775,56929,57083,57238,57393,
  57549,57705,57861,58018,58176,58333,58491,58650,58809,58968,59128,59289,59449,59611,59772,59934,
  60097,60260,60423,60587,60751,60916,61081,61247,61413,61579,61746,61914,62081,62250,62419,62588,
  62757,62928,63098,63269,63441,63613,63785,63958,64132,64306,64480,64655,64830,65006,65182,65359,
  65536
};

static int32_t pm_clamp_fixed(int32_t v) {
  if (v < 0) return 0;
  if (v > 32768) return 32768;
  return v;
}

/* Compute 2^(cents / 1200) * 32768 using integer arithmetic only */
static uint32_t pm_exp2_cents_q15(int32_t cents) {
  int32_t oct = cents / 1200;
  int32_t rem = cents % 1200;
  if (rem < 0) {
    rem += 1200;
    oct--;
  }
  uint32_t scaled = (uint32_t)rem * 256u;
  uint32_t idx = scaled / 1200u;
  uint32_t frac = scaled % 1200u;
  uint32_t a = EXP2_Q15[idx];
  uint32_t b = EXP2_Q15[idx + 1u];
  uint32_t v = a + (((b - a) * frac + 600u) / 1200u);
  if (oct >= 0) {
    if (oct > 15) oct = 15;
    v <<= (uint32_t)oct;
  } else {
    int32_t s = -oct;
    if (s > 15) return 1u;
    v >>= (uint32_t)s;
    if (v == 0u) v = 1u;
  }
  return v;
}

static uint16_t pm_exp2_cents_q15_clamped(int32_t cents) {
  if (cents < -2400) cents = -2400;
  if (cents > 2400) cents = 2400;
  uint32_t v = pm_exp2_cents_q15(cents);
  if (v > 65535u) v = 65535u;
  if (v == 0u) v = 1u;
  return (uint16_t)v;
}

static uint32_t pm_midi_cents_to_freq_q8(int32_t midiCents) {
  int32_t rem = midiCents % 100;
  if (rem == 0) {
    int32_t m = midiCents / 100;
    if (m >= 0 && m <= 127) return MIDI_FREQ_Q8[m];
  }
  /* Compute relative to A4 (MIDI 69 = 440 Hz -> 112640 Q8) */
  uint32_t mul = pm_exp2_cents_q15(midiCents - 6900);
  uint32_t q8 = (uint32_t)(((uint64_t)112640u * (uint64_t)mul + 16384u) >> 15);
  return q8 ? q8 : 1u;
}

static int32_t pm_ceil_div_ratio(int32_t prevRem, int32_t newSC, int32_t prevSC) {
  uint32_t a = (uint32_t)prevRem;
  uint32_t b = (uint32_t)newSC;
  uint32_t d = (uint32_t)prevSC;
  while ((a > 65535u || b > 65535u) && d > 1u) {
    if (a >= b) { a >>= 1; } else { b >>= 1; }
    d = (d >> 1) ? (d >> 1) : 1u;
  }
  uint32_t res = (a * b + d - 1u) / d;
  return (res < 1u) ? 1 : (int32_t)res;
}

static void osc_update_sample(const PyMmlSongBank *bank, PyVoice *v) {
  if (v->tapBit == 0) {
    if (v->wfLen == 0u) {
      v->oscSample = 0;
    } else {
      int8_t s = v->useLocalWf ? v->localWf[v->wfIdx] : bank->wave_pool[v->wfOff + v->wfIdx];
      v->oscSample = (int32_t)s * 258;
    }
  } else {
    v->oscSample = ((v->lfsr & 1u) == 0u) ? 32767 : -32767;
  }
}

static void osc_advance(const PyMmlSongBank *bank, PyVoice *v) {
  if (v->tapBit == 0) {
    if (v->wfLen > 0u) {
      uint32_t nx = v->wfIdx + 1u;
      v->wfIdx = (nx >= v->wfLen) ? 0u : nx;
    }
  } else {
    uint16_t fb = (uint16_t)((v->lfsr ^ (v->lfsr >> v->tapBit)) & 1u);
    v->lfsr = (uint16_t)(((v->lfsr >> 1) | (fb << 14)) & 0x7FFFu);
  }
  osc_update_sample(bank, v);
}

static void set_voice_tone(const PyMmlSongBank *bank, PyVoice *v, int localIdx) {
  if (v->toneCount == 0u) return;
  if (localIdx < 0 || localIdx >= (int)v->toneCount) localIdx = 0;
  const PyToneDef *t = &bank->tone_pool[v->toneOffset + (uint16_t)localIdx];
  v->toneGainFixed = t->gainFixed;
  v->velCacheFixed = (v->velBaseFixed * v->toneGainFixed) >> 14;
  if (t->mode == 0u) {
    v->tapBit = 0u;
    v->wfOff = t->wfOff;
    v->wfLen = t->wfLen;
    if (v->wfLen > 0u && v->wfLen <= (uint32_t)PM_SHORT_WF_MAX) {
      pm_memcpy_bytes(v->localWf, &bank->wave_pool[v->wfOff], v->wfLen);
      v->useLocalWf = true;
    } else {
      v->useLocalWf = false;
    }
    if (v->wfLen >= 128u || v->wfIdx >= v->wfLen) v->wfIdx = 0u;
  } else {
    v->useLocalWf = false;
    uint8_t tap = (t->mode == 1u) ? 6u : 1u;
    if (v->tapBit != tap) {
      v->lfsr = (t->mode == 1u) ? 0x0201u : 0x7001u;
      v->tapBit = tap;
    }
  }
  osc_update_sample(bank, v);
}

static int32_t eval_env_fast(const PyMmlSongBank *bank, PyVoice *v, int32_t elapsedClks) {
  if (!v->envEnabled || v->envSegCount <= 0) {
    return v->envEnabled ? (int32_t)v->envInitFixed : 16384;
  }
  int32_t cpt = (int32_t)v->clocksPerTick;
  while (v->envSegIdx < v->envSegCount) {
    const PyEnvSeg *seg = &bank->env_pool[v->envSegStart + v->envSegIdx];
    int32_t segClks = seg->durTicks * cpt;
    if (segClks > 0 && elapsedClks < v->envSegStartClocks + segClks) {
      int32_t dt = elapsedClks - v->envSegStartClocks;
      int32_t diff = (int32_t)seg->targetFixed - v->envCurLvl;
      if (diff == 0) return v->envCurLvl;
      return v->envCurLvl + (diff * dt) / segClks;
    }
    if (segClks > 0) v->envSegStartClocks += segClks;
    v->envCurLvl = seg->targetFixed;
    v->envSegIdx++;
  }
  return v->envCurLvl;
}

static void update_voice_mods(PyVoice *v) {
  int32_t cpt = (int32_t)v->clocksPerTick;
  if (!v->vibEnabled || v->vibPeriod <= 0 || cpt <= 0) {
    v->vibPitchQ15 = 32768u;
  } else {
    int32_t delayClks = (int32_t)v->vibDelay * cpt;
    int32_t periodClks = (int32_t)v->vibPeriod * cpt;
    int32_t elClks = (v->vibDelay > 0)
      ? (v->elapsedNoteClocks - delayClks)
      : (int32_t)(v->playbackClocks % (uint32_t)periodClks);
    if (elClks < 0) {
      v->vibPitchQ15 = 32768u;
    } else {
      uint32_t rem = (uint32_t)(elClks % periodClks);
      uint32_t p = (uint32_t)periodClks;
      while (rem > 0x00FFFFFFu) { rem >>= 1; p >>= 1; }
      if (p == 0u) p = 1u;
      int32_t phase = (int32_t)(((rem * 256u) / p + 64u) & 255u);
      int32_t d = phase - 128;
      if (d < 0) d = -d;
      /* modQ7 in -128..+128 */
      int32_t modQ7 = 128 - 4 * d;
      int32_t cents = (modQ7 * (int32_t)v->vibDepthCents) >> 7;
      v->vibPitchQ15 = pm_exp2_cents_q15_clamped(cents);
    }
  }

  if (!v->gliEnabled || v->gliDurTicks <= 0 || cpt <= 0) {
    v->gliPitchQ15 = 32768u;
  } else {
    int32_t durClks = (int32_t)v->gliDurTicks * cpt;
    if (v->elapsedNoteClocks >= durClks || durClks <= 0) {
      v->gliPitchQ15 = 32768u;
    } else {
      int32_t remClks = durClks - v->elapsedNoteClocks;
      int32_t a = v->gliOffsetCents;
      int32_t r = remClks;
      int32_t d = durClks;
      while ((r > 65535 || d > 65535) && d > 1) {
        r >>= 1;
        d >>= 1;
      }
      if (d <= 0) d = 1;
      int32_t offCents = (a * r) / d;
      v->gliPitchQ15 = pm_exp2_cents_q15_clamped(offCents);
    }
  }
}

static void update_voice_sample_clocks(PyVoice *v) {
  uint32_t freqQ8 = (uint32_t)(((uint64_t)v->baseFreqQ8 * (uint64_t)v->vibPitchQ15) >> 15);
  freqQ8 = (uint32_t)(((uint64_t)freqQ8 * (uint64_t)v->gliPitchQ15) >> 15);
  if (freqQ8 == 0u) freqQ8 = 1u;

  uint32_t perCycle = (v->tapBit == 0u && v->wfLen > 0u) ? v->wfLen : 1u;
  uint32_t num = PM_AUDIO_CLOCK_RATE * 256u; /* 458,181,888 fits in uint32_t */
  uint32_t den;
  if (perCycle > 1u && freqQ8 > (0xFFFFFFFFu / perCycle)) {
    den = 0xFFFFFFFFu;
  } else {
    den = freqQ8 * perCycle;
  }
  if (den == 0u) den = 1u;
  uint32_t sc = (num + (den >> 1)) / den;
  v->sampleClocks = (sc < 1u) ? 1 : (int32_t)sc;
}

static void start_voice_note(PyVoice *v, int32_t midiCents, int32_t velFixed, int32_t playClocks) {
  int32_t prevSC = v->sampleClocks;
  int32_t prevRem = v->sampleRemClocks;
  int32_t midiInt = (midiCents >= 0) ? ((midiCents + 50) / 100) : ((midiCents - 50) / 100);

  v->baseFreqQ8 = pm_midi_cents_to_freq_q8(midiCents);
  v->velBaseFixed = velFixed;
  v->velCacheFixed = (velFixed * v->toneGainFixed) >> 14;
  v->remNoteClocks = playClocks + PM_NOTE_INTERP_CLOCKS;
  v->elapsedNoteClocks = 0;
  v->nextModTickClock = (int32_t)v->clocksPerTick;
  v->hasInterpStart = false;
  v->hasInterpEnd = false;
  v->currentMidiNote = (int16_t)midiInt;
  v->envSegIdx = 0;
  v->envSegStartClocks = 0;
  v->envCurLvl = v->envInitFixed;

  update_voice_mods(v);
  update_voice_sample_clocks(v);
  if (prevRem <= 0 || prevSC <= 0) {
    v->sampleRemClocks = v->sampleClocks;
  } else {
    v->sampleRemClocks = pm_ceil_div_ratio(prevRem, v->sampleClocks, prevSC);
  }
}

static void advance_voice_command(const PyMmlSongBank *bank, PyVoice *v, bool doLoop) {
  while (v->playing) {
    if (v->cmdIdx >= v->cmdCount) {
      if (doLoop && v->soundElapsedClocks > 0u) {
        v->cmdIdx = 0u;
        v->rptDepth = 0u;
        v->soundElapsedClocks = 0u;
        continue;
      }
      v->playing = false;
      v->noteDurClocks = 0;
      return;
    }
    const PyMmlCmd *c = &bank->cmd_pool[v->cmdStart + v->cmdIdx++];
    switch (c->op) {
      case PM_OP_TEMPO:
        v->clocksPerTick = (uint32_t)(uint16_t)c->a | ((uint32_t)c->b << 16);
        if (v->clocksPerTick == 0u) v->clocksPerTick = 12429u;
        break;
      case PM_OP_QUANTIZE:
        /* Clamp to 0..1000 so a damaged .pmml cannot overflow the 32-bit gate math. */
        v->gatePermille = (c->a < 0) ? 0 : ((c->a > 1000) ? 1000 : c->a);
        break;
      case PM_OP_TONE:
        set_voice_tone(bank, v, c->a);
        break;
      case PM_OP_VOLUME:
        v->volFixed = pm_clamp_fixed(c->a);
        break;
      case PM_OP_TRANSPOSE:
        v->transpose = c->a;
        break;
      case PM_OP_DETUNE:
        v->detuneCents = (int32_t)c->a;
        break;
      case PM_OP_ENV: {
        uint8_t sl = c->d;
        if (sl > 0u && sl < PM_MAX_SLOTS && v->envSlots[sl].defined) {
          v->envEnabled = true;
          v->envInitFixed = v->envSlots[sl].initFixed;
          v->envSegStart = v->envSlots[sl].segStart;
          v->envSegCount = v->envSlots[sl].segCount;
          v->envSegIdx = 0;
          v->envSegStartClocks = 0;
          v->envCurLvl = v->envInitFixed;
        } else {
          v->envEnabled = false;
        }
        break;
      }
      case PM_OP_ENV_SET: {
        uint8_t sl = c->d;
        if (sl > 0u && sl < PM_MAX_SLOTS) {
          v->envSlots[sl].defined = true;
          v->envSlots[sl].initFixed = c->a;
          v->envSlots[sl].segStart = c->b;
          v->envSlots[sl].segCount = c->c;
        }
        v->envEnabled = true;
        v->envInitFixed = c->a;
        v->envSegStart = c->b;
        v->envSegCount = c->c;
        v->envSegIdx = 0;
        v->envSegStartClocks = 0;
        v->envCurLvl = v->envInitFixed;
        break;
      }
      case PM_OP_VIB: {
        uint8_t sl = c->d;
        if (sl > 0u && sl < PM_MAX_SLOTS && v->vibSlots[sl].defined) {
          v->vibEnabled = true;
          v->vibDelay = v->vibSlots[sl].delayTicks;
          v->vibPeriod = v->vibSlots[sl].periodTicks;
          v->vibDepthCents = v->vibSlots[sl].depthCents;
        } else {
          v->vibEnabled = false;
        }
        break;
      }
      case PM_OP_VIB_SET: {
        uint8_t sl = c->d;
        if (sl > 0u && sl < PM_MAX_SLOTS) {
          v->vibSlots[sl].defined = true;
          v->vibSlots[sl].delayTicks = c->a;
          v->vibSlots[sl].periodTicks = (int16_t)c->b;
          v->vibSlots[sl].depthCents = c->c;
        }
        v->vibEnabled = true;
        v->vibDelay = c->a;
        v->vibPeriod = (int16_t)c->b;
        v->vibDepthCents = c->c;
        break;
      }
      case PM_OP_GLI: {
        uint8_t sl = c->d;
        if (sl > 0u && sl < PM_MAX_SLOTS && v->gliSlots[sl].defined) {
          const PySlotGli *g = &v->gliSlots[sl];
          v->gliEnabled = true;
          v->gliAutoOffset = g->autoOffset;
          v->gliAutoDur = g->autoDur;
          v->gliPendingAuto = (g->autoOffset || g->autoDur);
          v->gliOffsetCents = g->autoOffset ? 0 : (int32_t)g->offsetCents;
          v->gliDurTicks = g->autoDur ? 0 : g->durTicks;
          v->gliPendingDur = g->durTicks;
        } else {
          v->gliEnabled = false;
          v->gliPendingAuto = false;
        }
        break;
      }
      case PM_OP_GLI_SET: {
        uint8_t sl = c->d;
        bool aOff = (c->a == 32767);
        int16_t durT = (int16_t)c->b;
        bool aDur = (durT < 0);
        if (sl > 0u && sl < PM_MAX_SLOTS) {
          v->gliSlots[sl].defined = true;
          v->gliSlots[sl].autoOffset = aOff;
          v->gliSlots[sl].autoDur = aDur;
          v->gliSlots[sl].offsetCents = c->a;
          v->gliSlots[sl].durTicks = durT;
        }
        v->gliEnabled = true;
        v->gliAutoOffset = aOff;
        v->gliAutoDur = aDur;
        v->gliPendingAuto = (aOff || aDur);
        v->gliOffsetCents = aOff ? 0 : (int32_t)c->a;
        v->gliDurTicks = aDur ? 0 : durT;
        v->gliPendingDur = durT;
        break;
      }
      case PM_OP_NOTE: {
        uint32_t durTicks = (uint32_t)c->b | ((uint32_t)(uint16_t)c->c << 16);
        int32_t midiCents = ((int32_t)c->a + (int32_t)v->transpose) * 100 + v->detuneCents;
        if (v->gliPendingAuto) {
          if (v->gliAutoOffset) {
            int32_t prevM = v->hasLastMidi ? v->lastMidiCents : midiCents;
            v->gliOffsetCents = prevM - midiCents;
          }
          if (v->gliAutoDur) {
            v->gliDurTicks = (durTicks > 32767u) ? 32767 : (int16_t)durTicks;
          }
        }
        v->noteDurClocks = (int64_t)v->clocksPerTick * (int64_t)durTicks;
        int32_t playClks;
        if (v->noteDurClocks <= 2000000LL) {
          playClks = ((int32_t)v->noteDurClocks * v->gatePermille + 500) / 1000;
        } else {
          int64_t p = (v->noteDurClocks * (int64_t)v->gatePermille + 500LL) / 1000LL;
          playClks = (p > 2147000000LL) ? 2147000000 : (int32_t)p;
        }
        int32_t velFixed = (v->songGainFixed * v->volFixed) >> 14;
        start_voice_note(v, midiCents, velFixed, playClks);
        v->lastMidiCents = midiCents;
        v->hasLastMidi = true;
        return;
      }
      case PM_OP_REST: {
        uint32_t durTicks = (uint32_t)c->b | ((uint32_t)(uint16_t)c->c << 16);
        v->noteDurClocks = (int64_t)v->clocksPerTick * (int64_t)durTicks;
        v->currentMidiNote = -1;
        return;
      }
      case PM_OP_RPT_START:
        if (v->rptDepth < 6u) {
          v->rpts[v->rptDepth].idx = v->cmdIdx;
          v->rpts[v->rptDepth].count = 0u;
          v->rpts[v->rptDepth].startClock = v->soundElapsedClocks;
          v->rptDepth++;
        }
        break;
      case PM_OP_RPT_END:
        if (v->rptDepth > 0u) {
          PyRptPoint *top = &v->rpts[v->rptDepth - 1u];
          if (v->soundElapsedClocks == top->startClock) {
            v->rptDepth--;
            if (c->a == 0) v->cmdIdx = v->cmdCount;
          } else if (c->a == 0 || (uint16_t)(top->count + 1u) < (uint16_t)c->a) {
            top->count++;
            top->startClock = v->soundElapsedClocks;
            v->cmdIdx = top->idx;
          } else {
            v->rptDepth--;
          }
        }
        break;
      default:
        break;
    }
  }
}

static inline int32_t step_voice_sample(const PyMmlSongBank *bank, PyVoice *v,
                                        int32_t windowClocks, int32_t invWinQ16, bool doLoop) {
  if (!v->active) return 0;
  if (v->remNoteClocks <= 0 && v->playing && v->noteDurClocks > (int64_t)windowClocks) {
    v->noteDurClocks -= windowClocks;
    v->playbackClocks += (uint32_t)windowClocks;
    v->soundElapsedClocks += (uint64_t)windowClocks;
    v->lastGain = 0;
    return 0;
  }
  int32_t rem = windowClocks;
  int32_t weightedSum = 0;

  int guard = 0;
  while (v->playing && v->noteDurClocks == 0 && ++guard < 512) {
    advance_voice_command(bank, v, doLoop);
  }

  while (rem > 0) {
    if (!v->playing && v->remNoteClocks <= 0) {
      v->lastGain = 0;
      break;
    }
    int32_t chunk = (!v->playing)
      ? rem
      : ((v->noteDurClocks < (int64_t)rem) ? (int32_t)v->noteDurClocks : rem);
    if (chunk <= 0) break;

    v->playbackClocks += (uint32_t)chunk;

    int32_t activeClks = (chunk < v->remNoteClocks) ? chunk : v->remNoteClocks;
    if (activeClks > 0) {
      int32_t gain;
      if (v->elapsedNoteClocks < PM_NOTE_INTERP_CLOCKS && v->remNoteClocks >= PM_NOTE_INTERP_CLOCKS) {
        if (!v->hasInterpStart) { v->interpStartGain = v->lastGain; v->hasInterpStart = true; }
        int32_t envF = eval_env_fast(bank, v, v->elapsedNoteClocks);
        int32_t tgt = (envF * v->velCacheFixed) >> 14;
        int32_t fade = v->interpStartGain * (PM_NOTE_INTERP_CLOCKS - v->elapsedNoteClocks) +
                       tgt * v->elapsedNoteClocks;
        gain = (fade * 23 + 16384) >> 15;
      } else if (v->remNoteClocks > PM_NOTE_INTERP_CLOCKS) {
        int32_t envF = eval_env_fast(bank, v, v->elapsedNoteClocks);
        gain = (envF * v->velCacheFixed) >> 14;
      } else {
        if (!v->hasInterpEnd) { v->interpEndGain = v->lastGain; v->hasInterpEnd = true; }
        gain = ((v->interpEndGain * v->remNoteClocks) * 23 + 16384) >> 15;
      }
      v->lastGain = gain;

      int32_t prevSC = v->sampleClocks;
      bool fastSingleSample = (activeClks == windowClocks && v->sampleRemClocks > activeClks);
      int32_t directOut = 0;

      if (fastSingleSample) {
        v->sampleRemClocks -= activeClks;
        v->remNoteClocks -= activeClks;
        v->elapsedNoteClocks += activeClks;
        directOut = (v->oscSample * gain) >> 14;
      } else {
        int32_t cLeft = activeClks;
        int32_t oscWeighted = 0;
        while (cLeft > 0) {
          int32_t step = (v->sampleRemClocks < cLeft) ? v->sampleRemClocks : cLeft;
          if (step < 1) step = 1;
          oscWeighted += step * v->oscSample;
          v->sampleRemClocks -= step;
          v->remNoteClocks -= step;
          v->elapsedNoteClocks += step;
          if (v->sampleRemClocks <= 0) {
            if (v->remNoteClocks > 0) {
              osc_advance(bank, v);
              v->sampleRemClocks = v->sampleClocks;
            } else {
              v->sampleRemClocks = 0;
            }
          }
          cLeft -= step;
        }
        weightedSum += ((oscWeighted >> 6) * gain) >> 8;
      }

      if (v->remNoteClocks <= 0) {
        v->sampleRemClocks = 0;
      } else {
        bool scChanged = false;
        if ((v->vibEnabled || v->gliEnabled) && v->elapsedNoteClocks >= v->nextModTickClock) {
          int32_t cpt = (int32_t)v->clocksPerTick;
          int32_t ticks = (cpt > 0) ? (v->elapsedNoteClocks / cpt) : 0;
          v->nextModTickClock = (ticks + 1) * cpt;
          update_voice_mods(v);
          update_voice_sample_clocks(v);
          scChanged = (v->sampleClocks != prevSC);
        }
        v->ctrlElapsedClocks += activeClks;
        if (v->ctrlElapsedClocks >= PM_CTRL_INTERVAL_CLOCKS) {
          v->ctrlElapsedClocks -= PM_CTRL_INTERVAL_CLOCKS;
          if (v->vibEnabled || v->gliEnabled) {
            update_voice_sample_clocks(v);
            scChanged = (v->sampleClocks != prevSC);
          }
        }
        if (scChanged && prevSC > 0) {
          v->sampleRemClocks = pm_ceil_div_ratio(v->sampleRemClocks, v->sampleClocks, prevSC);
        }
      }

      if (fastSingleSample) {
        if (v->playing) {
          v->noteDurClocks -= chunk;
          v->soundElapsedClocks += (uint64_t)chunk;
          int g2 = 0;
          while (v->playing && v->noteDurClocks == 0 && ++g2 < 512) {
            advance_voice_command(bank, v, doLoop);
          }
        }
        return directOut;
      }
    } else {
      v->lastGain = 0;
    }

    if (v->playing) {
      rem -= chunk;
      v->noteDurClocks -= chunk;
      v->soundElapsedClocks += (uint64_t)chunk;
      int g2 = 0;
      while (v->playing && v->noteDurClocks == 0 && ++g2 < 512) {
        advance_voice_command(bank, v, doLoop);
      }
    } else {
      break;
    }
  }
  return ((weightedSum >> 6) * invWinQ16) >> 10;
}

void pm_set_sample_rate(PyMmlEngine *eng, uint32_t sample_rate) {
  if (sample_rate < 8000u) sample_rate = 16000u;
  eng->sample_rate = sample_rate;
  eng->clk_base = (int32_t)(PM_AUDIO_CLOCK_RATE / sample_rate);
  eng->clk_rem  = (int32_t)(PM_AUDIO_CLOCK_RATE % sample_rate);
  eng->clk_den  = (int32_t)sample_rate;
  eng->inv_win_q16_lo = (65536 + (eng->clk_base / 2)) / eng->clk_base;
  eng->inv_win_q16_hi = (65536 + ((eng->clk_base + 1) / 2)) / (eng->clk_base + 1);
  eng->clk_err = eng->clk_den / 2;
}

void pm_set_song_bank(PyMmlEngine *eng, const PyMmlSongBank *bank) {
  if (bank) eng->bank = *bank;
  pm_load_song(eng, 0);
}

void pm_load_song(PyMmlEngine *eng, int song_idx) {
  if (eng->bank.song_count == 0u) return;
  if (song_idx < 0 || song_idx >= (int)eng->bank.song_count) song_idx = 0;
  eng->cur_song = song_idx;
  const PySongDef *s = &eng->bank.songs[song_idx];

  pm_memzero(eng->voices, sizeof(eng->voices));
  int n = (int)s->chCount;
  if (n > PM_MAX_VOICES) n = PM_MAX_VOICES;

  for (int i = 0; i < n; i++) {
    PyVoice *v = &eng->voices[i];
    const PyChannelDef *ch = &eng->bank.ch_pool[s->chStart + (uint16_t)i];
    v->active = true;
    v->playing = (ch->cmdCount > 0u);
    v->cmdStart = ch->cmdStart;
    v->cmdCount = ch->cmdCount;
    v->cmdIdx = 0u;
    v->toneOffset = s->toneOffset;
    v->toneCount = s->toneCount;
    v->clocksPerTick = PM_AUDIO_CLOCK_RATE / 96u; /* T120 default */
    v->gatePermille = 800; /* Q80 */
    v->volFixed = 12901;   /* V100 */
    v->songGainFixed = s->gainFixed;
    v->vibPitchQ15 = 32768u;
    v->gliPitchQ15 = 32768u;
    v->currentMidiNote = -1;
    set_voice_tone(&eng->bank, v, 0);
    int g0 = 0;
    while (v->playing && v->noteDurClocks == 0 && ++g0 < 512) {
      advance_voice_command(&eng->bank, v, eng->loop_enabled);
    }
    eng->ch_level[i] = 0u;
    eng->ch_note[i] = -1;
  }
  for (int i = n; i < PM_MAX_VOICES; i++) {
    eng->ch_level[i] = 0u;
    eng->ch_note[i] = -1;
  }
  eng->hp_integrator_q8 = 0;
  eng->clk_err = eng->clk_den / 2;
  eng->elapsed_samples = 0u;
  eng->scope_decim = 0u;
  pm_memzero(eng->scope_snap, sizeof(eng->scope_snap));
}

void pm_init(PyMmlEngine *eng, const PyMmlSongBank *bank, uint32_t sample_rate) {
  pm_memzero(eng, sizeof(*eng));
  eng->playing = true;
  eng->loop_enabled = true;
  if (bank) eng->bank = *bank;
  pm_set_sample_rate(eng, sample_rate);
  if (bank && bank->song_count > 0u) {
    pm_load_song(eng, 0);
  }
}

void pm_render_pcm(PyMmlEngine *eng, int16_t *dst, int sample_count) {
  if (!eng->playing || eng->bank.song_count == 0u) {
    for (int i = 0; i < sample_count; i++) dst[i] = 0;
    for (int i = 0; i < PM_MAX_VOICES; i++) eng->ch_level[i] = 0u;
    return;
  }

  const PySongDef *s = &eng->bank.songs[eng->cur_song];
  int activeCh = (int)s->chCount;
  if (activeCh > PM_MAX_VOICES) activeCh = PM_MAX_VOICES;
  bool doLoop = eng->loop_enabled;
  bool anyPlaying = false;
  uint32_t decimStep = (sample_count >= 960) ? 8u : ((sample_count >= 480) ? 4u : 2u);
  int scopeIdx = 0;

  for (int i = 0; i < sample_count; i++) {
    eng->clk_err += eng->clk_rem;
    int32_t winClocks = eng->clk_base;
    int32_t invWinQ16 = eng->inv_win_q16_lo;
    if (eng->clk_err >= eng->clk_den) {
      eng->clk_err -= eng->clk_den;
      winClocks = eng->clk_base + 1;
      invWinQ16 = eng->inv_win_q16_hi;
    }

    int32_t mix = 0;
    for (int c = 0; c < activeCh; c++) {
      int32_t samp = step_voice_sample(&eng->bank, &eng->voices[c], winClocks, invWinQ16, doLoop);
      if (eng->voices[c].playing) anyPlaying = true;
      if (!eng->ch_mute[c]) mix += samp;
      if (i == sample_count - 1) {
        int32_t a = (samp < 0) ? -samp : samp;
        int32_t lv = (eng->voices[c].remNoteClocks > 0) ? (a >> 4) : 0;
        if (lv > 255) lv = 255;
        eng->ch_level[c] = eng->ch_mute[c] ? 0u : (uint8_t)lv;
        eng->ch_note[c] = (eng->voices[c].remNoteClocks > 0) ? eng->voices[c].currentMidiNote : -1;
      }
    }

    int32_t scaledQ8 = mix * 563; /* ~2.2x gain matching Cardputer synth */
    eng->hp_integrator_q8 += (scaledQ8 - eng->hp_integrator_q8) >> 9;
    int32_t hp = (scaledQ8 - eng->hp_integrator_q8) >> 8;
    if (hp > 32767) hp = 32767;
    if (hp < -32768) hp = -32768;
    dst[i] = (int16_t)hp;

    if ((eng->scope_decim % decimStep) == 0u && scopeIdx < PM_SCOPE_POINTS) {
      eng->scope_snap[scopeIdx++] = (int16_t)(hp >> 9); /* -64..+63 */
    }
    eng->scope_decim++;
  }

  eng->elapsed_samples += (uint32_t)sample_count;
  if (!anyPlaying) {
    if (!doLoop) eng->playing = false;
    pm_load_song(eng, eng->cur_song);
  }
}

uint32_t pm_elapsed_ms(const PyMmlEngine *eng) {
  if (eng->sample_rate == 0u) return 0u;
  uint64_t ms = ((uint64_t)eng->elapsed_samples * 1000ULL) / (uint64_t)eng->sample_rate;
  if (eng->bank.song_count > 0u && eng->loop_enabled) {
    uint32_t dur = eng->bank.songs[eng->cur_song].durMs;
    if (dur > 0u) ms %= dur;
  }
  return (uint32_t)ms;
}

/* Compile-time ABI checks so binary .pmml files work identically on 32-bit OR1K & 64-bit host */
typedef char pm_chk_hdr[(sizeof(PyMmlFileHeader) == 24) ? 1 : -1];
typedef char pm_chk_tone[(sizeof(PyToneDef) == 12) ? 1 : -1];
typedef char pm_chk_env[(sizeof(PyEnvSeg) == 8) ? 1 : -1];
typedef char pm_chk_cmd[(sizeof(PyMmlCmd) == 8) ? 1 : -1];
typedef char pm_chk_ch[(sizeof(PyChannelDef) == 20) ? 1 : -1];
typedef char pm_chk_song[(sizeof(PySongDef) == 36) ? 1 : -1];

bool pm_load_pmml_buffer(PyMmlSongBank *out, const void *buf, size_t len) {
  if (!out || !buf || (((uintptr_t)buf) & 3u) != 0u || len < sizeof(PyMmlFileHeader)) {
    return false;
  }

  const PyMmlFileHeader *hdr = (const PyMmlFileHeader *)buf;
  if (hdr->magic != PM_PMML_MAGIC || hdr->version != PM_PMML_VERSION || hdr->song_count == 0u) {
    return false;
  }

  size_t wave_padded = ((size_t)hdr->wave_count + 3u) & ~(size_t)3u;
  size_t tone_bytes  = (size_t)hdr->tone_count * sizeof(PyToneDef);
  size_t env_bytes   = (size_t)hdr->env_count * sizeof(PyEnvSeg);
  size_t cmd_bytes   = (size_t)hdr->cmd_count * sizeof(PyMmlCmd);
  size_t ch_bytes    = (size_t)hdr->ch_count * sizeof(PyChannelDef);
  size_t song_bytes  = (size_t)hdr->song_count * sizeof(PySongDef);

  size_t off = sizeof(PyMmlFileHeader);
  size_t rem = len - off;
  if (wave_padded > rem) return false;
  const uint8_t *base = (const uint8_t *)buf;
  const int8_t *wave_pool = (const int8_t *)(base + off);
  off += wave_padded; rem -= wave_padded;

  if (tone_bytes > rem) return false;
  const PyToneDef *tone_pool = (const PyToneDef *)(base + off);
  off += tone_bytes; rem -= tone_bytes;

  if (env_bytes > rem) return false;
  const PyEnvSeg *env_pool = (const PyEnvSeg *)(base + off);
  off += env_bytes; rem -= env_bytes;

  if (cmd_bytes > rem) return false;
  const PyMmlCmd *cmd_pool = (const PyMmlCmd *)(base + off);
  off += cmd_bytes; rem -= cmd_bytes;

  if (ch_bytes > rem) return false;
  const PyChannelDef *ch_pool = (const PyChannelDef *)(base + off);
  off += ch_bytes; rem -= ch_bytes;

  if (song_bytes > rem) return false;
  const PySongDef *songs = (const PySongDef *)(base + off);

  for (uint16_t i = 0; i < hdr->tone_count; i++) {
    if (tone_pool[i].mode == 0u) {
      if ((uint64_t)tone_pool[i].wfOff + (uint64_t)tone_pool[i].wfLen > (uint64_t)hdr->wave_count) {
        return false;
      }
    }
  }
  for (uint16_t i = 0; i < hdr->ch_count; i++) {
    if ((uint64_t)ch_pool[i].cmdStart + (uint64_t)ch_pool[i].cmdCount > (uint64_t)hdr->cmd_count) {
      return false;
    }
  }
  for (uint16_t i = 0; i < hdr->song_count; i++) {
    if ((uint32_t)songs[i].toneOffset + (uint32_t)songs[i].toneCount > (uint32_t)hdr->tone_count) {
      return false;
    }
    if ((uint32_t)songs[i].chStart + (uint32_t)songs[i].chCount > (uint32_t)hdr->ch_count) {
      return false;
    }
  }

  out->wave_pool  = wave_pool;
  out->wave_count = hdr->wave_count;
  out->tone_pool  = tone_pool;
  out->tone_count = hdr->tone_count;
  out->env_pool   = env_pool;
  out->env_count  = hdr->env_count;
  out->cmd_pool   = cmd_pool;
  out->cmd_count  = hdr->cmd_count;
  out->ch_pool    = ch_pool;
  out->ch_count   = hdr->ch_count;
  out->songs      = songs;
  out->song_count = hdr->song_count;
  return true;
}
