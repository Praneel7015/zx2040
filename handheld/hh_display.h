/* The part of st77xx.h's interface that zx.c uses, on the handheld's
 * ST7735 driver (handheld/st7735.c).
 *
 * Copyright (c) 2026 Praneel7015. MIT License. Written with the help of an
 * AI assistant (Anthropic's Claude). */
#ifndef HH_DISPLAY_H
#define HH_DISPLAY_H

#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "st7735.h"

#ifndef HH_SPI_HZ
#define HH_SPI_HZ 24000000 /* clk_peri is 48 MHz after set_sys_clock_khz() */
#endif

/* zx.c crops its menu (drawn into the Spectrum screen) to st77_width x
 * st77_height: the whole Spectrum screen is shown, so use its size. */
#define st77_width 256
#define st77_height 192

#define ST77_BRIGHTNESS_LEVELS 32
#define ST77_MAX_BRIGHTNESS (ST77_BRIGHTNESS_LEVELS-1)

static inline uint16_t st77xx_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ST7735_RGB(r, g, b);
}

static inline void st77xx_init(void) { st7735_init(HH_SPI_HZ); }

static inline void st77xx_fill_box(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c) {
    if (x >= ST7735_WIDTH || y >= ST7735_HEIGHT) return;
    if (x + w > ST7735_WIDTH) w = ST7735_WIDTH - x;
    if (y + h > ST7735_HEIGHT) h = ST7735_HEIGHT - y;
    st7735_fill_rect(x, y, w, h, c);
}

/* The picture is redrawn by core 1 (see hh_zx.h); a full clear isn't
 * needed, it would only race with it. */
static inline void st77xx_fill(uint16_t c) { (void)c; }

/* Backlight PWM on GP22, same curve as st77xx.h. */
static inline void st77xx_set_brightness(unsigned int level) {
#ifdef HH_NO_BL_PWM /* emulator tests */
    (void)level; return;
#endif
    static const uint8_t conv[32] = {
        0,1,2,3,4,5,7,9,12,15,18,22,27,32,38,44,51,58,
        67,76,86,96,108,120,134,148,163,180,197,216,235,255};
    const unsigned pin = 22;
    unsigned slice = pwm_gpio_to_slice_num(pin), chan = pwm_gpio_to_channel(pin);
    gpio_set_function(pin, GPIO_FUNC_PWM);
    pwm_set_wrap(slice, 255);
    pwm_set_chan_level(slice, chan, conv[level & 31]);
    pwm_set_enabled(slice, level != 0);
}

#endif
