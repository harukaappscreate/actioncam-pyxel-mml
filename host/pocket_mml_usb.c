#include <CommonCrypto/CommonDigest.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <SDL.h>
#include <errno.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "../firmware/proto.h"

#define TARGET_VID 0x0219
#define TARGET_PID 0x3280
#define TARGET_IFACE 4
#define TARGET_EP_IN 0x81
#define TARGET_EP_OUT 0x01
#define USB_TIMEOUT_MS 5000
#define USB_TIMEOUT_EXEC_MS 10000

#define EXPECTED_SDK_SHA256 "8534c6ef3a0c8065602e32e682093171ded07d32ecedef8b08e1ffeebe391b44"
#define CACHE_WB_ADDR       0x0201ca54u
#define ICACHE_INV_ADDR     0x0201ca10u

static const uint8_t EXPECTED_CFG[32] = {
    0x09, 0x02, 0x20, 0x00, 0x01, 0x01, 0x00, 0x80,
    0x32, 0x09, 0x04, 0x04, 0x00, 0x02, 0x08, 0x06,
    0x50, 0x00, 0x07, 0x05, 0x81, 0x02, 0x00, 0x02,
    0x01, 0x07, 0x05, 0x01, 0x02, 0x00, 0x02, 0x01
};

static const uint8_t CDB_INQUIRY[6] = {0x12, 0x00, 0x00, 0x00, 0x24, 0x00};

static const char *PAL_NAMES[PMML_PAL_COUNT] = {"RGB565", "BGR565", "AYUV", "STOCK"};

static volatile sig_atomic_t g_quit = 0;
static struct termios g_orig_termios;
static bool g_termios_active = false;

static void on_signal(int sig) {
  (void)sig;
  g_quit = 1;
}

static void restore_terminal(void) {
  if (g_termios_active) {
    tcsetattr(STDIN_FILENO, TCSANOW, &g_orig_termios);
    g_termios_active = false;
  }
}

static void setup_terminal(void) {
  if (!isatty(STDIN_FILENO)) return;
  if (tcgetattr(STDIN_FILENO, &g_orig_termios) == 0) {
    struct termios raw = g_orig_termios;
    raw.c_lflag &= (tcflag_t)~(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
      g_termios_active = true;
      atexit(restore_terminal);
    }
  }
}

static uint32_t read_le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write_le32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xffu);
  p[1] = (uint8_t)((v >> 8) & 0xffu);
  p[2] = (uint8_t)((v >> 16) & 0xffu);
  p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void sha256_hex(const uint8_t *buf, size_t len, char out[65]) {
  uint8_t digest[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256(buf, (CC_LONG)len, digest);
  for (size_t i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) {
    snprintf(out + i * 2, 3, "%02x", digest[i]);
  }
  out[64] = '\0';
}

static void make_cd_cdb(uint32_t handler, uint32_t addr, uint32_t cb,
                        uint32_t param24, uint8_t cdb[16]) {
  cdb[0] = 0xcd;
  write_le32(cdb + 1, handler);
  write_le32(cdb + 5, addr);
  write_le32(cdb + 9, cb);
  cdb[13] = (uint8_t)(param24 & 0xffu);
  cdb[14] = (uint8_t)((param24 >> 8) & 0xffu);
  cdb[15] = (uint8_t)((param24 >> 16) & 0xffu);
}

static uint64_t now_us(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)(ts.tv_nsec / 1000);
}

static IOReturn find_single_camera_device(IOUSBDeviceInterface320 ***out_dev) {
  *out_dev = NULL;
  CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBDeviceClassName);
  if (!matching) return kIOReturnNoMemory;

  io_iterator_t iter = 0;
  IOReturn kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
  if (kr != kIOReturnSuccess) return kr;

  int match_count = 0;
  IOUSBDeviceInterface320 **found = NULL;
  io_service_t svc;
  while ((svc = IOIteratorNext(iter))) {
    IOCFPlugInInterface **plug = NULL;
    SInt32 score = 0;
    if (IOCreatePlugInInterfaceForService(svc, kIOUSBDeviceUserClientTypeID,
                                          kIOCFPlugInInterfaceID, &plug, &score) == kIOReturnSuccess && plug) {
      IOUSBDeviceInterface320 **dev = NULL;
      if ((*plug)->QueryInterface(plug, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID320),
                                  (LPVOID *)&dev) == S_OK && dev) {
        UInt16 vid = 0, pid = 0;
        (*dev)->GetDeviceVendor(dev, &vid);
        (*dev)->GetDeviceProduct(dev, &pid);
        if (vid == TARGET_VID && pid == TARGET_PID) {
          match_count++;
          if (match_count == 1) found = dev;
          else (*dev)->Release(dev);
        } else {
          (*dev)->Release(dev);
        }
      }
      (*plug)->Release(plug);
    }
    IOObjectRelease(svc);
  }
  IOObjectRelease(iter);

  if (match_count != 1 || !found) {
    if (found) (*found)->Release(found);
    fprintf(stderr, "Expected 1 device %04x:%04x, found %d\n", TARGET_VID, TARGET_PID, match_count);
    return kIOReturnNotFound;
  }

  UInt8 num_cfg = 0;
  (*found)->GetNumberOfConfigurations(found, &num_cfg);
  IOUSBConfigurationDescriptorPtr cfg = NULL;
  kr = (num_cfg >= 1) ? (*found)->GetConfigurationDescriptorPtr(found, 0, &cfg) : kIOReturnBadArgument;
  if (kr != kIOReturnSuccess || !cfg) {
    (*found)->Release(found);
    return kIOReturnError;
  }
  UInt16 total = USBToHostWord(cfg->wTotalLength);
  if (total != sizeof(EXPECTED_CFG) || memcmp(cfg, EXPECTED_CFG, sizeof(EXPECTED_CFG)) != 0) {
    fprintf(stderr, "USB configuration descriptor mismatch\n");
    (*found)->Release(found);
    return kIOReturnBadArgument;
  }
  *out_dev = found;
  return kIOReturnSuccess;
}

