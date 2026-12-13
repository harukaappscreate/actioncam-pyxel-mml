#ifndef ACTIONCAM_PROTO_H
#define ACTIONCAM_PROTO_H

#include <stdint.h>

#define PMML_LOAD_ADDR      0x021d8000u
#define PMML_SAFE_START     0x021d6000u
#define PMML_SAFE_END       0x021f8000u
#define PMML_SCRATCH_ADDR   0x021fa000u

#define PMML_SONG_BUF_ADDR  0x020e0000u
#define PMML_SONG_BUF_CAP   (768u * 1024u) /* 0x020e0000..0x021a0000 */
#define PMML_DAC_RING_ADDR  0x021c0000u     /* 8x4KB slots + 4KB silence = 36KB -> 0x021c9000 */

#define PMML_STEP_BYTES     4096u
#define PMML_STEP_SAMPLES   2016u /* 64-byte header + 2016 * 2-byte PCM = 4096 B */

enum {
  PMML_OP_INIT         = 0u,
  PMML_OP_LOAD_BUILTIN = 1u,
  PMML_OP_LOAD_PMML    = 2u,
  PMML_OP_STEP         = 3u,
  PMML_OP_PAL_MODE     = 4u,
  PMML_OP_SHUTDOWN     = 5u
};

enum {
  PMML_PAL_RGB565 = 0u,
  PMML_PAL_BGR565 = 1u,
  PMML_PAL_AYUV   = 2u,
  PMML_PAL_STOCK  = 3u,
  PMML_PAL_COUNT  = 4u
};

#define PMML_STEP_REDRAW       (1u << 0)
#define PMML_STEP_TOGGLE_PAUSE (1u << 1)
#define PMML_STEP_TOGGLE_SCOPE (1u << 2)
#define PMML_STEP_RESTART      (1u << 3)
#define PMML_STEP_TOGGLE_SPK   (1u << 4)
#define PMML_STEP_VOL_SHIFT    8u
#define PMML_STEP_VOL_MASK     0xffu

static inline uint32_t pmml_pack_param24(uint32_t op, uint32_t arg20) {
  return ((op & 0xfu) << 20) | (arg20 & 0xfffffu);
}

#define PMML_MAGIC_INIT 0x504D4D4Cu
#define PMML_MAGIC_LOAD 0x4C4F4144u
#define PMML_MAGIC_STEP 0x53544550u
#define PMML_MAGIC_SHUT 0x53485554u

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint32_t song_buf_addr;
  uint32_t song_buf_cap;
  uint32_t sample_rate;
  uint32_t pal_mode;
  uint32_t osd_fb;
  uint32_t ramdisk_used;
  uint32_t stock_pal0;
  uint32_t stock_pal1;
  uint32_t stock_pal2;
  uint32_t stock_pal15;
  uint32_t stock_pal_f9;
  uint32_t dac_rc;
  uint32_t reserved[2];
} PmmlInitReply;

typedef struct {
  uint32_t magic;
  uint32_t ok;
  uint32_t song_count;
  uint32_t ch_count;
  uint32_t dur_ms;
  uint32_t title_words[5];
  uint32_t reserved[6];
} PmmlLoadReply;

typedef struct {
  uint32_t magic;
  uint32_t seq;
  uint32_t sample_count;
  uint32_t key_edge;
  uint32_t key_held;
  uint32_t adc_raw;
  uint32_t playing;
  uint32_t full_scope;
  uint32_t elapsed_ms;
  uint32_t dur_ms;
  uint32_t peak_abs;
  uint32_t active_mask;
  uint32_t pal_mode;
  uint32_t spk_on;
  uint32_t dac_irq_count;
  uint32_t reserved;
} PmmlStepHeader;

typedef char pmml_chk_init[(sizeof(PmmlInitReply) == 64) ? 1 : -1];
typedef char pmml_chk_load[(sizeof(PmmlLoadReply) == 64) ? 1 : -1];
typedef char pmml_chk_step[(sizeof(PmmlStepHeader) == 64) ? 1 : -1];

#endif /* ACTIONCAM_PROTO_H */
