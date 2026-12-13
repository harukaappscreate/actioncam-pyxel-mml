#include <CommonCrypto/CommonDigest.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <errno.h>
#include <libgen.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TARGET_VID 0x0219
#define TARGET_PID 0x3280
#define TARGET_IFACE 4
#define TARGET_EP_IN 0x81
#define TARGET_EP_OUT 0x01
#define USB_TIMEOUT_MS 10000

#define FUNC_UPLOAD_MEM 0x00000110u
#define FUNC_READ_MEM   0x00000118u
#define ADDR_STUB       0x02100000u
#define ADDR_RDID_STUB  0x02100000u
#define ADDR_READ_STUB  0x02100024u
#define ADDR_SCRATCH    0x02101000u
#define ADDR_DCACHE_WB  0x0201ca54u
#define NO_CALLBACK     0xffffffffu
#define FLASH_CHUNK     4096u

#define DEFAULT_OUT_PATH "backup/spi_flash_backup.bin"

static const uint8_t EXPECTED_CFG[32] = {
    0x09, 0x02, 0x20, 0x00, 0x01, 0x01, 0x00, 0x80,
    0x32, 0x09, 0x04, 0x04, 0x00, 0x02, 0x08, 0x06,
    0x50, 0x00, 0x07, 0x05, 0x81, 0x02, 0x00, 0x02,
    0x01, 0x07, 0x05, 0x01, 0x02, 0x00, 0x02, 0x01
};

static const char *EXPECTED_SDK_TABLE_SHA256 =
    "8534c6ef3a0c8065602e32e682093171ded07d32ecedef8b08e1ffeebe391b44";