static IOReturn open_interface_4(IOUSBDeviceInterface320 **dev, IOUSBInterfaceInterface300 ***out_iface,
                                  UInt8 *out_pipe_in, UInt8 *out_pipe_out) {
  *out_iface = NULL;
  *out_pipe_in = 0;
  *out_pipe_out = 0;

  UInt8 active_cfg = 0;
  if ((*dev)->GetConfiguration(dev, &active_cfg) != kIOReturnSuccess || active_cfg != 1) {
    IOReturn ckr = (*dev)->SetConfiguration(dev, 1);
    if (ckr != kIOReturnSuccess) return ckr;
  }

  IOUSBFindInterfaceRequest req = {
      .bInterfaceClass = kIOUSBFindInterfaceDontCare,
      .bInterfaceSubClass = kIOUSBFindInterfaceDontCare,
      .bInterfaceProtocol = kIOUSBFindInterfaceDontCare,
      .bAlternateSetting = kIOUSBFindInterfaceDontCare
  };
  io_iterator_t iter = 0;
  IOReturn kr = (*dev)->CreateInterfaceIterator(dev, &req, &iter);
  if (kr != kIOReturnSuccess) return kr;

  io_service_t isvc;
  while ((isvc = IOIteratorNext(iter))) {
    IOCFPlugInInterface **plug = NULL;
    SInt32 score = 0;
    if (IOCreatePlugInInterfaceForService(isvc, kIOUSBInterfaceUserClientTypeID,
                                          kIOCFPlugInInterfaceID, &plug, &score) == kIOReturnSuccess && plug) {
      IOUSBInterfaceInterface300 **iface = NULL;
      if ((*plug)->QueryInterface(plug, CFUUIDGetUUIDBytes(kIOUSBInterfaceInterfaceID300),
                                  (LPVOID *)&iface) == S_OK && iface) {
        UInt8 ifnum = 0xff;
        (*iface)->GetInterfaceNumber(iface, &ifnum);
        if (ifnum == TARGET_IFACE) {
          kr = (*iface)->USBInterfaceOpen(iface);
          if (kr != kIOReturnSuccess) {
            (*iface)->Release(iface);
            (*plug)->Release(plug);
            IOObjectRelease(isvc);
            IOObjectRelease(iter);
            return kr;
          }
          UInt8 num_eps = 0;
          (*iface)->GetNumEndpoints(iface, &num_eps);
          for (UInt8 p = 1; p <= num_eps; p++) {
            UInt8 dir = 0, ep_num = 0, xtype = 0, interval = 0;
            UInt16 mps = 0;
            if ((*iface)->GetPipeProperties(iface, p, &dir, &ep_num, &xtype, &mps, &interval) == kIOReturnSuccess) {
              UInt8 ep_addr = (uint8_t)(((dir == kUSBIn) ? 0x80 : 0x00) | (ep_num & 0x0f));
              if (xtype == kUSBBulk && ep_addr == TARGET_EP_IN) *out_pipe_in = p;
              if (xtype == kUSBBulk && ep_addr == TARGET_EP_OUT) *out_pipe_out = p;
            }
          }
          if (*out_pipe_in && *out_pipe_out) {
            *out_iface = iface;
            (*plug)->Release(plug);
            IOObjectRelease(isvc);
            IOObjectRelease(iter);
            return kIOReturnSuccess;
          }
          (*iface)->USBInterfaceClose(iface);
        }
        (*iface)->Release(iface);
      }
      (*plug)->Release(plug);
    }
    IOObjectRelease(isvc);
  }
  IOObjectRelease(iter);
  return kIOReturnNotFound;
}

