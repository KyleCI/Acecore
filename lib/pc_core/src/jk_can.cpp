#include "jk_can.h"

namespace pc {
namespace jkcan {
namespace {
inline uint16_t le16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
}  // namespace

const char *feedName(Feed f) {
  switch (f) {
    case Feed::Ignored: return "ignored";
    case Feed::Stored: return "stored";
    case Feed::Published: return "published";
    case Feed::Rejected: return "rejected";
  }
  return "?";
}

pc::jk::Data Accumulator::initial() {
  pc::jk::Data d;
  d.cellCount = 0;       // JK CAN cell frames are not decoded: never publish a 0 V cell list
  d.tempCount = 0;       // until 0x5F4 arrives
  d.hasMosTemp = false;  // not sent over JK CAN
  d.hasSoh = false;      // until 0x18F428F4 arrives
  d.alarms = 0;
  return d;
}

Feed Accumulator::feed(const Frame &f) {
  if (f.rtr || f.dlc < 8) return Feed::Ignored;
  const uint8_t *b = f.data;
  if (!f.extended) {
    switch (f.id) {
      case kIdVic: {
        const uint32_t packMv = static_cast<uint32_t>(le16(&b[0])) * 100u;
        const int32_t currentMa = (static_cast<int32_t>(le16(&b[2])) - 4000) * 100;
        const uint8_t soc = b[4];
        if (soc > 100 || packMv == 0) return Feed::Rejected;
        d_.packMv = packMv;
        d_.currentMa = currentMa;
        d_.soc = soc;
        d_.powerMw = static_cast<int32_t>(static_cast<int64_t>(packMv) * currentMa / 1000);
        d_.status = currentMa > kStatusDeadbandMa ? 1 : currentMa < -kStatusDeadbandMa ? 2 : 0;
        return Feed::Published;
      }
      case kIdTemps:
        d_.tempC[0] = static_cast<float>(b[4]) - 50.0f;
        d_.tempCount = 1;
        return Feed::Stored;
      case kIdAlarm:
        alarms_ = static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8) |
                  (static_cast<uint32_t>(b[2]) << 16) | (static_cast<uint32_t>(b[3]) << 24);
        sawAlarm_ = true;
        return Feed::Stored;
      default: return Feed::Ignored;
    }
  }
  switch (f.id) {
    case kIdCapacity:
      d_.remainMah = static_cast<int32_t>(le16(&b[0])) * 100;
      d_.fullMah = static_cast<uint32_t>(le16(&b[2])) * 100u;
      return Feed::Stored;
    case kIdRuntime:
      d_.soh = b[6];
      d_.hasSoh = true;
      return Feed::Stored;
    case kIdStatus:
      d_.chargeMos = (b[0] & 0x01) != 0;
      d_.dischargeMos = (b[0] & 0x02) != 0;
      return Feed::Stored;
    default: return Feed::Ignored;
  }
}

}  // namespace jkcan
}  // namespace pc
