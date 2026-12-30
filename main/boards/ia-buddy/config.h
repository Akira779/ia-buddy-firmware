#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

// IA Buddy (Valis): ESP32-S3 N16R8 + pantalla ST7789 1,54" 240x240 + INMP441 + MAX98357A
// + perilla KY-040. Los pines son los mismos que usaba el firmware
// xingzhi-cube-1.54tft-wifi, para no tener que cambiar ninguna soldadura.

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_5
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_6
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_7
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_15
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_16

// Perilla KY-040: el pulsador (SW) va en paralelo con el botón BOOT (GPIO 0)
#define BOOT_BUTTON_GPIO   GPIO_NUM_0
#define KNOB_GPIO_A        GPIO_NUM_1   // CLK
#define KNOB_GPIO_B        GPIO_NUM_2   // DT

#define DISPLAY_SDA GPIO_NUM_10
#define DISPLAY_SCL GPIO_NUM_9
#define DISPLAY_DC  GPIO_NUM_8
#define DISPLAY_CS  GPIO_NUM_14
#define DISPLAY_RES GPIO_NUM_18
#define DISPLAY_WIDTH    240
#define DISPLAY_HEIGHT   240
#define DISPLAY_SWAP_XY  false
#define DISPLAY_MIRROR_X false
#define DISPLAY_MIRROR_Y false
#define DISPLAY_OFFSET_X 0
#define DISPLAY_OFFSET_Y 0
#define DISPLAY_BACKLIGHT_PIN GPIO_NUM_13
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false

// Hora local de Argentina (UTC-3, sin horario de verano). Se usa para el reloj y las alarmas,
// sin depender de la zona horaria que mande el servidor.
#define BUDDY_UTC_OFFSET_SECONDS (-3 * 3600)

// Clima por defecto: Ciudad de Buenos Aires
#define BUDDY_DEFAULT_CITY "Buenos Aires"
#define BUDDY_DEFAULT_LAT  (-34.6037)
#define BUDDY_DEFAULT_LON  (-58.3816)

#endif  // _BOARD_CONFIG_H_