static int bot_xfer(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in, UInt8 pipe_out,
                    uint32_t *tag_io, bool dir_in, const uint8_t *cdb, uint8_t cdb_len,
                    uint8_t *buf, uint32_t xfer_len, UInt32 timeout_ms) {
  uint32_t tag = ++(*tag_io);
  uint8_t cbw[31];
  memset(cbw, 0, sizeof(cbw));
  write_le32(cbw + 0, 0x43425355u);
  write_le32(cbw + 4, tag);
  write_le32(cbw + 8, xfer_len);
  cbw[12] = dir_in ? 0x80 : 0x00;
  cbw[13] = 0;
  cbw[14] = cdb_len;
  memcpy(cbw + 15, cdb, cdb_len);

  IOReturn kr = (*iface)->WritePipeTO(iface, pipe_out, cbw, sizeof(cbw), timeout_ms, timeout_ms);
  if (kr != kIOReturnSuccess) {
    fprintf(stderr, "\nWritePipeTO(CBW) failed: 0x%x\n", kr);
    return -1;
  }

  if (xfer_len > 0) {
    if (dir_in) {
      uint32_t total = 0;
      while (total < xfer_len) {
        UInt32 want = xfer_len - total;
        kr = (*iface)->ReadPipeTO(iface, pipe_in, buf + total, &want, timeout_ms, timeout_ms);
        if (kr != kIOReturnSuccess) {
          fprintf(stderr, "\nReadPipeTO(IN) failed: 0x%x (total=%u exp=%u)\n", kr, total, xfer_len);
          return -1;
        }
        if (total == 0 && want == 13 && memcmp(buf, "USBS", 4) == 0) {
          fprintf(stderr, "\nEarly CSW without data payload (status=%u)\n", buf[12]);
          return -1;
        }
        if (want == 0) break;
        total += want;
      }
      if (total != xfer_len) {
        fprintf(stderr, "\nShort DATA IN (got=%u exp=%u)\n", total, xfer_len);
        return -1;
      }
    } else {
      kr = (*iface)->WritePipeTO(iface, pipe_out, buf, xfer_len, timeout_ms, timeout_ms);
      if (kr != kIOReturnSuccess) {
        fprintf(stderr, "\nWritePipeTO(OUT) failed: 0x%x\n", kr);
        return -1;
      }
    }
  }

  uint8_t csw[13];
  UInt32 csw_len = sizeof(csw);
  kr = (*iface)->ReadPipeTO(iface, pipe_in, csw, &csw_len, timeout_ms, timeout_ms);
  if (kr != kIOReturnSuccess || csw_len != 13) {
    fprintf(stderr, "\nReadPipeTO(CSW) failed: 0x%x (len=%u)\n", kr, (unsigned)csw_len);
    return -1;
  }
  if (read_le32(csw) != 0x53425355u || read_le32(csw + 4) != tag || csw[12] != 0 || read_le32(csw + 8) != 0) {
    fprintf(stderr, "\nCSW error: status=%u residue=%u\n", csw[12], read_le32(csw + 8));
    return -1;
  }
  return 0;
}

static uint8_t *read_file_alloc(const char *path, size_t max_len, size_t *out_len) {
  FILE *f = fopen(path, "rb");
  if (!f) { perror(path); return NULL; }
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
  long sz = ftell(f);
  rewind(f);
  if (sz <= 0 || (size_t)sz > max_len) {
    fprintf(stderr, "File size invalid (%ld B, max %zu B): %s\n", sz, max_len, path);
    fclose(f);
    return NULL;
  }
  uint8_t *buf = malloc((size_t)sz);
  if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
    fclose(f); free(buf); return NULL;
  }
  fclose(f);
  *out_len = (size_t)sz;
  return buf;
}

static int verify_camera_identity(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in,
                                  UInt8 pipe_out, uint32_t *tag) {
  uint8_t inq[36];
  if (bot_xfer(iface, pipe_in, pipe_out, tag, true, CDB_INQUIRY, sizeof(CDB_INQUIRY),
               inq, sizeof(inq), USB_TIMEOUT_MS) != 0) {
    return -1;
  }
  printf("SCSI INQUIRY: vendor='%.8s' product='%.16s' rev='%.4s'\n", inq + 8, inq + 16, inq + 32);
  if (memcmp(inq + 8, "Buildwin", 8) != 0 ||
      memcmp(inq + 16, "Media-Player", 12) != 0 ||
      memcmp(inq + 32, "1.00", 4) != 0) {
    fprintf(stderr, "SCSI identity guard mismatch.\n");
    return -1;
  }

  uint8_t cdb[16], tbl[512];
  make_cd_cdb(0x118u, 0x100u, 0xffffffffu, 0xffffffu, cdb);
  if (bot_xfer(iface, pipe_in, pipe_out, tag, true, cdb, 16, tbl, sizeof(tbl), USB_TIMEOUT_MS) != 0) {
    return -1;
  }
  char hash[65];
  sha256_hex(tbl, sizeof(tbl), hash);
  printf("SDK table SHA256=%s\n", hash);
  if (strcmp(hash, EXPECTED_SDK_SHA256) != 0) {
    fprintf(stderr, "Firmware fingerprint mismatch! Expected %s\n", EXPECTED_SDK_SHA256);
    return -1;
  }
  return 0;
}

