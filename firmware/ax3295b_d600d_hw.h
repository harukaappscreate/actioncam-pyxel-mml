#ifndef AX3295B_D600D_HW_H
#define AX3295B_D600D_HW_H

#include <stdint.h>

/* Verified resident firmware addresses for AX3295B 32895B_CAR_V100 / D600D_25B_V1
 * SDK table (0x100..0x2ff) SHA-256:
 *   8534c6ef3a0c8065602e32e682093171ded07d32ecedef8b08e1ffeebe391b44
 */

/* Cache and watchdog operations */
typedef void (*fn_dcache_range_t)(void *addr, uint32_t len);
typedef void (*fn_void_t)(void);
#define HW_ICACHE_INV_ALL   ((fn_void_t)0x0201ca10u)
#define HW_DCACHE_WB        ((fn_dcache_range_t)0x0201ca54u)
#define HW_DCACHE_INV       ((fn_dcache_range_t)0x0201cad0u)
#define HW_WDT_CLEAR        ((fn_void_t)0x0201d62cu)

/* SPI Flash (READ-ONLY ONLY - never add erase/write wrappers here) */
typedef uint32_t (*fn_spi_jedec_t)(void);
typedef void (*fn_spi_read_t)(uint32_t flash_off, void *dst, uint32_t len);
#define HW_SPI_JEDEC_ID     ((fn_spi_jedec_t)0x0202e32cu)
#define HW_SPI_READ         ((fn_spi_read_t)0x0202e4bcu)

/* Built-in Speaker DAC (SPR 0x9140..0x9158, IRQ 0x06) */
typedef int (*fn_dac_set_vol_t)(uint8_t vol_0_100);
typedef int (*fn_dac_play_t)(uint32_t sample_rate, void *buf, uint32_t bytes);
typedef int (*fn_dac_reload_t)(void *buf, uint32_t bytes);
typedef void (*fn_dac_set_cnt_t)(uint32_t bytes);
typedef void (*fn_dac_start_raw_t)(void *buf, uint32_t bytes);
typedef int (*fn_dac_stop_t)(void);
typedef void (*dac_user_cb_t)(uint8_t flag);

#define HW_DAC_ISR_ADDR     0x020296fcu
#define HW_DAC_INIT         ((fn_void_t)0x02029744u)
#define HW_DAC_PLAY_START   ((fn_dac_play_t)0x0202979cu)
#define HW_DAC_STOP         ((fn_dac_stop_t)0x02029848u)
#define HW_DAC_SET_VOL      ((fn_dac_set_vol_t)0x02029874u)
#define HW_DAC_RELOAD_BUF   ((fn_dac_reload_t)0x020298d8u)
#define HW_DAC_SET_CNT      ((fn_dac_set_cnt_t)0x02021564u)
#define HW_DAC_START_RAW    ((fn_dac_start_raw_t)0x020215a8u)
#define HW_DAC_STOP_RAW     ((fn_void_t)0x02021624u)
#define HW_DAC_HAL_ISR_SLOT (*(volatile uint32_t *)0x0206bef4u)
#define HW_DAC_USER_CB_SLOT (*(volatile uint32_t *)0x0206bf88u)
#define HW_SYSCTRL_KEYSOUND (*(volatile uint8_t *)0x0206ee23u)

/* LCD / OSD (iLi9225G physical 132x164, logical landscape 162x132, scan_mode=5) */
typedef void *(*fn_osd_get_free_t)(uint8_t layer);
typedef void (*fn_de_dma_copy_t)(void *dst, const void *src, uint32_t len);
typedef int (*fn_osd_swap_t)(uint8_t layer, void *buf);
typedef int (*fn_osd_enable_t)(uint8_t layer, uint8_t en);
typedef int (*fn_osd_set_pal_t)(uint8_t layer, const uint32_t *pal256);
typedef int (*fn_dev_ioctl_t)(int fd, uint32_t cmd, void *arg);

#define HW_OSD_PHYS_W       132
#define HW_OSD_PHYS_H       164
#define HW_OSD_DRAW_FB_PTR  (*(volatile uint8_t * const *)0x0206e1f8u)
#define HW_OSD_GET_FREE_BUF ((fn_osd_get_free_t)0x0200437cu)
#define HW_OSD_SWAP_BUF     ((fn_osd_swap_t)0x020043c4u)
#define HW_DE_DMA_COPY      ((fn_de_dma_copy_t)0x0201cf64u)
#define HW_OSD_ENABLE       ((fn_osd_enable_t)0x0202c8c8u)
#define HW_OSD_SET_PAL      ((fn_osd_set_pal_t)0x02025848u)
#define HW_DE_WAIT          ((fn_void_t)0x02024eb8u)
#define HW_LCD_COMMIT       ((fn_void_t)0x02024f14u)
#define HW_DEV_IOCTL        ((fn_dev_ioctl_t)0x02002b00u)
#define HW_BOARD_FDS        ((volatile const int8_t *)0x0206ee1cu)
#define HW_FD_OFF_LED       0x13
#define HW_FD_OFF_LCD       0x14
#define HW_FD_OFF_ADKEY     0x15
#define HW_IOCTL_LCD_BL     0x20000004u

/* AD-KEY & Power button */
typedef uint32_t (*fn_adc_read_t)(uint32_t ch);
typedef uint32_t (*fn_pwr_gpio_t)(uint32_t a, uint32_t b);

#define HW_ADC_READ         ((fn_adc_read_t)0x020295b0u)
#define HW_ADKEY_TABLE      ((const volatile uint16_t *)0x0205e18cu)
#define HW_ADKEY_COUNT      3
#define HW_PWR_GPIO         ((fn_pwr_gpio_t)0x02029b9cu)

#endif /* AX3295B_D600D_HW_H */
