#pragma once
// Build-time configuration. Override any of these with -D in platformio.ini.
// Nothing secret lives here: credentials are provisioned into NVS at the
// factory (see README "Provisioning").

#ifndef POWERCELL_FIRMWARE_VERSION
#define POWERCELL_FIRMWARE_VERSION "2.5.11"
#endif
#ifndef POWERCELL_FIRMWARE_KIND
#define POWERCELL_FIRMWARE_KIND "collector"
#endif
#ifndef POWERCELL_HARDWARE_MODEL
#define POWERCELL_HARDWARE_MODEL "esp32dev"  // unset default. Product images override this with -D.
#endif

// ---- Local HTTP API ---------------------------------------------------------
// AsyncWebServer port for /, /data, /login and the /v2/* setup API (GET /v2/setup/info).
// mDNS advertises _http._tcp on this port once the station is on the home network.
#ifndef LOCAL_HTTP_PORT
#define LOCAL_HTTP_PORT 80
#endif

// ---- Backend ---------------------------------------------------------------
// Defaults = live cloud api-dev (Caleb 2026-10-26). Override via platformio.ini:
//   the four product images → api-dev.acecore.tech
// Product images set POWERCELL_HARDWARE_MODEL to pc-stm01-* or pc-dsp011-*.
#ifndef POWERCELL_WS_HOST
#define POWERCELL_WS_HOST "api-dev.acecore.tech"
#endif
#ifndef POWERCELL_WS_PORT
#define POWERCELL_WS_PORT 443
#endif
#ifndef POWERCELL_WS_TLS
#define POWERCELL_WS_TLS 1
#endif
#ifndef POWERCELL_WS_PATH
#define POWERCELL_WS_PATH "/ws/device"
#endif
#ifndef POWERCELL_OTA_BASE_URL_DEFAULT
#define POWERCELL_OTA_BASE_URL_DEFAULT "https://api-dev.acecore.tech"
#endif

// ---- Dev build guard ---------------------------------------------------------
// Cleartext ws:// and http:// OTA exist only when POWERCELL_DEV_INSECURE=1
// (allowed only with POWERCELL_DEV_BUILD=1). Every
// other env — including default Upload to api-dev — is TLS-only.
#ifndef POWERCELL_DEV_BUILD
#define POWERCELL_DEV_BUILD 0
#endif
#ifndef POWERCELL_DEV_INSECURE
#define POWERCELL_DEV_INSECURE 0
#endif
#if POWERCELL_DEV_INSECURE && !POWERCELL_DEV_BUILD
#error "POWERCELL_DEV_INSECURE is only allowed with POWERCELL_DEV_BUILD"
#endif
#if !POWERCELL_WS_TLS && !POWERCELL_DEV_INSECURE
#error "Cleartext WebSocket (POWERCELL_WS_TLS=0) needs POWERCELL_DEV_INSECURE=1"
#endif
#define POWERCELL_OTA_ALLOW_HTTP POWERCELL_DEV_INSECURE

// ---- Collector board v0.2 (Caleb 15 Dec 2026, include/pins_v02.h) -----------
// IO34 is LoRa DIO0 (no BAT_SENSE ADC) and there is no SD chip select on v0.2.
#ifndef POWERCELL_BOARD_V02
#define POWERCELL_BOARD_V02 0
#endif
#if POWERCELL_BOARD_V02
#ifndef FEATURE_SD_PROBE
#define FEATURE_SD_PROBE 0
#endif
#ifndef FEATURE_BAT_SENSE_ADC
#define FEATURE_BAT_SENSE_ADC 0
#endif
#endif