static int upload_and_verify_code(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in,
                                  UInt8 pipe_out, uint32_t *tag, uint32_t load_addr,
                                  const uint8_t *payload, size_t len) {
  if (load_addr < PMML_SAFE_START || len == 0 || load_addr + len > PMML_SAFE_END) {
    fprintf(stderr, "Code upload 0x%08x (%zu B) outside safe window 0x%08x..0x%08x\n",
            load_addr, len, PMML_SAFE_START, PMML_SAFE_END);
    return -1;
  }
  uint8_t cdb[16];
  for (size_t off = 0; off < len; off += 512) {
    uint32_t chunk = (len - off > 512) ? 512u : (uint32_t)(len - off);
    make_cd_cdb(0x110u, load_addr + (uint32_t)off, CACHE_WB_ADDR, 0u, cdb);
    if (bot_xfer(iface, pipe_in, pipe_out, tag, false, cdb, 16,
                 (uint8_t *)(payload + off), chunk, USB_TIMEOUT_MS) != 0) {
      return -1;
    }
  }
  uint8_t *rb = malloc(len);
  if (!rb) return -1;
  for (size_t off = 0; off < len; off += 512) {
    uint32_t chunk = (len - off > 512) ? 512u : (uint32_t)(len - off);
    make_cd_cdb(0x118u, load_addr + (uint32_t)off, 0xffffffffu, 0u, cdb);
    if (bot_xfer(iface, pipe_in, pipe_out, tag, true, cdb, 16, rb + off, chunk, USB_TIMEOUT_MS) != 0) {
      free(rb);
      return -1;
    }
  }
  int cmp = memcmp(rb, payload, len);
  free(rb);
  if (cmp != 0) {
    fprintf(stderr, "Readback verification mismatch!\n");
    return -1;
  }
  uint8_t dummy[4];
  make_cd_cdb(0x118u, PMML_SCRATCH_ADDR, ICACHE_INV_ADDR, 0u, cdb);
  if (bot_xfer(iface, pipe_in, pipe_out, tag, true, cdb, 16, dummy, 4, USB_TIMEOUT_MS) != 0) {
    return -1;
  }
  return 0;
}

static int upload_song_data(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in, UInt8 pipe_out,
                            uint32_t *tag, uint32_t song_addr, uint32_t song_cap,
                            const uint8_t *data, size_t len) {
  if (song_addr < 0x020e0000u || len == 0 || len > song_cap || song_addr + len > 0x021a0000u) {
    fprintf(stderr, "Song upload invalid: addr=0x%08x len=%zu cap=%u\n", song_addr, len, song_cap);
    return -1;
  }
  uint8_t cdb[16];
  for (size_t off = 0; off < len; off += 4096) {
    uint32_t chunk = (len - off > 4096) ? 4096u : (uint32_t)(len - off);
    make_cd_cdb(0x110u, song_addr + (uint32_t)off, CACHE_WB_ADDR, 0u, cdb);
    if (bot_xfer(iface, pipe_in, pipe_out, tag, false, cdb, 16,
                 (uint8_t *)(data + off), chunk, USB_TIMEOUT_MS) != 0) {
      return -1;
    }
  }
  return 0;
}

static int exec_cam(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in, UInt8 pipe_out,
                    uint32_t *tag, uint32_t op, uint32_t arg20, void *out_buf, uint32_t out_len) {
  uint8_t cdb[16];
  make_cd_cdb(0x118u, PMML_SCRATCH_ADDR, PMML_LOAD_ADDR, pmml_pack_param24(op, arg20), cdb);
  return bot_xfer(iface, pipe_in, pipe_out, tag, true, cdb, 16,
                  (uint8_t *)out_buf, out_len, USB_TIMEOUT_EXEC_MS);
}

typedef struct {
  bool is_pmml;
  const char *name;
  uint8_t *data;
  size_t len;
  uint32_t builtin_idx;
} PlaylistItem;

static bool resolve_default_synth(char *buf, size_t cap) {
  uint32_t len = (uint32_t)cap;
  char exe[1024];
  if (_NSGetExecutablePath(exe, &len) == 0) {
    char *slash = strrchr(exe, '/');
    if (slash) {
      *slash = '\0';
      snprintf(buf, cap, "%s/cam_synth.bin", exe);
      if (access(buf, R_OK) == 0) return true;
    }
  }
  snprintf(buf, cap, "out/cam_synth.bin");
  return access(buf, R_OK) == 0;
}

static void print_usage(const char *prog) {
  printf("Usage: %s [options] [song1.pmml ...]\n"
         "Options:\n"
         "  --check                 Check camera USB descriptor without sudo\n"
         "  --rate <16000|22050|32000>  Sample rate in Hz (default 22050)\n"
         "  --mac-audio             Also play PCM on Mac speakers (default: camera speaker only)\n"
         "  --synth <cam_synth.bin> Override OR1K payload path\n"
         "  -h, --help              Show this help\n", prog);
}

static void queue_step_audio(SDL_AudioDeviceID dev, const PmmlStepHeader *hdr,
                             const uint8_t *pkt, uint32_t vol_pct, bool mac_audio) {
  int16_t pcm[PMML_STEP_SAMPLES];
  uint32_t n = hdr->sample_count;
  if (n > PMML_STEP_SAMPLES) n = PMML_STEP_SAMPLES;
  if (mac_audio) {
    const uint8_t *raw = pkt + sizeof(PmmlStepHeader);
    for (uint32_t i = 0; i < n; i++) {
      int16_t s = (int16_t)((uint16_t)raw[i * 2] | ((uint16_t)raw[i * 2 + 1] << 8));
      pcm[i] = (int16_t)(((int32_t)s * (int32_t)vol_pct) / 100);
    }
  } else {
    memset(pcm, 0, n * sizeof(int16_t));
  }
  SDL_QueueAudio(dev, pcm, n * sizeof(int16_t));
}

