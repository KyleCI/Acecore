#include "periph.h"
#include <Arduino.h>
#include <SPI.h>
#include "config.h"
#include "log.h"
#include "pins.h"
#include "solar.h"
#if FEATURE_SD_PROBE
#include <SD.h>
#endif

bool loraLinkBegin();  // lora_link.cpp

namespace periph {
namespace {
bool sd = false, lora = false;
SemaphoreHandle_t g_spi = nullptr;
#if POWERCELL_BOARD_V02
static_assert(PIN_LORA_CS == 32 && PIN_LORA_DIO0 == 34, "v0.2 LoRa CS 32, DIO0 34 (still polled)");
#else
static_assert(PIN_LORA_DIO0 == -1, "LoRa stays in polling mode (DIO0 not wired to the ESP32)");
static_assert(PIN_LORA_CS == 4 && PIN_SD_CS == 14, "CS pins per hardware VP");
#endif
uint32_t sdMb = 0;
}  // namespace

void begin() {
  if (!g_spi) g_spi = xSemaphoreCreateMutex();
  if (!g_spi) ESP.restart();
  // Deselect every SPI device on the shared bus before either library begins:
  // LoRa CS (IO4) and SD CS (IO14) driven HIGH as outputs (MPPT CS too).
#if POWERCELL_DSP011
  // SD CS is GPIO5 (also the old unused MPPT CS). Idle high: GPIO5 is a
  // strapping pin and must not be low at reset. GPIO32 is PZEM TX and GPIO35 is PZEM RX, not CS pins.
  // 2.5.38: the LoRa radio is fitted on DSP too. Its CS (IO4) is driven HIGH with the SD CS
  // before SPI.begin, so neither device sees traffic meant for the other. LoRa begins here under
  // the SPI mutex; the SD card is mounted later by hwLogStart() under the same mutex.
  // 2.5.40: the SX1278 stays fitted when FEATURE_LORA=0 (ESP-NOW sockets), so its CS is still held
  // HIGH: an undriven CS would let the radio answer SD traffic on the shared bus.
  for (int cs : {PIN_DSP_SD_CS, PIN_LORA_CS}) { digitalWrite(cs, HIGH); pinMode(cs, OUTPUT); digitalWrite(cs, HIGH); }
#elif POWERCELL_BOARD_V02
  // v0.2: only the LoRa CS (IO32) is on the SPI bus. Held HIGH even on ESP-NOW images (radio fitted).
  // IO4/IO5 are CAN (reserved, never driven); no SD, no MPPT CS.
  digitalWrite(PIN_LORA_CS, HIGH); pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
#else
  for (int cs : {PIN_LORA_CS, PIN_SD_CS, PIN_SPI_CS_MPPT}) { digitalWrite(cs, HIGH); pinMode(cs, OUTPUT); digitalWrite(cs, HIGH); }
#endif
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  solar::begin();
  xSemaphoreTake(g_spi, portMAX_DELAY);
  lora = loraLinkBegin();
#if FEATURE_SD_PROBE && !POWERCELL_DSP011
  sd = SD.begin(PIN_SD_CS, SPI, 4000000);
  if (sd) sdMb = uint32_t(SD.cardSize() / (1024 * 1024));
#endif
  xSemaphoreGive(g_spi);
#if FEATURE_SD_PROBE
  LOGI("PERIPH", "SD", "%s", sd ? "card present" : "no card");
#endif
}

SemaphoreHandle_t spiMutex() { return g_spi; }

bool sdPresent() { return sd; }
void noteSd(bool present, uint32_t sizeMb) { sd = present; sdMb = sizeMb; }
bool loraPresent() { return lora; }

void toJson(JsonObject o) {
  o["ads1115"] = solar::present();
  o["lora"] = lora;
  o["sd_card"] = sd;
  if (sd) o["sd_size_mb"] = sdMb;
}
}  // namespace periph
