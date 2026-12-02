# AcePlug LoRa socket firmware 1.0.3-lora

AcePlug v0.1 smart socket over LoRa 433 MHz. Pairs with the collector 2.5.42 **only** when the collector is
flashed from a `*_lora` env (see `../platformio.ini`, e.g. `esp32dev_dsp011_35kw_lora`). The default 2.5.42 /
2.5.42-jbd collector images use ESP-NOW and LoRa is compiled out, so they cannot hear this plug.
For ESP-NOW plugs use `../aceplug-espnow-firmware`.

Source: AcePlug LoRa socket 1.0.3 (`aceplug_fw_v01_fix3`, 4 Nov 2026), unchanged apart from the relay pin
macro and the `-lora` version suffix. The older `../smart-socket-firmware` (1.0.0) is not this one.

## Radio (must match the collector; checked by `test/host/lora_socket_compat.sh`)
433 MHz, sync word 0xF1, SF9, BW 125 kHz, CR 4/5, preamble 12, CRC on, 20 dBm, DIO0 polled (no interrupt).
No encryption, no key, no pairing file: plain ASCII. The sync word is a public constant in the source.
Anyone on 433 MHz with the same profile can send commands to a socket (known limitation of the LoRa protocol).

## Protocol (collector side: `../lib/pc_core/src/lora_socket_proto.h`, `../src/sockets/sockets_lora.cpp`)
- Socket to collector, every 4-5 s and at once on alert/ACK:
  `<MAC12>,SOCKET CURRENT:<A>,SOCKET RELAY:<0|1>,FW:<ver>[,ACK:<cmdId>],LIM:<deciamps>[,ALERT:OVERCURRENT|,ALERT:LOCKOUT,TRIP CURRENT:<A>|,WARN:CURRENT_HIGH]`
- Collector to socket: `<MAC12>,RELAY_ON|RELAY_OFF|RESET_LOCKOUT,<cmdId>` and `<MAC12>,SET_LIMIT,<deciamps>,<cmdId>`.
  Command id: 1..47 chars of A-Z a-z 0-9 `-`. The socket remembers recent ids in NVS and acks duplicates without switching.
- Socket ID = its Wi-Fi MAC, 12 hex, no colons (Wi-Fi is then switched off). Pair from the app (Add socket) as before:
  a plug is registered in the collector registry once heard and chosen in the app.

## Behaviour
- Trip at >= 10.0 A (or the user limit if lower, SET_LIMIT 1..10 A): relay off, auto reclose after 15 s.
- 3 trips within 5 min: lockout, relay latched off, saved in NVS, survives reboot. Clear with BOOT (IO0) held 3 s
  or RESET_LOCKOUT from the app; the relay stays off until switched on.
- Warning at >= 8.0 A, clears below 7.0 A. RELAY_ON refused while tripped, locked out or during OTA.
- Current: ZMCT103 RMS, calibration 5.1, 0.70 A idle noise removed in quadrature, 0.15 A floor.

## Pins (AcePlug v0.1 CAD, firmware-proven)
| Function | GPIO |
|---|---|
| Relay | IO15 |
| Status LED | IO4 |
| ZMCT103 CT (ADC1) | IO35 |
| RFM NSS / RST / DIO0 | IO5 / IO25 / IO26 |
| SPI SCK / MISO / MOSI | IO18 / IO19 / IO23 (Arduino default) |
| Lockout reset | IO0 (BOOT, active low, hold 3 s) |

Pin ambiguity: some notes say the HW v0.2 board puts the relay on IO27. v0.1 (the board in use, Caleb 26 Oct 2026)
is IO15 and is the default. Only for a v0.2 board add `-D ACEPLUG_RELAY_PIN=27` to `build_flags`; no v0.2 image is built.

## Build and flash
    cd aceplug-lora-firmware
    pio run -e aceplug_lora
    pio run -e aceplug_lora -t upload --upload-port <port>      # first flash over USB
Fresh bring-up: flash the collector `*_lora` image first, then the plug within LoRa range, then Add socket in the app.