static int load_track(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in, UInt8 pipe_out,
                      uint32_t *tag, SDL_AudioDeviceID dev,
                      const PmmlInitReply *init_rep, const PlaylistItem *item,
                      uint32_t vol_pct, bool mac_audio, PmmlLoadReply *out_rep) {
  SDL_PauseAudioDevice(dev, 1);
  SDL_ClearQueuedAudio(dev);

  if (item->is_pmml) {
    printf("\nUploading '%s' (%zu B) -> 0x%08x...\n", item->name, item->len, init_rep->song_buf_addr);
    if (upload_song_data(iface, pipe_in, pipe_out, tag,
                         init_rep->song_buf_addr, init_rep->song_buf_cap,
                         item->data, item->len) != 0) {
      return -1;
    }
    if (exec_cam(iface, pipe_in, pipe_out, tag, PMML_OP_LOAD_PMML,
                 (uint32_t)item->len, out_rep, sizeof(*out_rep)) != 0) {
      return -1;
    }
  } else {
    if (exec_cam(iface, pipe_in, pipe_out, tag, PMML_OP_LOAD_BUILTIN,
                 item->builtin_idx, out_rep, sizeof(*out_rep)) != 0) {
      return -1;
    }
  }

  if (out_rep->magic != PMML_MAGIC_LOAD || !out_rep->ok) {
    fprintf(stderr, "Camera failed to load track '%s' (magic=0x%08x ok=%u)\n",
            item->name, out_rep->magic, out_rep->ok);
    return -1;
  }

  char title[21];
  for (int i = 0; i < 5; i++) write_le32((uint8_t *)title + i * 4, out_rep->title_words[i]);
  title[20] = '\0';
  printf("Playing: %-20s  (%u ch, %u.%us)\n", title, out_rep->ch_count,
         out_rep->dur_ms / 1000u, (out_rep->dur_ms % 1000u) / 100u);

  /* Pre-buffer 4 audio chunks before unpausing SDL pacing */
  uint8_t pkt[PMML_STEP_BYTES];
  for (int k = 0; k < 4 && !g_quit; k++) {
    uint32_t arg = ((vol_pct & PMML_STEP_VOL_MASK) << PMML_STEP_VOL_SHIFT) |
                   ((k == 3) ? PMML_STEP_REDRAW : 0u);
    if (exec_cam(iface, pipe_in, pipe_out, tag, PMML_OP_STEP, arg, pkt, sizeof(pkt)) != 0) {
      return -1;
    }
    const PmmlStepHeader *hdr = (const PmmlStepHeader *)pkt;
    if (hdr->magic != PMML_MAGIC_STEP) {
      fprintf(stderr, "Unexpected STEP magic 0x%08x\n", hdr->magic);
      return -1;
    }
    queue_step_audio(dev, hdr, pkt, vol_pct, mac_audio);
  }
  SDL_PauseAudioDevice(dev, 0);
  return 0;
}