static const uint8_t CDB_INQUIRY[6] = {0x12, 0x00, 0x00, 0x00, 0x24, 0x00};
static const uint8_t CDB_SDK_TABLE[16] = {
    0xcd, 0x18, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
    0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

/* Strictly read-only OR1K trampoline (64 bytes, calls hal_spiFlashReadID / hal_spiFlashRead only). */
static const uint32_t STUB_WORDS[16] = {
    0xd7e14ffcu, 0xd7e11ff8u, 0x9c21fff8u, 0x07fcb8c8u,
    0x84610000u, 0xd4035800u, 0x85210004u, 0x9c210008u,
    0x44004800u, 0xa8c30000u, 0xa8650000u, 0xa8a40000u,
    0xa8860000u, 0x03fcb922u, 0x15000000u, 0x15000000u
};

static void sha256_hex(const uint8_t *buf, size_t len, char out[65]) {
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(buf, (CC_LONG)len, digest);
    for (size_t i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) {
        snprintf(out + i * 2, 3, "%02x", digest[i]);
    }
    out[64] = '\0';
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

static void make_cd_cdb(uint32_t func, uint32_t buf_addr, uint32_t cb_addr,
                        uint32_t extra24, uint8_t cdb[16]) {
    cdb[0] = 0xcd;
    write_le32(cdb + 1, func);
    write_le32(cdb + 5, buf_addr);
    write_le32(cdb + 9, cb_addr);
    cdb[13] = (uint8_t)(extra24 & 0xff);
    cdb[14] = (uint8_t)((extra24 >> 8) & 0xff);
    cdb[15] = (uint8_t)((extra24 >> 16) & 0xff);
}

static IOReturn find_single_camera_device(IOUSBDeviceInterface320 ***out_dev, bool verify_cfg) {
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
        fprintf(stderr, "Expected exactly 1 device %04x:%04x, found %d\n",
                TARGET_VID, TARGET_PID, match_count);
        return kIOReturnNotFound;
    }

    if (verify_cfg) {
        UInt8 num_cfg = 0;
        (*found)->GetNumberOfConfigurations(found, &num_cfg);
        IOUSBConfigurationDescriptorPtr cfg = NULL;
        kr = (num_cfg >= 1) ? (*found)->GetConfigurationDescriptorPtr(found, 0, &cfg) : kIOReturnBadArgument;
        if (kr != kIOReturnSuccess || !cfg) {
            fprintf(stderr, "Failed to get config descriptor: 0x%x\n", kr);
            (*found)->Release(found);
            return (kr != kIOReturnSuccess) ? kr : kIOReturnError;
        }
        UInt16 total = USBToHostWord(cfg->wTotalLength);
        if (total != sizeof(EXPECTED_CFG) || memcmp(cfg, EXPECTED_CFG, sizeof(EXPECTED_CFG)) != 0) {
            fprintf(stderr, "USB configuration descriptor mismatch (total=%u)\n", total);
            (*found)->Release(found);
            return kIOReturnBadArgument;
        }
    }
    *out_dev = found;
    return kIOReturnSuccess;
}

static IOReturn open_interface_4(IOUSBDeviceInterface320 **dev,
                                  IOUSBInterfaceInterface300 ***out_iface,
                                  UInt8 *out_pipe_in, UInt8 *out_pipe_out) {
    *out_iface = NULL;
    *out_pipe_in = 0;
    *out_pipe_out = 0;

    UInt8 active_cfg = 0;
    if ((*dev)->GetConfiguration(dev, &active_cfg) != kIOReturnSuccess || active_cfg != 1) {
        IOReturn ckr = (*dev)->SetConfiguration(dev, 1);
        if (ckr != kIOReturnSuccess) {
            fprintf(stderr, "SetConfiguration(1) failed: 0x%x\n", ckr);
            return ckr;
        }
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
                        fprintf(stderr, "USBInterfaceOpen(if=%u) failed: 0x%x\n", ifnum, kr);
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
                    if (*out_pipe_in == 0 || *out_pipe_out == 0) {
                        (*iface)->USBInterfaceClose(iface);
                        (*iface)->Release(iface);
                        (*plug)->Release(plug);
                        IOObjectRelease(isvc);
                        IOObjectRelease(iter);
                        return kIOReturnNotFound;
                    }
                    *out_iface = iface;
                    (*plug)->Release(plug);
                    IOObjectRelease(isvc);
                    IOObjectRelease(iter);
                    return kIOReturnSuccess;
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

static int scsi_xfer(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in, UInt8 pipe_out,
                     uint32_t *tag_io, bool dir_in,
                     const uint8_t *cdb, uint8_t cdb_len,
                     uint8_t *buf, uint32_t xfer_len) {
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

    IOReturn kr = (*iface)->WritePipeTO(iface, pipe_out, cbw, sizeof(cbw),
                                        USB_TIMEOUT_MS, USB_TIMEOUT_MS);
    if (kr != kIOReturnSuccess) {
        fprintf(stderr, "WritePipeTO(CBW) failed: 0x%x\n", kr);
        return -1;
    }

    if (xfer_len > 0) {
        if (dir_in) {
            uint32_t total = 0;
            while (total < xfer_len) {
                UInt32 want = xfer_len - total;
                kr = (*iface)->ReadPipeTO(iface, pipe_in, buf + total, &want,
                                          USB_TIMEOUT_MS, USB_TIMEOUT_MS);
                if (kr != kIOReturnSuccess) {
                    fprintf(stderr, "ReadPipeTO(DATA) failed: 0x%x (total=%u)\n", kr, total);
                    return -1;
                }
                if (total == 0 && want == 13 && memcmp(buf, "USBS", 4) == 0) {
                    fprintf(stderr, "Early CSW without data payload (status=%u)\n", buf[12]);
                    return -1;
                }
                if (want == 0) break;
                total += want;
            }
            if (total != xfer_len) {
                fprintf(stderr, "Short DATA IN: got=%u expected=%u\n", total, xfer_len);
                return -1;
            }
        } else {
            kr = (*iface)->WritePipeTO(iface, pipe_out, buf, xfer_len,
                                       USB_TIMEOUT_MS, USB_TIMEOUT_MS);
            if (kr != kIOReturnSuccess) {
                fprintf(stderr, "WritePipeTO(DATA) failed: 0x%x\n", kr);
                return -1;
            }
        }
    }

    uint8_t csw[13];
    UInt32 csw_len = sizeof(csw);
    kr = (*iface)->ReadPipeTO(iface, pipe_in, csw, &csw_len, USB_TIMEOUT_MS, USB_TIMEOUT_MS);
    if (kr != kIOReturnSuccess || csw_len != 13) {
        fprintf(stderr, "ReadPipeTO(CSW) failed: 0x%x (len=%u)\n", kr, (unsigned)csw_len);
        return -1;
    }
    if (read_le32(csw) != 0x53425355u || read_le32(csw + 4) != tag ||
        csw[12] != 0 || read_le32(csw + 8) != 0) {
        fprintf(stderr, "CSW error: magic=0x%08x tag=%u/%u status=%u residue=%u\n",
                read_le32(csw), read_le32(csw + 4), tag, csw[12], read_le32(csw + 8));
        return -1;
    }
    return 0;
}

static int read_flash_pass(IOUSBInterfaceInterface300 **iface, UInt8 pipe_in, UInt8 pipe_out,
                           uint32_t *tag_io, uint8_t *dst, uint32_t flash_size, const char *label) {
    for (uint32_t off = 0; off < flash_size; off += FLASH_CHUNK) {
        uint32_t chunk = (flash_size - off < FLASH_CHUNK) ? (flash_size - off) : FLASH_CHUNK;
        uint8_t cdb[16];
        make_cd_cdb(FUNC_READ_MEM, ADDR_SCRATCH, ADDR_READ_STUB, off, cdb);
        if (scsi_xfer(iface, pipe_in, pipe_out, tag_io, true, cdb, 16, dst + off, chunk) != 0) {
            fprintf(stderr, "%s failed at flash offset 0x%06x\n", label, off);
            return -1;
        }
        uint32_t done = off + chunk;
        if ((done % 524288u) == 0 || done == flash_size) {
            printf("  %s: %u / %u bytes\n", label, done, flash_size);
            fflush(stdout);
        }
    }
    return 0;
}

static bool has_ascii_marker(const uint8_t *buf, size_t len, const char *marker) {
    size_t mlen = strlen(marker);
    if (len < mlen) return false;
    for (size_t i = 0; i <= len - mlen; i++) {
        if (memcmp(buf + i, marker, mlen) == 0) return true;
    }
    return false;
}

static void fix_ownership(const char *path) {
    const char *suid = getenv("SUDO_UID"), *sgid = getenv("SUDO_GID");
    if (!suid || !sgid || geteuid() != 0) return;
    uid_t uid = (uid_t)strtoul(suid, NULL, 10);
    gid_t gid = (gid_t)strtoul(sgid, NULL, 10);
    (void)chown(path, uid, gid);
}

static void ensure_parent_dir(const char *path) {
    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s", path);
    const char *dir = dirname(tmp);
    if (dir && strcmp(dir, ".") != 0 && strcmp(dir, "/") != 0) {
        (void)mkdir(dir, 0755);
    }
}

int main(int argc, char **argv) {
    const char *out_path = DEFAULT_OUT_PATH;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: sudo %s [output.bin]\n"
                   "Read-only 2-pass SPI NOR Flash dumper for AX3295B (0219:3280).\n"
                   "Default output: %s\n", argv[0], DEFAULT_OUT_PATH);
            return 0;
        }
        out_path = argv[i];
    }

    IOUSBDeviceInterface320 **dev = NULL;
    if (find_single_camera_device(&dev, true) != kIOReturnSuccess) return 1;
    printf("Matched USB device %04x:%04x with exact 32-byte Variant-A config descriptor.\n",
           TARGET_VID, TARGET_PID);

    if (geteuid() != 0) {
        fprintf(stderr, "Run with sudo: sudo %s [output.bin]\n", argv[0]);
        (*dev)->Release(dev);
        return 1;
    }

    printf("Capturing USB device (detaching IOUSBMassStorageDriver)...\n");
    IOReturn kr = (*dev)->USBDeviceReEnumerate(dev, kUSBReEnumerateCaptureDeviceMask);
    (*dev)->Release(dev);
    dev = NULL;
    if (kr != kIOReturnSuccess) {
        fprintf(stderr, "USBDeviceReEnumerate(capture) failed: 0x%x\n", kr);
        return 1;
    }
    usleep(500000);

    bool opened = false;
    for (int attempt = 0; attempt < 15; attempt++) {
        if (find_single_camera_device(&dev, true) == kIOReturnSuccess) {
            kr = (*dev)->USBDeviceOpenSeize(dev);
            if (kr != kIOReturnSuccess) kr = (*dev)->USBDeviceOpen(dev);
            if (kr == kIOReturnSuccess) {
                opened = true;
                break;
            }
            (*dev)->Release(dev);
            dev = NULL;
        }
        usleep(300000);
    }
    if (!opened || !dev) {
        fprintf(stderr, "Could not re-open captured camera device.\n");
        return 1;
    }

    IOUSBInterfaceInterface300 **iface = NULL;
    UInt8 pipe_in = 0, pipe_out = 0;
    if (open_interface_4(dev, &iface, &pipe_in, &pipe_out) != kIOReturnSuccess) {
        (*dev)->USBDeviceClose(dev);
        (*dev)->USBDeviceReEnumerate(dev, kUSBReEnumerateReleaseDeviceMask);
        (*dev)->Release(dev);
        return 1;
    }

    uint32_t tag = 0;
    int exit_code = 1;
    uint8_t *buf1 = NULL, *buf2 = NULL;

    uint8_t inq[36];
    if (scsi_xfer(iface, pipe_in, pipe_out, &tag, true, CDB_INQUIRY, sizeof(CDB_INQUIRY), inq, sizeof(inq)) != 0) {
        goto cleanup;
    }
    printf("SCSI INQUIRY: vendor='%.8s' product='%.16s' rev='%.4s'\n", inq + 8, inq + 16, inq + 32);
    if (memcmp(inq + 8, "Buildwin", 8) != 0 || memcmp(inq + 16, "Media-Player", 12) != 0) {
        fprintf(stderr, "SCSI identity mismatch; aborting.\n");
        goto cleanup;
    }

    uint8_t tbl[512];
    char tbl_sha[65];
    if (scsi_xfer(iface, pipe_in, pipe_out, &tag, true, CDB_SDK_TABLE, sizeof(CDB_SDK_TABLE), tbl, sizeof(tbl)) != 0) {
        fprintf(stderr, "Failed to read SDK table.\n");
        goto cleanup;
    }
    sha256_hex(tbl, sizeof(tbl), tbl_sha);
    printf("SDK table SHA256=%s\n", tbl_sha);
    if (strcmp(tbl_sha, EXPECTED_SDK_TABLE_SHA256) != 0) {
        fprintf(stderr, "Firmware fingerprint mismatch (expected %s); aborting before RAM upload.\n",
                EXPECTED_SDK_TABLE_SHA256);
        goto cleanup;
    }

    uint8_t stub_bytes[64];
    for (size_t i = 0; i < 16; i++) write_le32(stub_bytes + i * 4, STUB_WORDS[i]);

    uint8_t pre_check[64];
    uint8_t cdb[16];
    make_cd_cdb(FUNC_READ_MEM, ADDR_STUB, NO_CALLBACK, 0xffffffu, cdb);
    if (scsi_xfer(iface, pipe_in, pipe_out, &tag, true, cdb, 16, pre_check, sizeof(pre_check)) != 0) {
        fprintf(stderr, "Pre-upload check at 0x%08x failed.\n", ADDR_STUB);
        goto cleanup;
    }
    for (size_t i = 0; i < sizeof(pre_check); i++) {
        if (pre_check[i] != 0x00) {
            fprintf(stderr, "Target RAM 0x%08x is not zeroed (byte[%zu]=0x%02x); aborting.\n",
                    ADDR_STUB, i, pre_check[i]);
            goto cleanup;
        }
    }

    printf("Uploading 64-byte read-only SPI stub to 0x%08x (D-cache WB 0x%08x)...\n",
           ADDR_STUB, ADDR_DCACHE_WB);
    make_cd_cdb(FUNC_UPLOAD_MEM, ADDR_STUB, ADDR_DCACHE_WB, 0u, cdb);
    if (scsi_xfer(iface, pipe_in, pipe_out, &tag, false, cdb, 16, stub_bytes, sizeof(stub_bytes)) != 0) {
        fprintf(stderr, "Stub upload failed.\n");
        goto cleanup;
    }

    uint8_t readback[64];
    make_cd_cdb(FUNC_READ_MEM, ADDR_STUB, NO_CALLBACK, 0xffffffu, cdb);
    if (scsi_xfer(iface, pipe_in, pipe_out, &tag, true, cdb, 16, readback, sizeof(readback)) != 0 ||
        memcmp(readback, stub_bytes, sizeof(stub_bytes)) != 0) {
        fprintf(stderr, "Stub readback verification failed; refusing execution.\n");
        goto cleanup;
    }
    printf("Stub verified byte-for-byte in RAM.\n");

    uint8_t rdid_buf[16];
    make_cd_cdb(FUNC_READ_MEM, ADDR_SCRATCH, ADDR_RDID_STUB, 0u, cdb);
    if (scsi_xfer(iface, pipe_in, pipe_out, &tag, true, cdb, 16, rdid_buf, sizeof(rdid_buf)) != 0) {
        fprintf(stderr, "hal_spiFlashReadID failed.\n");
        goto cleanup;
    }
    uint32_t jedec = read_le32(rdid_buf);
    uint8_t mfr = (uint8_t)((jedec >> 16) & 0xff);
    uint8_t mtype = (uint8_t)((jedec >> 8) & 0xff);
    uint8_t density = (uint8_t)(jedec & 0xff);
    printf("SPI JEDEC ID: 0x%06x (mfr=0x%02x type=0x%02x density=0x%02x)\n",
           jedec & 0xffffffu, mfr, mtype, density);

    if (mfr == 0x00 || mfr == 0xff || density < 0x13 || density > 0x18) {
        fprintf(stderr, "Unexpected/unsupported SPI Flash JEDEC ID; aborting.\n");
        goto cleanup;
    }
    uint32_t flash_size = 1u << density;
    printf("Detected SPI NOR Flash capacity: %u bytes (%.2f MiB)\n",
           flash_size, (double)flash_size / (1024.0 * 1024.0));

    buf1 = malloc(flash_size);
    buf2 = malloc(flash_size);
    if (!buf1 || !buf2) {
        fprintf(stderr, "Out of memory allocating %u bytes x 2.\n", flash_size);
        goto cleanup;
    }

    if (read_flash_pass(iface, pipe_in, pipe_out, &tag, buf1, flash_size, "Pass 1/2") != 0) goto cleanup;
    if (read_flash_pass(iface, pipe_in, pipe_out, &tag, buf2, flash_size, "Pass 2/2") != 0) goto cleanup;

    char sha1[65], sha2[65];
    sha256_hex(buf1, flash_size, sha1);
    sha256_hex(buf2, flash_size, sha2);
    printf("Pass 1 SHA256: %s\n", sha1);
    printf("Pass 2 SHA256: %s\n", sha2);

    if (memcmp(buf1, buf2, flash_size) != 0) {
        fprintf(stderr, "ERROR: Pass 1 and Pass 2 do NOT match! Not saving.\n");
        goto cleanup;
    }
    printf("Two full SPI Flash reads MATCH 100%%!\n");

    printf("Markers: BLDR=%s, SFAT=%s, 55AA_boot=%s\n",
           has_ascii_marker(buf1, 4096, "BLDR") ? "yes" : "no",
           has_ascii_marker(buf1, flash_size, "SFAT") ? "yes" : "no",
           (buf1[0x1fe] == 0x55 && buf1[0x1ff] == 0xaa) ? "yes" : "no");

    ensure_parent_dir(out_path);
    FILE *fp = fopen(out_path, "wb");
    if (!fp) {
        fprintf(stderr, "fopen(%s) failed: %s\n", out_path, strerror(errno));
        goto cleanup;
    }
    size_t written = fwrite(buf1, 1, flash_size, fp);
    fclose(fp);
    if (written != flash_size) {
        fprintf(stderr, "Short write on %s\n", out_path);
        goto cleanup;
    }
    fix_ownership(out_path);
    printf("Saved verified SPI Flash backup to: %s\n", out_path);
    exit_code = 0;

cleanup:
    free(buf1);
    free(buf2);
    if (iface) {
        (*iface)->USBInterfaceClose(iface);
        (*iface)->Release(iface);
    }
    if (dev) {
        (*dev)->USBDeviceClose(dev);
        IOReturn rkr = (*dev)->USBDeviceReEnumerate(dev, kUSBReEnumerateReleaseDeviceMask);
        if (rkr != kIOReturnSuccess) {
            printf("Note: release returned 0x%x; replug USB cable to restore normal storage mode.\n", rkr);
        }
        (*dev)->Release(dev);
    }
    return exit_code;
}
