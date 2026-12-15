#pragma once
// JK BMS native CAN protocol (250 kbit/s), as decoded by Caleb's "New Firmware Draft" bms.cpp
// (collector board v0.2, Caleb 15 Dec 2026: "BMS is over can"). Pure C++, host-tested.
// The accumulator fills the same pc::jk::Data the UART JK-PB parser fills, so telemetry,
// events, power policy and the console use one data path.
//
// Frames decoded (all need DLC 8, data frames only; the wrong standard/extended kind is ignored):
//   0x2F4      (11-bit) pack voltage le16 x 0.1 V, current le16 x 0.1 A - 400 A (+ charge), SOC byte 4.
//                       This frame publishes a reading (the draft's publish trigger).
//   0x5F4      (11-bit) byte 4 = average temperature + 50 C  -> tempC[0] (tempCount 1)
//   0x7F4      (11-bit) bytes 0..3 = alarm bits (le32), kept RAW in canAlarms(); NOT mapped to the
//                       JK UART alarm bits (different layout, unverified), so Data::alarms stays 0.
//   0x18F128F4 (29-bit) remaining capacity le16 x 0.1 Ah, full capacity le16 x 0.1 Ah
//   0x18F428F4 (29-bit) byte 6 = SOH %
//   0x18F528F4 (29-bit) byte 0 bit0 = charge MOS, bit1 = discharge MOS
// Not decoded (the draft does not either): 0x4F4 max/min cell, cell voltages, MOS temperature, cycles.
#include <stddef.h>
#include <stdint.h>
#include "jk_bms.h"

namespace pc {
namespace jkcan {

constexpr uint32_t kIdVic = 0x2F4, kIdCellMinMax = 0x4F4, kIdTemps = 0x5F4, kIdAlarm = 0x7F4;
constexpr uint32_t kIdCapacity = 0x18F128F4, kIdRuntime = 0x18F428F4, kIdStatus = 0x18F528F4;
constexpr uint32_t kBitrate = 250000;
constexpr int32_t kStatusDeadbandMa = 200;  // |I| <= 0.2 A is standby (draft CURRENT_DEADBAND)

struct Frame {
  uint32_t id = 0;
  bool extended = false, rtr = false;
  uint8_t dlc = 0;
  uint8_t data[8] = {};
};

enum class Feed : uint8_t { Ignored, Stored, Published, Rejected };
const char *feedName(Feed f);

class Accumulator {
 public:
  // Ignored: not a JK frame we decode (or wrong kind / short / RTR). Stored: field updated.
  // Published: a 0x2F4 frame completed a plausible reading, copy reading(). Rejected: 0x2F4
  // with an implausible value (SOC > 100 or 0 V); nothing is published.
  Feed feed(const Frame &f);
  const pc::jk::Data &reading() const { return d_; }
  uint32_t canAlarms() const { return alarms_; }
  bool sawAlarm() const { return sawAlarm_; }
 private:
  pc::jk::Data d_ = initial();
  uint32_t alarms_ = 0;
  bool sawAlarm_ = false;
  static pc::jk::Data initial();
};

}  // namespace jkcan
}  // namespace pc