static int poll_stdin_action(bool *t_pause, bool *t_scope, bool *t_restart,
                             bool *t_spk, bool *t_mac_audio,
                             bool *cycle_pal, int *track_delta, int *vol_delta) {
  uint8_t ch;
  ssize_t n;
  while ((n = read(STDIN_FILENO, &ch, 1)) == 1) {
    if (ch == 0x1bu) {
      uint8_t seq[2];
      if (read(STDIN_FILENO, &seq[0], 1) == 1 && seq[0] == '[' &&
          read(STDIN_FILENO, &seq[1], 1) == 1) {
        if (seq[1] == 'C') *track_delta = +1;
        else if (seq[1] == 'D') *track_delta = -1;
      }
      continue;
    }
    switch (ch) {
      case ' ': *t_pause = true; break;
      case 'n': case 'N': *track_delta = +1; break;
      case 'p': case 'P': *track_delta = -1; break;
      case 'v': case 'V': *t_scope = true; break;
      case 'r': case 'R': *t_restart = true; break;
      case 's': case 'S': *t_spk = true; break;
      case 'm': case 'M': *t_mac_audio = true; break;
      case 'c': case 'C': *cycle_pal = true; break;
      case '+': case '=': *vol_delta += 5; break;
      case '-': case '_': *vol_delta -= 5; break;
      case 'q': case 'Q': return 1;
      default: break;
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  bool check_only = false;
  bool mac_audio = false;
  uint32_t sample_rate = 22050u;
  char synth_path[1024] = {0};
  const char *pmml_args[64];
  int pmml_arg_cnt = 0;

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      print_usage(argv[0]);
      return 0;
    } else if (strcmp(argv[i], "--check") == 0) {
      check_only = true;
    } else if (strcmp(argv[i], "--mac-audio") == 0) {
      mac_audio = true;
    } else if (strcmp(argv[i], "--rate") == 0 && i + 1 < argc) {
      sample_rate = (uint32_t)strtoul(argv[++i], NULL, 10);
      if (sample_rate != 16000u && sample_rate != 22050u && sample_rate != 32000u) {
        fprintf(stderr, "Unsupported rate %u (use 16000, 22050, or 32000)\n", sample_rate);
        return 2;
      }
    } else if (strcmp(argv[i], "--synth") == 0 && i + 1 < argc) {
      snprintf(synth_path, sizeof(synth_path), "%s", argv[++i]);
    } else if (argv[i][0] == '-') {
      fprintf(stderr, "Unknown option: %s\n", argv[i]);
      return 2;
    } else if (pmml_arg_cnt < 64) {
      pmml_args[pmml_arg_cnt++] = argv[i];
    }
  }

  IOUSBDeviceInterface320 **dev = NULL;
  if (find_single_camera_device(&dev) != kIOReturnSuccess) return 1;
  printf("Matched USB device %04x:%04x with exact Variant-A config descriptor.\n",
         TARGET_VID, TARGET_PID);

  if (check_only) {
    printf("USB check OK (euid=%u).\n", (unsigned)geteuid());
    (*dev)->Release(dev);
    return 0;
  }

  if (geteuid() != 0) {
    fprintf(stderr, "Root privileges (sudo) required to detach IOUSBMassStorageDriver.\n");
    fprintf(stderr, "Tip: unmount camera card first (e.g. diskutil unmountDisk /dev/disk4).\n");
    (*dev)->Release(dev);
    return 1;
  }

  if (synth_path[0] == '\0' && !resolve_default_synth(synth_path, sizeof(synth_path))) {
    fprintf(stderr, "Could not locate cam_synth.bin; pass --synth <path>.\n");
    (*dev)->Release(dev);
    return 1;
  }

  size_t synth_len = 0;
  uint8_t *synth_buf = read_file_alloc(synth_path, 131072u, &synth_len);
  if (!synth_buf) {
    (*dev)->Release(dev);
    return 1;
  }

  PlaylistItem playlist[66];
  int playlist_cnt = 0;
  for (int i = 0; i < pmml_arg_cnt; i++) {
    size_t flen = 0;
    uint8_t *fbuf = read_file_alloc(pmml_args[i], 780000u, &flen);
    if (!fbuf) {
      for (int j = 0; j < playlist_cnt; j++) free(playlist[j].data);
      free(synth_buf);
      (*dev)->Release(dev);
      return 1;
    }
    const char *base = strrchr(pmml_args[i], '/');
    playlist[playlist_cnt].is_pmml = true;
    playlist[playlist_cnt].name = base ? (base + 1) : pmml_args[i];
    playlist[playlist_cnt].data = fbuf;
    playlist[playlist_cnt].len = flen;
    playlist[playlist_cnt].builtin_idx = 0u;
    playlist_cnt++;
  }
  playlist[playlist_cnt++] = (PlaylistItem){false, "NEON DRIFT (builtin)", NULL, 0, 0u};
  playlist[playlist_cnt++] = (PlaylistItem){false, "SKYLINE PULSE (builtin)", NULL, 0, 1u};

  printf("Capturing USB device (make sure any mounted camera SD card was unmounted)...\n");
  IOReturn kr = (*dev)->USBDeviceReEnumerate(dev, kUSBReEnumerateCaptureDeviceMask);
  (*dev)->Release(dev);
  dev = NULL;
  if (kr != kIOReturnSuccess) {
    fprintf(stderr, "USBDeviceReEnumerate(capture) failed: 0x%x\n", kr);
    for (int j = 0; j < playlist_cnt; j++) free(playlist[j].data);
    free(synth_buf);
    return 1;
  }
  usleep(500000);

  bool opened = false;
  for (int attempt = 0; attempt < 15; attempt++) {
    if (find_single_camera_device(&dev) == kIOReturnSuccess) {
      kr = (*dev)->USBDeviceOpenSeize(dev);
      if (kr != kIOReturnSuccess) kr = (*dev)->USBDeviceOpen(dev);
      if (kr == kIOReturnSuccess) { opened = true; break; }
      (*dev)->Release(dev);
      dev = NULL;
    }
    usleep(300000);
  }
  if (!opened || !dev) {
    fprintf(stderr, "Failed to re-open captured camera.\n");
    for (int j = 0; j < playlist_cnt; j++) free(playlist[j].data);
    free(synth_buf);
    return 1;
  }

  IOUSBInterfaceInterface300 **iface = NULL;
  UInt8 pipe_in = 0, pipe_out = 0;
  int exit_code = 1;
  SDL_AudioDeviceID audio_dev = 0;

  if (open_interface_4(dev, &iface, &pipe_in, &pipe_out) != kIOReturnSuccess) goto cleanup;

  uint32_t tag = 0;
  if (verify_camera_identity(iface, pipe_in, pipe_out, &tag) != 0) goto cleanup;

  printf("Uploading %zu B -> 0x%08x...\n", synth_len, PMML_LOAD_ADDR);
  if (upload_and_verify_code(iface, pipe_in, pipe_out, &tag,
                             PMML_LOAD_ADDR, synth_buf, synth_len) != 0) {
    goto cleanup;
  }

  PmmlInitReply init_rep;
  if (exec_cam(iface, pipe_in, pipe_out, &tag, PMML_OP_INIT, sample_rate,
               &init_rep, sizeof(init_rep)) != 0) {
    goto cleanup;
  }
  if (init_rep.magic != PMML_MAGIC_INIT) {
    fprintf(stderr, "Unexpected INIT magic: 0x%08x\n", init_rep.magic);
    goto cleanup;
  }

  printf("ActionCam Synth INIT OK: rate=%u Hz song_buf=0x%08x (%u B) pal=%s osd=0x%08x dac_rc=%d\n",
         init_rep.sample_rate, init_rep.song_buf_addr, init_rep.song_buf_cap,
         PAL_NAMES[init_rep.pal_mode % PMML_PAL_COUNT], init_rep.osd_fb, (int32_t)init_rep.dac_rc);

  for (int i = 0; i < playlist_cnt; i++) {
    if (playlist[i].is_pmml && playlist[i].len > init_rep.song_buf_cap) {
      fprintf(stderr, "File '%s' (%zu B) exceeds camera song buffer (%u B)\n",
              playlist[i].name, playlist[i].len, init_rep.song_buf_cap);
      goto cleanup_cam;
    }
  }

  if (SDL_Init(SDL_INIT_AUDIO) != 0) {
    fprintf(stderr, "SDL_Init(AUDIO) failed: %s\n", SDL_GetError());
    goto cleanup_cam;
  }
  SDL_AudioSpec want, have;
  SDL_zero(want);
  want.freq = (int)init_rep.sample_rate;
  want.format = AUDIO_S16LSB;
  want.channels = 1;
  want.samples = 512;
  audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
  if (!audio_dev) {
    fprintf(stderr, "SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
    goto cleanup_cam;
  }

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  setup_terminal();

  printf("\nControls:\n"
         "  Mac Keys   : [Space]=Pause  [n/Right]=Next  [p/Left]=Prev  [v]=View  [c]=Palette\n"
         "               [s]=CamSpk   [m]=MacAudio      [r]=Restart    [+/-]=Vol [q]=Quit\n"
         "  Cam Buttons: [0x19]=Pause   [0x1a]=Next     [0x1b]=View    [0x1e(PWR)]=Quit\n\n");

  uint32_t vol_pct = 85u;
  uint32_t pal_mode = init_rep.pal_mode % PMML_PAL_COUNT;
  int cur_idx = 0;
  PmmlLoadReply load_rep;
  if (load_track(iface, pipe_in, pipe_out, &tag, audio_dev, &init_rep,
                 &playlist[cur_idx], vol_pct, mac_audio, &load_rep) != 0) {
    goto cleanup_cam;
  }

  uint32_t target_buf_bytes = (init_rep.sample_rate * 2u * 420u) / 1000u;
  uint32_t four_chunks = PMML_STEP_SAMPLES * 2u * 4u;
  if (target_buf_bytes < four_chunks) target_buf_bytes = four_chunks;
  uint32_t lcd_safe_bytes = (init_rep.sample_rate * 2u * 250u) / 1000u;

  uint64_t last_lcd_us = now_us();
  uint64_t last_status_us = 0u;
  double last_aud_ms = 0.0;
  double last_lcd_ms = 0.0;
  uint8_t pkt[PMML_STEP_BYTES];

  while (!g_quit) {
    bool t_pause = false, t_scope = false, t_restart = false;
    bool t_spk = false, t_mac_audio = false, cycle_pal = false;
    int track_delta = 0, vol_delta = 0;
    if (poll_stdin_action(&t_pause, &t_scope, &t_restart, &t_spk, &t_mac_audio,
                          &cycle_pal, &track_delta, &vol_delta) != 0) {
      break;
    }
    if (t_mac_audio) {
      mac_audio = !mac_audio;
      printf("\nMac SDL Audio -> %s\n", mac_audio ? "ON" : "OFF");
    }
    if (vol_delta != 0) {
      int nv = (int)vol_pct + vol_delta;
      if (nv < 5) nv = 5;
      if (nv > 100) nv = 100;
      vol_pct = (uint32_t)nv;
    }
    if (cycle_pal) {
      pal_mode = (pal_mode + 1u) % PMML_PAL_COUNT;
      uint8_t pr[64];
      if (exec_cam(iface, pipe_in, pipe_out, &tag, PMML_OP_PAL_MODE, pal_mode, pr, sizeof(pr)) != 0) break;
      printf("\nPalette -> %s\n", PAL_NAMES[pal_mode]);
    }
    if (track_delta != 0) {
      cur_idx = (cur_idx + track_delta + playlist_cnt) % playlist_cnt;
      if (load_track(iface, pipe_in, pipe_out, &tag, audio_dev, &init_rep,
                     &playlist[cur_idx], vol_pct, mac_audio, &load_rep) != 0) {
        break;
      }
      last_lcd_us = now_us();
      continue;
    }

    uint32_t queued = SDL_GetQueuedAudioSize(audio_dev);
    if (queued >= target_buf_bytes && !t_pause && !t_scope && !t_restart && !t_spk) {
      usleep(4000);
      continue;
    }

    uint64_t t0 = now_us();
    bool redraw = t_pause || t_scope || t_restart || t_spk ||
                  (queued >= lcd_safe_bytes && (t0 - last_lcd_us >= 110000ull));
    uint32_t arg = ((vol_pct & PMML_STEP_VOL_MASK) << PMML_STEP_VOL_SHIFT) |
                   (redraw ? PMML_STEP_REDRAW : 0u) |
                   (t_pause ? PMML_STEP_TOGGLE_PAUSE : 0u) |
                   (t_scope ? PMML_STEP_TOGGLE_SCOPE : 0u) |
                   (t_restart ? PMML_STEP_RESTART : 0u) |
                   (t_spk ? PMML_STEP_TOGGLE_SPK : 0u);

    if (exec_cam(iface, pipe_in, pipe_out, &tag, PMML_OP_STEP, arg, pkt, sizeof(pkt)) != 0) {
      break;
    }
    uint64_t dt_us = now_us() - t0;
    if (redraw) {
      last_lcd_ms = (double)dt_us / 1000.0;
      last_lcd_us = now_us();
    } else {
      last_aud_ms = (double)dt_us / 1000.0;
    }

    const PmmlStepHeader *hdr = (const PmmlStepHeader *)pkt;
    if (hdr->magic != PMML_MAGIC_STEP) {
      fprintf(stderr, "\nUnexpected STEP magic: 0x%08x\n", hdr->magic);
      break;
    }

    if (hdr->key_edge != 0u) {
      printf("\n[CAM BTN] key_id=0x%02x adc=%u\n", hdr->key_edge, hdr->adc_raw);
      if (hdr->key_edge == 0x1eu) {
        g_quit = 1;
        break;
      } else if (hdr->key_edge == 0x19u) {
        uint8_t tmp[PMML_STEP_BYTES];
        uint32_t ta = ((vol_pct & PMML_STEP_VOL_MASK) << PMML_STEP_VOL_SHIFT) |
                      PMML_STEP_TOGGLE_PAUSE | PMML_STEP_REDRAW;
        if (exec_cam(iface, pipe_in, pipe_out, &tag, PMML_OP_STEP, ta, tmp, sizeof(tmp)) != 0) break;
      } else if (hdr->key_edge == 0x1au) {
        cur_idx = (cur_idx + 1) % playlist_cnt;
        if (load_track(iface, pipe_in, pipe_out, &tag, audio_dev, &init_rep,
                       &playlist[cur_idx], vol_pct, mac_audio, &load_rep) != 0) {
          break;
        }
        last_lcd_us = now_us();
        continue;
      } else if (hdr->key_edge == 0x1bu) {
        uint8_t tmp[PMML_STEP_BYTES];
        uint32_t ta = ((vol_pct & PMML_STEP_VOL_MASK) << PMML_STEP_VOL_SHIFT) |
                      PMML_STEP_TOGGLE_SCOPE | PMML_STEP_REDRAW;
        if (exec_cam(iface, pipe_in, pipe_out, &tag, PMML_OP_STEP, ta, tmp, sizeof(tmp)) != 0) break;
      }
    }

    queue_step_audio(audio_dev, hdr, pkt, vol_pct, mac_audio);

    if (t0 - last_status_us >= 250000ull) {
      last_status_us = t0;
      uint32_t el = hdr->elapsed_ms / 1000u;
      uint32_t du = hdr->dur_ms / 1000u;
      uint32_t q_after_ms = ((queued + hdr->sample_count * 2u) * 1000u) / (init_rep.sample_rate * 2u);
      printf("\r[%s] %02u:%02u/%02u:%02u  %s  SPK:%s MAC:%s IRQ:%u RST:%u  VOL:%3u%% PAL:%-6s AUD:%4.1fms LCD:%4.1fms Q:%3ums   ",
             hdr->playing ? "PLAY " : "PAUSE",
             el / 60u, el % 60u, du / 60u, du % 60u,
             hdr->full_scope ? "SCOPE  " : "TRACKER",
             hdr->spk_on ? "ON " : "OFF",
             mac_audio ? "ON " : "OFF",
             hdr->dac_irq_count,
             hdr->reserved,
             vol_pct, PAL_NAMES[hdr->pal_mode % PMML_PAL_COUNT],
             last_aud_ms, last_lcd_ms, (unsigned)q_after_ms);
      fflush(stdout);
    }
  }

  printf("\nShutting down...\n");
  exit_code = 0;

cleanup_cam:
  {
    uint8_t shut[64];
    (void)exec_cam(iface, pipe_in, pipe_out, &tag, PMML_OP_SHUTDOWN, 0u, shut, sizeof(shut));
  }

cleanup:
  restore_terminal();
  if (audio_dev) {
    SDL_PauseAudioDevice(audio_dev, 1);
    SDL_CloseAudioDevice(audio_dev);
  }
  SDL_Quit();
  if (iface) {
    (*iface)->USBInterfaceClose(iface);
    (*iface)->Release(iface);
  }
  if (dev) {
    (*dev)->USBDeviceClose(dev);
    IOReturn rkr = (*dev)->USBDeviceReEnumerate(dev, kUSBReEnumerateReleaseDeviceMask);
    if (rkr != kIOReturnSuccess) {
      printf("Note: USB release returned 0x%x; replug USB cable if storage does not remount.\n", rkr);
    }
    (*dev)->Release(dev);
  }
  for (int j = 0; j < playlist_cnt; j++) free(playlist[j].data);
  free(synth_buf);
  return exit_code;
}
