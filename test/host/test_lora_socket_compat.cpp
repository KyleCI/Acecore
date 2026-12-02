// Collector 2.5.42 LoRa socket link <-> AcePlug LoRa socket 1.0.3-lora (aceplug-lora-firmware) compatibility.
// Host only, no radio. Checks: (1) radio profile constants match on both sides, (2) telemetry strings in the exact
// format the socket prints (aceplug-lora-firmware/src/main.cpp sendTelemetry) parse in the collector, (3) commands the
// collector builds satisfy the socket's handleCommand rules (verb, id match, command id charset / length, limits).
// Run by lora_socket_compat.sh, which also greps the socket source for the strings used here.
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cctype>
#include <string>
#include "config.h"
#include "powercell_lora_profile.h"   // socket side, aceplug-lora-firmware/include
#include "lora_socket_proto.h"
using namespace pc::lora;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static_assert(PowercellLoRa::spreadingFactor == LORA_SF, "SF");
static_assert(PowercellLoRa::bandwidth == LORA_BW, "BW");
static_assert(PowercellLoRa::codingRate == LORA_CR, "CR");
static_assert(PowercellLoRa::preambleLength == LORA_PREAMBLE, "preamble");
static_assert(LORA_FREQUENCY == 433E6, "433 MHz");
static_assert(LORA_SYNC_WORD == 0xF1, "sync word");

// Mirror of the socket's handleCommand() acceptance rules (aceplug-lora-firmware/src/main.cpp).
struct Accepted { bool ok = false; bool on = false, reset = false; int limit = 0; std::string id; };
static Accepted socketAccepts(const std::string &mine, const std::string &packet) {
  Accepted a; size_t comma = packet.find(','); if (comma == 0 || comma == std::string::npos) return a;
  std::string target = packet.substr(0, comma), action = packet.substr(comma + 1);
  auto ieq = [](const std::string &x, const std::string &y) { if (x.size() != y.size()) return false; for (size_t i = 0; i < x.size(); ++i) if (toupper((unsigned char)x[i]) != toupper((unsigned char)y[i])) return false; return true; };
  if (!ieq(target, mine)) return a;
  std::string cid;
  auto starts = [&](const char *p) { return action.compare(0, strlen(p), p) == 0; };
  if (starts("SET_LIMIT,")) { std::string rest = action.substr(10); size_t c2 = rest.find(','); if (c2 == 0 || c2 == std::string::npos) return a;
    int l = atoi(rest.substr(0, c2).c_str()); if (l <= 0) return a; a.limit = l < 10 ? 10 : l > 100 ? 100 : l; cid = rest.substr(c2 + 1); }
  else if (starts("RESET_LOCKOUT,")) { a.reset = true; cid = action.substr(14); }
  else if (starts("RELAY_ON,")) { a.on = true; cid = action.substr(9); }
  else if (starts("RELAY_OFF,")) { cid = action.substr(10); }
  else return a;
  if (cid.empty() || cid.size() > 47) return a;
  for (char c : cid) if (!isalnum((unsigned char)c) && c != '-') return a;
  a.id = cid; a.ok = true; return a;
}

int main() {
  const char *mac = "A0B1C2D3E4F5";
  char buf[200]; SocketPacket k;
  // Telemetry as printed by sendTelemetry(): "<id>,SOCKET CURRENT:%.3f,SOCKET RELAY:%d,FW:%s[,ACK:%s],LIM:%u[alert]"
  snprintf(buf, sizeof buf, "%s,SOCKET CURRENT:%.3f,SOCKET RELAY:%d,FW:%s,LIM:%u", mac, 1.234, 1, "1.0.3-lora", 100u);
  CHECK(parseSocketPacket(buf, strlen(buf), k) && !strcmp(k.id, mac) && fabs(k.current - 1.234) < 1e-3 && k.relay == 1 && !strcmp(k.fw, "1.0.3-lora") && k.hasLimit && k.limitDa == 100 && !k.ack[0] && !k.overcurrent && !k.warning && !k.lockout);
  snprintf(buf, sizeof buf, "%s,SOCKET CURRENT:%.3f,SOCKET RELAY:%d,FW:%s,ACK:%s,LIM:%u", mac, 0.0, 0, "1.0.3-lora", "g00a1b2-7", 80u);
  CHECK(parseSocketPacket(buf, strlen(buf), k) && !strcmp(k.ack, "g00a1b2-7") && k.relay == 0 && k.limitDa == 80);
  snprintf(buf, sizeof buf, "%s,SOCKET CURRENT:%.3f,SOCKET RELAY:%d,FW:%s,LIM:%u,ALERT:OVERCURRENT", mac, 10.4, 0, "1.0.3-lora", 100u);
  CHECK(parseSocketPacket(buf, strlen(buf), k) && k.overcurrent && !k.lockout);
  snprintf(buf, sizeof buf, "%s,SOCKET CURRENT:%.3f,SOCKET RELAY:%d,FW:%s,LIM:%u,WARN:CURRENT_HIGH", mac, 8.2, 1, "1.0.3-lora", 100u);
  CHECK(parseSocketPacket(buf, strlen(buf), k) && k.warning && !k.overcurrent);
  snprintf(buf, sizeof buf, "%s,SOCKET CURRENT:%.3f,SOCKET RELAY:%d,FW:%s,ACK:%s,LIM:%u,ALERT:LOCKOUT,TRIP CURRENT:%.3f", mac, 0.0, 0, "1.0.3-lora", "g1-3", 100u, 10.512);
  CHECK(parseSocketPacket(buf, strlen(buf), k) && k.lockout && k.hasTripCurrent && fabs(k.tripCurrent - 10.512) < 1e-3 && !strcmp(k.ack, "g1-3"));
  // Collector commands -> socket acceptance. Collector command ids look like g%06lx-%lu.
  char id[24]; snprintf(id, sizeof id, "g%06lx-%lu", 0xabcdefUL, 4294967295UL);
  size_t n = buildRelayCommand(mac, true, id, buf, sizeof buf);
  CHECK(n > 0); Accepted a = socketAccepts(mac, buf); CHECK(a.ok && a.on && a.id == id);
  n = buildRelayCommand("a0b1c2d3e4f5", false, id, buf, sizeof buf);          // lower-case id still matches (equalsIgnoreCase)
  a = socketAccepts(mac, buf); CHECK(n > 0 && a.ok && !a.on && a.id == id);
  n = buildResetLockoutCommand(mac, id, buf, sizeof buf); a = socketAccepts(mac, buf); CHECK(n > 0 && a.ok && a.reset && !a.on);
  n = buildSetLimitCommand(mac, 80, id, buf, sizeof buf); a = socketAccepts(mac, buf); CHECK(n > 0 && a.ok && a.limit == 80);
  n = buildSetLimitCommand(mac, 5, id, buf, sizeof buf); a = socketAccepts(mac, buf); CHECK(n > 0 && a.ok && a.limit == 10);    // clamp 10..100 both sides
  n = buildSetLimitCommand(mac, 250, id, buf, sizeof buf); a = socketAccepts(mac, buf); CHECK(n > 0 && a.ok && a.limit == 100);
  n = buildRelayCommand(mac, true, id, buf, sizeof buf); CHECK(!socketAccepts("FFFFFFFFFFFF", buf).ok);   // other socket ignores it
  CHECK(buildRelayCommand(mac, true, "bad id", buf, sizeof buf) == 0);
  std::printf(fails ? "lora_socket_compat: %d FAILED\n" : "lora_socket_compat: all checks passed\n", fails);
  return fails != 0;
}
