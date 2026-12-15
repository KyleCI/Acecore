#pragma once
// Powercell collector board v0.2 pin map (Caleb Iwuoha, confirmed 15 Dec 2026).
// Source: Caleb's "New Firmware Draft.zip", include/pinDefines.h, applied exactly as given.
// Selected with -D POWERCELL_BOARD_V02=1 (the *_v02 PlatformIO envs). Older boards (ACE-000001/2,
// every env without _v02) keep include/pins.h unchanged: never OTA a v02 image onto them.
// Only included from pins.h. STM32-link board: DSP011 images are not supported on this map.
// Strapping pins: IO0, IO2, IO5, IO12, IO15. Input only: IO34..IO39.
#include "config.h"

#if POWERCELL_DSP011
#error "POWERCELL_BOARD_V02 is the STM32-link collector board; there is no DSP011 v0.2 pin map yet"
#endif
#if FEATURE_BAT_SENSE_ADC
#error "v0.2: IO34 is LoRa DIO0, so FEATURE_BAT_SENSE_ADC must be 0"
#endif
#if FEATURE_SD_PROBE
#error "v0.2: no SD card chip select (old CS2 IO14 is now the green LED), so FEATURE_SD_PROBE must be 0"
#endif
#if FEATURE_STM32_NRST
#error "v0.2: NRST (IO26) is reserved for STM32 OTA; the NRST pulse feature is not enabled on v0.2 yet"
#endif

#define POWERCELL_BOARD_NAME "v0.2"

// UART1 <-> STM32 (draft: INVERTER_UART Serial1, 9600, INVERTER_RX 35, INVERTER_TX 33).
#define PIN_STM32_RX 35   // ESP RX <- STM32 TX. Input-only pad, no internal pull-up.
#define PIN_STM32_TX 33   // ESP TX -> STM32 RX
// STM32 OTA (draft: NRST 26, BOOT 2). Firmware drives BOOT0 LOW at boot (STM32 runs from flash)
// and leaves NRST untouched (high-Z, STM32 runs). No STM32 bootloader flashing in this build.
#define PIN_STM32_NRST 26
#define PIN_STM32_BOOT0 2 // strapping pin: only driven after the ESP32 has booted

// BMS. JK images (2.5.46-v02, Caleb "BMS is over can"): JK native CAN on TWAI, PIN_CAN_TX / PIN_CAN_RX
// below, 250 kbit/s; UART2 17/16 is free (-1). JBD images: JBD UART poller on UART2 RX 17 / TX 16, 9600.
#if POWERCELL_BMS_JK_CAN
#define PIN_BMS_RX -1
#define PIN_BMS_TX -1
#else
#define PIN_BMS_RX 17
#define PIN_BMS_TX 16
#define PIN_BMS_BAUD JBD_BMS_BAUD
#endif

// Output: draft RELAY 27 (LOW at boot, HIGH = output on). The firmware's PWR_KEY role moves here
// (old boards: IO15 -> Q7 -> STM32 PB4). IO15 is now the LoRa RESET.
#define PIN_RELAY 27
#define PIN_PWR_KEY PIN_RELAY
// Draft LIGHTS 25: follows the output, HIGH = on (same pin and behaviour as old PIN_PWR_LIGHT).
#define PIN_PWR_LIGHT 25

// I2C (draft: SDA 22, SCL 21). ADS1115 PV sensing at 0x48. NOTE: swapped vs old boards (SDA 21 / SCL 22).
#define PIN_I2C_SDA 22
#define PIN_I2C_SCL 21

// CAN (draft: CAN_RX GPIO4, CAN_TX GPIO5) to the SN65HVD230/VP230 transceiver. JK images run the TWAI
// driver on these pins (JK BMS over CAN). JBD images leave them alone. IO5 is a strapping pin.
#define PIN_CAN_RX 4
#define PIN_CAN_TX 5

// SPI: the draft gives no SCK/MISO/MOSI; its lora.cpp defaults are VSPI 18/19/23 (same as old boards).
#define PIN_SPI_SCK 18
#define PIN_SPI_MISO 19
#define PIN_SPI_MOSI 23
// LoRa SX127x, 433 MHz, sync 0xF1 (draft: LORA_RST 15, LORA_CS 32, LORA_DIO0 34).
#define PIN_LORA_CS 32
#define PIN_LORA_RST 15   // strapping pin (MTDO). The radio's RESET only pulls low while the library resets it.
#define PIN_LORA_DIO0 34  // input-only. Wired, but the firmware still polls the IRQ flags over SPI (no ISR).