// ---- Feature flags ---------------------------------------------------------
// Fitted on every board (hardware VP, Dubem reference): JK-BMS on UART2,
// ADS1115 PV sensing on I2C, SX1278 LoRa. These are required parts; if one
// does not answer, the firmware logs it and reports its fields as null.
#ifndef FEATURE_LORA              // SX127x 433 MHz on the LoRa header (CS IO4, RST IO26, DIO0 not used)
#define FEATURE_LORA 1
#endif
#ifndef FEATURE_STM32             // UART1 text/framed link. v0.1.1 has no STM32.
#define FEATURE_STM32 1
#endif
#ifndef POWERCELL_DSP011
#define POWERCELL_DSP011 0
#endif
#if POWERCELL_DSP011 && FEATURE_STM32
#error "hardware v0.1.1 is not connected to an STM32"
#endif
// 2.5.38 (Caleb 18 Nov 2026 18:08 WAT): every board, DSP v0.1.1 included, has the SX1278 LoRa
// module fitted. DSP images build with FEATURE_LORA=1: same header pins as the STM boards
// (shared SPI 18/19/23, LoRa CS IO4, RESET IO26, DIO0 not used), SD keeps its own CS IO5.
// BMS driver (2.5.35). One selector for every board:
//   POWERCELL_BMS_JBD=1 -> JBD / Xiaoxiang UART poller at JBD_BMS_BAUD (9600 8N1), Serial2 RX17/TX16.
//   POWERCELL_BMS_JBD=0 -> JK-PB 300-byte stream listener at JK_BMS_BAUD (115200 8N1), Serial2 RX17/TX16.
// DSP_BMS_JKPB is the older DSP-only flag. It now defaults to the opposite of
// POWERCELL_BMS_JBD and must agree with it when both are given.
#ifndef POWERCELL_BMS_JBD
#define POWERCELL_BMS_JBD 0
#endif
#ifndef DSP_BMS_JKPB
#if POWERCELL_DSP011 && !POWERCELL_BMS_JBD
#define DSP_BMS_JKPB 1
#else
#define DSP_BMS_JKPB 0
#endif
#endif
#if DSP_BMS_JKPB && !POWERCELL_DSP011
#error "DSP_BMS_JKPB is only valid on POWERCELL_DSP011 builds"
#endif
#if POWERCELL_DSP011 && (DSP_BMS_JKPB == POWERCELL_BMS_JBD)
#error "DSP builds: set exactly one of DSP_BMS_JKPB=1 (JK-PB) or POWERCELL_BMS_JBD=1 (JBD)"
#endif
// Unified selector used by the code: 1 = JK-PB listener, 0 = JBD poller.
#if POWERCELL_BMS_JBD
#define POWERCELL_BMS_JKPB 0
#else
#define POWERCELL_BMS_JKPB 1
#endif
// 2.5.46-v02 (Caleb 15 Dec 2026, "BMS is over can"): on collector board v0.2 the JK BMS is read over
// CAN (ESP32 TWAI, TX IO5 / RX IO4, 250 kbit/s, src/bms.cpp + lib/pc_core/src/jk_can.*). UART2 17/16 is
// not used by v0.2 images. 2.5.47-v02 (Caleb 16 Dec 2026, "no jbd"): v0.2 is JK over CAN only.
#ifndef POWERCELL_BMS_JK_CAN
#define POWERCELL_BMS_JK_CAN (POWERCELL_BOARD_V02 && POWERCELL_BMS_JKPB)
#endif
#if POWERCELL_BMS_JK_CAN && !(POWERCELL_BOARD_V02 && POWERCELL_BMS_JKPB)
#error "POWERCELL_BMS_JK_CAN needs collector board v0.2 and the JK BMS"
#endif
#if POWERCELL_BOARD_V02 && POWERCELL_BMS_JBD
#error "Collector board v0.2 is JK over CAN only: no JBD v0.2 image (Caleb 16 Dec 2026)"
#endif
// 2.5.40 (Caleb 19 Nov 2026 14:31 WAT): smart sockets over ESP-NOW, LoRa off, on all six images
// (platformio.ini ${common.socket_link}: FEATURE_LORA=0 FEATURE_ESPNOW_SOCKETS=1). The LoRa code stays
// in the tree; to go back, swap ${common.socket_link} for ${common.socket_link_lora}.
#ifndef FEATURE_ESPNOW_SOCKETS    // smart sockets over ESP-NOW (sockets_espnow.cpp); keys from NVS espnow_keys
#define FEATURE_ESPNOW_SOCKETS 0
#endif
#ifndef FEATURE_SD_PROBE          // optional SD card on CS2 (IO14), detected at boot
#define FEATURE_SD_PROBE 1
#endif
#ifndef FEATURE_BAT_SENSE_ADC     // IO34 BAT_SENSE (copy of STM32 PA3): last-resort pack voltage
#define FEATURE_BAT_SENSE_ADC 1
#endif
#ifndef FEATURE_STM32_NRST        // IO26 -> 1k -> STM32 NRST bodge. Not possible while LoRa uses IO26.
#define FEATURE_STM32_NRST 0
#endif
// Status LED mapping. The Dubem/1.0.x code drives RED=IO13, YELLOW=IO12; the
// schematic labels IO12 "R" and IO13 "Y". Keep the old-code mapping (1) until
// Caleb confirms on a board; set 0 for the schematic labels.
#ifndef LED_MAP_OLD_CODE
#define LED_MAP_OLD_CODE 1
#endif

