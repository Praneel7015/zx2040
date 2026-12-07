// Pico-GB handheld wiring with a 1.8" ST7735 (160x128) display and an I2S
// amplifier: see README-handheld.md. Copyright (c) 2026 Praneel7015, MIT
// License. Written with the help of an AI assistant (Anthropic's Claude).
//
// The display and the sound don't use st77xx.h and the PWM speaker of the
// other devices: handheld/hh_zx.h drives the ST7735 (SPI0: CS 17, SCK 18,
// MOSI 19, DC 20, RST 21, backlight 22) and the I2S amplifier (DIN 26,
// BCLK 27, LRCLK 28).

#define HH_ST7735 1

// Buttons connect the pin to ground.
#define KEY_UP      2
#define KEY_DOWN    3
#define KEY_LEFT    4
#define KEY_RIGHT   5
#define KEY_FIRE    6   // A
#define KEY_B       7   // also fire
#define KEY_SELECT  8
#define KEY_START   9   // opens the menu

#define KEY_LEFT_PULLUP
#define KEY_RIGHT_PULLUP
#define KEY_UP_PULLUP
#define KEY_DOWN_PULLUP
#define KEY_FIRE_PULLUP

// B works as a second fire button.
#define get_device_button(pin_num) \
    (!gpio_get(pin_num) || ((pin_num) == KEY_FIRE && !gpio_get(KEY_B)))

#define SPEAKER_PIN -1  // sound goes to the I2S amplifier instead

#define DEFAULT_DISPLAY_SCALING 100      // unused: fixed 160x120 scaler
#define DEFAULT_DISPLAY_BORDERS 1        // border colour in the bars
#define DEFAULT_DISPLAY_PARTIAL_UPDATE 1