// Status LEDs, HIGH = on (draft lighting.cpp: digitalWrite(color, HIGH)).
// IO12 is a strapping pin (MTDI): driven LOW before it becomes an output, never pulled up.
#define PIN_LED_RED 12
#define PIN_LED_YELLOW 13
#define PIN_LED_GREEN 14  // IO14 outputs PWM during ROM boot: brief green flicker at reset is expected
#define POWERCELL_HAS_AMBER_LED 0  // no amber (BMS alarm) LED on v0.2; old IO32 is the LoRa CS

// ---- Compile-time conflict checks -------------------------------------------
static_assert(PIN_STM32_RX == 35 && PIN_STM32_TX == 33, "v0.2 STM32 UART: RX 35, TX 33 (draft)");
static_assert(PIN_STM32_NRST == 26 && PIN_STM32_BOOT0 == 2, "v0.2 STM32 OTA: NRST 26, BOOT0 2 (draft)");
#if POWERCELL_BMS_JK_CAN
static_assert(PIN_BMS_RX == -1 && PIN_BMS_TX == -1, "v0.2 JK: BMS over CAN, UART2 17/16 free");
#else
static_assert(PIN_BMS_RX == 17 && PIN_BMS_TX == 16, "v0.2 JBD: BMS UART RX 17, TX 16");
#endif
static_assert(PIN_CAN_TX == 5 && PIN_CAN_RX == 4, "v0.2 CAN TX 5, RX 4 (draft)");
static_assert(PIN_I2C_SDA == 22 && PIN_I2C_SCL == 21, "v0.2 I2C: SDA 22, SCL 21 (draft)");
static_assert(PIN_LORA_CS == 32 && PIN_LORA_RST == 15 && PIN_LORA_DIO0 == 34, "v0.2 LoRa: CS 32, RST 15, DIO0 34 (draft)");
static_assert(PIN_RELAY == 27 && PIN_PWR_LIGHT == 25, "v0.2 RELAY 27, LIGHTS 25 (draft)");
static_assert(PIN_LED_RED == 12 && PIN_LED_YELLOW == 13 && PIN_LED_GREEN == 14, "v0.2 LEDs R12 Y13 G14 (draft)");
static_assert(PIN_STM32_TX < 34 && PIN_LORA_CS < 34 && PIN_LORA_RST < 34 && PIN_RELAY < 34 && PIN_PWR_LIGHT < 34 &&
              PIN_LED_RED < 34 && PIN_LED_YELLOW < 34 && PIN_LED_GREEN < 34 && PIN_STM32_BOOT0 < 34 && PIN_BMS_TX < 34,
              "outputs must not be on input-only IO34..39");
namespace powercell_v02_pins {
constexpr int kAll[] = {PIN_STM32_RX, PIN_STM32_TX, PIN_STM32_NRST, PIN_STM32_BOOT0, PIN_BMS_RX, PIN_BMS_TX,
                        PIN_RELAY, PIN_PWR_LIGHT, PIN_I2C_SDA, PIN_I2C_SCL, PIN_CAN_RX, PIN_CAN_TX,
                        PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_LORA_CS, PIN_LORA_RST, PIN_LORA_DIO0,
                        PIN_LED_RED, PIN_LED_YELLOW, PIN_LED_GREEN};
constexpr unsigned kN = sizeof(kAll) / sizeof(kAll[0]);
// C++11 constexpr (the ESP32 toolchain builds gnu++11): single-return recursion.
constexpr bool uniqueFrom(unsigned i, unsigned j) {
  return i >= kN ? true : j >= kN ? uniqueFrom(i + 1, i + 2)
                                  : ((kAll[i] < 0 || kAll[i] != kAll[j]) && uniqueFrom(i, j + 1));  // -1 = unused
}
constexpr bool allUnique() { return uniqueFrom(0, 1); }
static_assert(allUnique(), "v0.2: every collector pin is used once");
}  // namespace powercell_v02_pins
