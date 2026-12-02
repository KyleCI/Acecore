#pragma once
#include <Arduino.h>
#include <SPI.h>

// Caller must own the radio mutex (or call before its worker starts).
inline void logLoraRegisters(const char *role, int cs) {
    const auto read = [cs](uint8_t address) {
        SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
        digitalWrite(cs, LOW);
        SPI.transfer(address & 0x7f);
        uint8_t value = SPI.transfer(0);
        digitalWrite(cs, HIGH);
        SPI.endTransaction();
        return value;
    };
    const uint32_t frf = (uint32_t(read(0x06)) << 16) |
                         (uint32_t(read(0x07)) << 8) | read(0x08);
    Serial.printf("[LoRa CONFIG] %s protocol=toggle-v1 frf=%06lX mc1=%02X mc2=%02X mc3=%02X sync=%02X preamble=%u iq=%02X iq2=%02X pa=%02X dac=%02X ocp=%02X mode=%02X\n",
        role, static_cast<unsigned long>(frf), read(0x1d), read(0x1e), read(0x26),
        read(0x39), (unsigned(read(0x20)) << 8) | read(0x21), read(0x33), read(0x3b),
        read(0x09), read(0x4d), read(0x0b), read(0x01));
}
