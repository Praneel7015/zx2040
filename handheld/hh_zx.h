/* ZX2040 on the Pico-GB handheld: 160x128 ST7735 picture, I2S sound, the
 * boot loader's game slot. Included by zx.c in place of its own
 * update_display() when HH_ST7735 is defined (devices/picogb_st7735.h).
 *
 * Copyright (c) 2026 Praneel7015. MIT License. Written with the help of an
 * AI assistant (Anthropic's Claude).
 *
 * Picture: the 256x192 Spectrum screen is scaled to 160x120 by area
 * averaging (8 pixels to 5, both ways), with 4-pixel bars in the border
 * colour above and below. Eight Spectrum lines (one row of characters)
 * become exactly five panel rows, so zx2040's dirty-line tracking works per
 * character row: only rows that changed are scaled and sent. Core 1 does the
 * scaling and runs the panel's DMA; core 0 only runs the emulator.
 *
 * Sound: zx.h samples the beeper every 16 ticks into audiobuf; after each
 * zx_exec() the bits are averaged down to 882 samples (44.1 kHz) per
 * Spectrum frame and sent to the I2S amplifier (GP26-28). Waiting for the
 * previous batch to finish playing keeps the emulation at 50 frames a
 * second when the Pico is fast enough.
 */
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "hardware/spi.h"
#include "hardware/uart.h"
#include "i2s.h"

/* ------------------------------------------------------------ picture ---- */

#define HH_TOP 4 /* (128 - 120) / 2 */

static uint32_t hh_spread[16];      /* palette as 5-bit R, G, B in 10-bit fields */
static uint32_t hh_dirty_rows;      /* character rows (bit per row) for core 1 */
static int hh_border_req = -1;      /* bar colour for core 1, -1 = unchanged */
static volatile uint32_t hh_frame_req;
static spin_lock_t *hh_lock;

#define HH_FIELD_MASK62 0x03F0FC3Fu
#define HH_FIELD_HALF4 0x00200802u

static inline uint32_t hh_spread565(uint16_t c) {
    return ((uint32_t)(c >> 11) << 20) | ((uint32_t)((c >> 6) & 31) << 10) | (c & 31);
}

/* Scale character row cr (Spectrum lines cr*8..cr*8+7) into panel rows
 * cr*5..cr*5+4 and send them. */