// ---- JK-BMS (JK-PB series, 300-byte 55 AA EB 90 frames) ----------------------
#ifndef JK_BMS_BAUD
#define JK_BMS_BAUD 115200        // 8N1
#endif
#define JK_BMS_STALE_MS 10000     // no valid frame for this long = BMS offline, fields null (JK and JBD)
// ---- JBD / Xiaoxiang UART BMS (DD A5 03 00 FF FD 77 request/response) --------
#ifndef JBD_BMS_BAUD
#define JBD_BMS_BAUD 9600         // 8N1, the JBD UART/RS485 default
#endif
#ifndef JBD_POLL_MS
#define JBD_POLL_MS 2000          // one 0x03 + 0x04 poll; 5 misses before JK_BMS_STALE_MS
#endif
#define PACK_V_CROSSCHECK_TOL 1.5f  // V; BMS vs STM32 pack voltage disagreement flag

// ---- LoRa (must match the smart-socket transmitters) -------------------------
#define LORA_FREQUENCY 433E6
#define LORA_SYNC_WORD 0xF1
#define LORA_SF 9
#define LORA_BW 125000
#define LORA_CR 5
#define LORA_PREAMBLE 12
#ifndef FEATURE_LORA_SOCKETS      // smart sockets over LoRa (Dubem protocol); needs FEATURE_LORA
#define FEATURE_LORA_SOCKETS (FEATURE_LORA && !FEATURE_ESPNOW_SOCKETS)
#endif
#if FEATURE_LORA_SOCKETS && !FEATURE_LORA
#error "FEATURE_LORA_SOCKETS requires FEATURE_LORA"
#endif
#if FEATURE_LORA_SOCKETS && FEATURE_ESPNOW_SOCKETS
#error "pick one smart-socket transport"
#endif

// ---- STM32 link ------------------------------------------------------------
// 0 = legacy text lines at 9600 (current STM32 firmware)
// 1 = framed binary protocol at 115200 (agreed v1, once the STM32 side ships it)
#ifndef STM32_LINK_PROTOCOL
#define STM32_LINK_PROTOCOL 0
#endif
#define STM32_LEGACY_BAUD 9600
#define STM32_FRAMED_BAUD 115200
#define STM32_STALE_MS 6000          // status older than this is reported as stale
#define STM32_POLL_MS 1000           // framed mode: poll get_status if no push arrived
#define STM32_CMD_TIMEOUT_MS 200
#ifndef STM32_SET_MODE_TIMEOUT_MS
#define STM32_SET_MODE_TIMEOUT_MS 3000  // STM32 ACKs set_mode only once applied
#endif
#define STM32_CMD_RETRIES 3

// ---- Timings ---------------------------------------------------------------
#define TELEMETRY_PERIOD_MS 5000
#define TELEMETRY_LOW_POWER_MS 60000  // battery critical latched; the 30 s snapshot keeps the backend online window
#define BACKEND_ONLINE_WINDOW_S 45   // PR #6: online = a message within 45 s; telemetry must stay well under it
static_assert(TELEMETRY_PERIOD_MS < BACKEND_ONLINE_WINDOW_S * 1000 / 3, "telemetry interval too long for the backend online window");
#define SNAPSHOT_PERIOD_MS 30000
#define WIFI_CONNECT_TIMEOUT_MS 20000
#ifndef AP_FALLBACK_MIN
#define AP_FALLBACK_MIN 5             // reopen the hotspot after this many minutes without the router (2.1 decision)
#endif
#define WIFI_TEST_TIMEOUT_MS 20000    // /v2/wifi/test
#define NTP_LOG_PERIOD_MS 10000
#define OTA_HEALTHY_MS 30000          // continuous healthy time before an OTA image is marked valid
#define OTA_LAN_HEALTHY_MS 180000     // hotspot_only (no cloud): 3 min healthy local run confirms an image (lan_ota.h)
#ifndef OTA_LAN_IDLE_MS
#define OTA_LAN_IDLE_MS 30000         // a POST /ota upload with no data this long is aborted
#endif
#define OTA_VERIFY_DEADLINE_MS 300000 // roll back if never healthy within 5 min of first boot
#define OTA_CHECK_PERIOD_MS 300000

// ---- Offline queue ---------------------------------------------------------
#define OFFLINE_QUEUE_CAPACITY 32
#define OFFLINE_BATCH_MAX 8
#define OFFLINE_CHECKPOINT_MS 30000   // routine events reach NVS at most every 30 s

#define WS_PING_MS 15000
#define WS_PONG_TIMEOUT_MS 10000
#define WS_PING_MISSES 2
#define LOOP_SLOW_MS 500              // log a main-loop pass longer than this (ws.loop starvation)
#define WS_MAX_MESSAGE 16384          // matches backend frame limit
