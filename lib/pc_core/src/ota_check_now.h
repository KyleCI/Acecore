#pragma once
#include <stdint.h>
#include <string.h>

namespace pc {
namespace otanow {

// Server -> device. The command pump forwards this and nothing else.
// Python json.dumps writes the exact UTF-8 text, space after the colon:
//   {"type": "ota_check_now"}
// No url, version, sha256, size, command_id, or firmware image. No ack.
// desired_state is VARCHAR(16) on device_commands, so the type is 13 characters.
// Firmware that does not know the type (2.5.42) ignores the frame.
// Firmware that does sends its normal ota_check. The server still answers
// ota_none while the target is awaiting, and ota_available only after the
// owner allows the download. The offer does not expire.
constexpr char kType[] = "ota_check_now";
static_assert(sizeof(kType) - 1 == 13, "OTA_CHECK_NOW is 13 characters");
static_assert(sizeof(kType) - 1 <= 16, "device_commands.desired_state is VARCHAR(16)");

// Due on the ota::service() pass after the frame handler drops the app lock
// (the main loop takes that same lock, then delay(2)). Not after
// OTA_CHECK_PERIOD_MS, and not after the 30 s post-connect settle.
constexpr uint32_t kCheckDelayMs = 0;

// While the socket is down, retry the armed check at this pace instead of the
// 5 s / 15 s periodic backoff.
constexpr uint32_t kRetryMs = 1000;

enum class Frame : uint8_t { Ignore, CheckNow };

inline Frame classify(const char *type) {
  if (type != nullptr && strcmp(type, kType) == 0) return Frame::CheckNow;
  return Frame::Ignore;
}

enum class ReplyKind : uint8_t { Other, None, Available };

inline ReplyKind replyKind(const char *type) {
  if (type == nullptr) return ReplyKind::Other;
  if (strcmp(type, "ota_available") == 0) return ReplyKind::Available;
  if (strcmp(type, "ota_none") == 0) return ReplyKind::None;
  return ReplyKind::Other;
}

// A download starts only from ota_available that answers an ota_check this
// device still has outstanding. The server sends that reply only after the
// owner allows it. ota_check_now, ota_none, and an ota_available with no
// check outstanding must not download, install, or restart.
inline bool mayInstall(bool checkOutstanding, ReplyKind reply) {
  return checkOutstanding && reply == ReplyKind::Available;
}

// Skip the 30 s settle and send ota_check on the socket that just delivered
// the frame. A periodic check (not due) keeps its own plan.
inline bool overSocket(bool checkNowDue, bool wsConnected) {
  return checkNowDue && wsConnected;
}

// One armed check. A second frame while this one is still armed does not
// stack (the server also keeps a single pending row). After sent(), a new
// frame — the interrupted download, allowed again — arms another check
// immediately. postpone() keeps a Wait from spinning the main loop.
class Gate {
 public:
  bool armed() const { return armed_; }
  uint32_t dueAt() const { return dueAt_; }
  bool due(uint32_t now) const { return armed_ && (int32_t)(now - dueAt_) >= 0; }

  bool arm(uint32_t now) {
    if (armed_) return false;
    armed_ = true;
    dueAt_ = now + kCheckDelayMs;
    return true;
  }

  void sent() { armed_ = false; }

  void postpone(uint32_t when) {
    if (armed_) dueAt_ = when;
  }

 private:
  bool armed_ = false;
  uint32_t dueAt_ = 0;
};

}  // namespace otanow
}  // namespace pc
