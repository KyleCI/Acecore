// Compile-time check that each product image picks the right BMS driver.
// Built from test/host/Makefile: 2.5.35 product images are JBD on every board (DSP and STM,
// RX17/TX16 9600); JK-PB stays selectable on both (DSP_BMS_JKPB=1 on DSP, no flag on STM).
#include "config.h"
#include "pins.h"

#if defined(EXPECT_DSP_JKPB)
static_assert(POWERCELL_DSP011 == 1, "DSP image");
static_assert(DSP_BMS_JKPB == 1 && POWERCELL_BMS_JKPB == 1, "DSP uses JK-PB");
static_assert(PIN_BMS_RX == 17 && PIN_BMS_TX == 16, "DSP JK-PB pins RX 17 / TX 16 (Dubem working firmware)");
static_assert(PIN_BMS_BAUD == 115200, "DSP JK-PB baud is 115200");
static_assert(DSP_BMS_UART_SWAP == 0, "DSP_BMS_UART_SWAP stays 0");
static_assert(PIN_LED_RED == 13 && PIN_LED_ORANGE == 12 && PIN_LED_GREEN == 14,
              "DSP status lights: red GPIO13, orange GPIO12, green GPIO14");
#elif defined(EXPECT_DSP_JBD)
static_assert(POWERCELL_DSP011 == 1, "optional DSP JBD build");
static_assert(DSP_BMS_JKPB == 0 && POWERCELL_BMS_JKPB == 0, "JBD selected");
static_assert(POWERCELL_BMS_JBD == 1, "2.5.35 JBD flag");
static_assert(PIN_BMS_RX == 17 && PIN_BMS_TX == 16, "JBD pins RX 17 / TX 16 (same connector as JK-PB)");
static_assert(PIN_BMS_BAUD == 9600, "DSP JBD baud is 9600");
static_assert(DSP_BMS_UART_SWAP == 0, "DSP_BMS_UART_SWAP stays 0");
static_assert(PIN_LED_RED == 13 && PIN_LED_ORANGE == 12 && PIN_LED_GREEN == 14,
              "DSP status lights: red GPIO13, orange GPIO12, green GPIO14");
#elif defined(EXPECT_STM_JKPB)
static_assert(POWERCELL_BMS_JK_CAN == 0, "older boards: JK over UART");
static_assert(POWERCELL_DSP011 == 0, "STM image");
static_assert(DSP_BMS_JKPB == 0 && POWERCELL_BMS_JKPB == 1, "STM uses JK-PB and ignores DSP_BMS_JKPB");
static_assert(PIN_BMS_RX == 17 && PIN_BMS_TX == 16, "STM JK-PB pins stay RX 17 / TX 16");
static_assert(PIN_BMS_BAUD == 115200, "STM JK-PB baud is 115200");
static_assert(PIN_LED_RED == 13 && PIN_LED_YELLOW == 12, "STM status lights unchanged");
#elif defined(EXPECT_STM_V02)
// Collector board v0.2 (2.5.45-v02, Caleb 15 Dec 2026): draft pinDefines.h, exactly.
static_assert(POWERCELL_BOARD_V02 == 1 && POWERCELL_DSP011 == 0, "v0.2 STM32-link image");
static_assert(PIN_STM32_RX == 35 && PIN_STM32_TX == 33, "v0.2 INVERTER_RX 35 / INVERTER_TX 33");
static_assert(PIN_STM32_NRST == 26 && PIN_STM32_BOOT0 == 2, "v0.2 NRST 26 / BOOT 2");
#if POWERCELL_BMS_JBD
static_assert(POWERCELL_BMS_JK_CAN == 0, "v0.2 JBD stays on UART (no JBD CAN protocol)");
static_assert(PIN_BMS_RX == 17 && PIN_BMS_TX == 16 && PIN_BMS_BAUD == 9600, "v0.2 JBD UART RX 17 / TX 16, 9600");
#else
static_assert(POWERCELL_BMS_JK_CAN == 1, "v0.2 JK: BMS over CAN (Caleb 15 Dec 2026)");
static_assert(PIN_BMS_RX == -1 && PIN_BMS_TX == -1, "v0.2 JK: UART2 17/16 free");
#endif
static_assert(PIN_I2C_SDA == 22 && PIN_I2C_SCL == 21, "v0.2 SDA 22 / SCL 21");
static_assert(PIN_CAN_RX == 4 && PIN_CAN_TX == 5, "v0.2 CAN RX 4 / TX 5 (reserved)");
static_assert(PIN_LORA_CS == 32 && PIN_LORA_RST == 15 && PIN_LORA_DIO0 == 34, "v0.2 LoRa CS 32 / RST 15 / DIO0 34");
static_assert(PIN_SPI_SCK == 18 && PIN_SPI_MISO == 19 && PIN_SPI_MOSI == 23, "v0.2 SPI (draft lora.cpp defaults)");
static_assert(PIN_PWR_KEY == 27 && PIN_RELAY == 27 && PIN_PWR_LIGHT == 25, "v0.2 RELAY 27 / LIGHTS 25");
static_assert(PIN_LED_RED == 12 && PIN_LED_YELLOW == 13 && PIN_LED_GREEN == 14, "v0.2 RED 12 / YELLOW 13 / GREEN 14");
static_assert(POWERCELL_HAS_AMBER_LED == 0 && FEATURE_SD_PROBE == 0 && FEATURE_BAT_SENSE_ADC == 0, "v0.2: no amber, SD or BAT ADC");
#elif defined(EXPECT_STM_JBD)
static_assert(POWERCELL_DSP011 == 0 && POWERCELL_BMS_JBD == 1, "STM JBD image (2.5.35)");
static_assert(DSP_BMS_JKPB == 0 && POWERCELL_BMS_JKPB == 0, "STM selects JBD");
static_assert(PIN_BMS_RX == 17 && PIN_BMS_TX == 16, "STM JBD pins RX 17 / TX 16");
static_assert(PIN_BMS_BAUD == 9600, "STM JBD baud is 9600");
#else
#error "define EXPECT_DSP_JKPB, EXPECT_DSP_JBD, EXPECT_STM_JKPB or EXPECT_STM_JBD"
#endif

int main() { return 0; }