static void __not_in_flash_func(hh_scale_char_row)(const uint8_t *vmem, unsigned cr, bool blink) {
    static uint32_t acc[5][ST7735_WIDTH];
    memset(acc, 0, sizeof(acc));
    const uint8_t *attrs = vmem + 0x1800 + (cr << 5);
    for (unsigned i = 0; i < 8; i++) {
        unsigned y = cr * 8 + i;
        const uint8_t *row = vmem + (((y & 0xC0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2));
        /* line i covers [5i, 5i+5) of the 40 units; panel row k covers [8k, 8k+8) */
        unsigned start = 5 * i, k = start / 8, edge = 8 * (k + 1);
        unsigned wa = start + 5 <= edge ? 5 : edge - start, wb = 5 - wa;
        uint32_t *a = acc[k], *b = acc[wb ? k + 1 : k];
        for (unsigned byte = 0; byte < 32; byte++, a += 5, b += 5) {
            uint8_t at = attrs[byte], bits = row[byte];
            uint32_t ink = hh_spread[(at & 7) | ((at >> 3) & 8)];
            uint32_t paper = hh_spread[((at >> 3) & 7) | ((at >> 3) & 8)];
            if ((at & 0x80) && blink) {
                uint32_t t = ink; ink = paper; paper = t;
            }
            uint32_t p[8];
            for (unsigned bit = 0; bit < 8; bit++)
                p[bit] = (bits & (0x80 >> bit)) ? ink : paper;
            uint32_t o[5];
            o[0] = ((p[0] * 5 + p[1] * 3 + HH_FIELD_HALF4) >> 2) & HH_FIELD_MASK62;
            o[1] = ((p[1] * 2 + p[2] * 5 + p[3] + HH_FIELD_HALF4) >> 2) & HH_FIELD_MASK62;
            o[2] = (((p[3] + p[4]) * 4 + HH_FIELD_HALF4) >> 2) & HH_FIELD_MASK62;
            o[3] = ((p[4] + p[5] * 5 + p[6] * 2 + HH_FIELD_HALF4) >> 2) & HH_FIELD_MASK62;
            o[4] = ((p[6] * 3 + p[7] * 5 + HH_FIELD_HALF4) >> 2) & HH_FIELD_MASK62;
            for (unsigned t = 0; t < 5; t++) {
                a[t] += o[t] * wa;
                if (wb)
                    b[t] += o[t] * wb;
            }
        }
    }
    /* each field is now 2 * 8 = 16 times the 5-bit value */
    for (unsigned k = 0; k < 5; k++) {
        uint16_t *out;
        while (!(out = st7735_line_try()))
            tight_loop_contents();
        for (unsigned j = 0; j < ST7735_WIDTH; j++) {
            uint32_t v = acc[k][j];
            uint32_t r = (((v >> 20) & 1023) + 8) >> 4;
            uint32_t g = (((v >> 10) & 1023) * 8324 + 32768) >> 16; /* * 63 / (31 * 16) */
            uint32_t bl = ((v & 1023) + 8) >> 4;
            out[j] = (uint16_t)((r << 11) | (g << 5) | bl);
        }
        st7735_line_commit(cr * 5 + k);
    }
}

static void __not_in_flash_func(hh_core1)(void) {
    st7735_stream_begin();
    st7735_set_viewport(0, HH_TOP, ST7735_WIDTH, 120, 0);
    uint32_t seen = 0;
    for (;;) {
        while (hh_frame_req == seen)
            __wfe();
        seen = hh_frame_req;
        uint32_t save = spin_lock_blocking(hh_lock);
        uint32_t rows = hh_dirty_rows;
        int border = hh_border_req;
        bool blink = EMU.zx.blink_counter & 0x10;
        hh_dirty_rows = 0;
        hh_border_req = -1;
        spin_unlock(hh_lock, save);
        if (border >= 0)
            st7735_set_viewport(0, HH_TOP, ST7735_WIDTH, 120, (uint16_t)border);
        const uint8_t *vmem = EMU.zx.ram[EMU.zx.display_ram_bank];
        for (unsigned cr = 0; cr < 24; cr++)
            if (rows & (1u << cr))
                hh_scale_char_row(vmem, cr, blink);
    }
}

/* Called by zx.c after each zx_exec(): hand the changed rows to core 1. The
 * 'scaling' setting doesn't apply here (the scaler is fixed). */
void update_display(uint32_t scaling, uint32_t border, uint32_t blink) {
    (void)scaling;
    (void)blink; /* core 1 follows the Spectrum's own flash counter */
    static int last_border = -1;
    const uint8_t *vmem = EMU.zx.ram[EMU.zx.display_ram_bank];
    uint32_t rows = 0;
    bool all = EMU.partial_update == 0 || EMU.menu_active; /* the menu draws without tracking */
    for (unsigned cr = 0; cr < 24; cr++) {
        bool d = all || EMU.dirty_vram[cr];
        if (!d) { /* flashing characters change by themselves */
            const uint8_t *at = vmem + 0x1800 + (cr << 5);
            for (unsigned x = 0; x < 32 && !d; x++)
                d = at[x] & 0x80;
        }
        if (d)
            rows |= 1u << cr;
    }
    int bar = border ? zxpalette[EMU.zx.border_color & 7] : 0;
    if (EMU.last_update_border_color == 0xff) /* vram_force_dirty() */
        last_border = -1;
    uint32_t save = spin_lock_blocking(hh_lock);
    hh_dirty_rows |= rows;
    if (bar != last_border)
        hh_border_req = bar;
    spin_unlock(hh_lock, save);
    last_border = bar;
    vram_reset_dirty();
    EMU.last_update_border_color = EMU.zx.border_color;
    hh_frame_req = hh_frame_req + 1;
    __sev();
}

/* -------------------------------------------------------------- sound ---- */

#define HH_AUDIO_RATE 44100
#define HH_SAMPLES_PER_FRAME (HH_AUDIO_RATE / 50)
#define HH_AUDIO_MAX 2048

static i2s_config_t hh_i2s;
static int16_t hh_samples[2 * HH_AUDIO_MAX];
static bool hh_audio_started;

static void hh_audio_init(void) {
    hh_i2s = i2s_get_default_config();
    hh_i2s.sample_freq = HH_AUDIO_RATE;
    hh_i2s.dma_trans_count = HH_AUDIO_MAX;
    i2s_volume(&hh_i2s, 0);
    i2s_init(&hh_i2s);
}

/* The I2S clock comes from clk_sys: set it again after a clock change. */
static void hh_audio_clock(void) {
    uint32_t divider = clock_get_hz(clk_sys) * 4 / HH_AUDIO_RATE;
    pio_sm_set_clkdiv_int_frac(hh_i2s.pio, hh_i2s.sm, divider >> 8u, divider & 0xffu);
}

/* Change clk_sys. The first change also moves clk_peri (125 MHz at boot)
 * to 48 MHz, so the SPI and UART dividers, set up before it, are set
 * again whenever clk_peri changed. */
static void hh_set_clock(uint32_t khz) {
    static uint32_t peri_hz;
    set_sys_clock_khz(khz, false);
    sleep_us(50);
    uint32_t p = clock_get_hz(clk_peri);
    if (p != peri_hz) {
        peri_hz = p;
        spi_set_baudrate(spi0, HH_SPI_HZ);
        uart_set_baudrate(uart0, PICO_DEFAULT_UART_BAUD_RATE);
    }
    if (hh_i2s.dma_buf)
        hh_audio_clock();
}

void __not_in_flash_func(zx_audio_frame)(zx_t *sys) {
    static int32_t prev, dc;
    uint32_t nbits = sys->audiobuf_bits, frames = sys->frames;
    if (!frames || !nbits)
        return;
    uint32_t n = frames * HH_SAMPLES_PER_FRAME;
    if (n > HH_AUDIO_MAX)
        n = HH_AUDIO_MAX;
    int32_t amp = (int32_t)EMU.volume * 600; /* volume 0..20 */
    uint32_t pos = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t end = (uint64_t)(i + 1) * nbits / n;
        uint32_t ones = 0, cnt = end - pos;
        for (; pos < end; pos++)
            ones += (sys->hh_audiobuf[pos >> 5] >> (pos & 31)) & 1;
        int32_t x = cnt ? (int32_t)(2 * ones - cnt) * amp / (int32_t)cnt : prev;
        int32_t y = x - prev + dc - (dc >> 9); /* DC blocker */
        prev = x;
        dc = y;
        if (y > 32767) y = 32767;
        if (y < -32768) y = -32768;
        hh_samples[2 * i] = hh_samples[2 * i + 1] = (int16_t)y;
    }
    if (hh_audio_started)
        dma_channel_wait_for_finish_blocking(hh_i2s.dma_channel);
    memcpy(hh_i2s.dma_buf, hh_samples, n * 4);
    dma_channel_transfer_from_buffer_now(hh_i2s.dma_channel, hh_i2s.dma_buf, n);
    hh_audio_started = true;
}

/* --------------------------------------------------------------- setup ---- */

static void hh_init(void) {
    for (unsigned i = 0; i < 16; i++)
        hh_spread[i] = hh_spread565(zxpalette[i]);
    hh_lock = spin_lock_init(spin_lock_claim_unused(true));
    hh_dirty_rows = 0xffffff;
    hh_audio_init();
    hh_audio_clock();
    multicore_launch_core1(hh_core1);
}

/* SELECT+START held for 2 s (50 calls): back to the boot loader. */
static bool hh_quit_held(void) {
    static unsigned held;
    held = (!gpio_get(KEY_SELECT) && !gpio_get(KEY_START)) ? held + 1 : 0;
    return held >= 50;
}

/* START without SELECT: opens and closes the menu (zx.c). */
static bool hh_menu_pressed(void) {
    return !gpio_get(KEY_START) && gpio_get(KEY_SELECT);
}
