#include "solar.h"
#include "live.h"
#include "unit_model.h"
#include "power_guard.h"
#include "console.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include "config.h"
#include "log.h"
#include "net.h"
#include "onboarding.h"
#include "ota.h"
#include "settings.h"
#include "sockets/sockets.h"
#include "stm32_link.h"
#include "web_local.h"
#include <WiFi.h>
#include "backend_ws.h"
#include "gateway.h"
#include "bms.h"
#include "pins.h"
#include "devauth.h"
#include "factory_id.h"
#include "dsp011_log.h"
#include "payment_lock.h"
#include "grid_sense.h"
#include "dsp_thermal.h"
#include "dsp011_pzem.h"
#include "pzem_route.h"
#include "telemetry.h"
#include "heapguard.h"

namespace console {
namespace {
char line[600];
size_t len = 0;
bool overflow = false;
uint32_t resetArmedAt = 0;

bool isSecretKey(const String &k) {
  return k == "api_key" || k == "dev_secret" || k == "device_secret" || k == "ap_pass" || k == "admin_tok" || k == "espnow_keys" || k == "ota_url";
}

void info() {
  const auto &id = settings::id();
  bool locked = settings::provisioningLocked();
  Serial.printf("device_id=%s mac=%s gateway=%s fw=%s\n", id.deviceId, id.macColon, id.gatewayName, ota::version());
  // v15 factory identity (the secret value is never printed here; see SECRET)
  String ser = fid::serial();
  Serial.printf("serial=%s ssid=%s secret=%s secret_reported=%d reset_pending=%d clock_trusted=%d\n", ser.length() ? ser.c_str() : "unset",
                id.apSsid, fid::hasSecret() ? "set" : "MISSING", fid::secretReported(), fid::resetInfo().pending, devauth::clockTrusted());
  // v12: tokens are never printed, only set/missing
  // v17: one factory identity secret (see secret= on the line above); no separate dev_secret=
  Serial.printf("local_token=%s\n", settings::localTokenFingerprint().length() ? "set" : "missing");
  Serial.printf("api_key=%s wifi_ssid=%s locked=%d\n",
                settings::apiKey().length() ? "set" : "MISSING",
                settings::wifiSsid().c_str(), locked);
  { const pc::live::Model *m = unitmodel::get();
    Serial.printf("model=%s rated_kva=%.1f usable_kw=%.2f\n", m ? m->code : "unset", m ? m->ratedKva : 0.0f, m ? m->usableKw : 0.0f); }
  // OTA identity. Separate from model= above, which is the NVS PC3K/PC3_5K/PC5K/PC10K/PC1_5K setting.
  Serial.printf("hardware_model=%s\n", POWERCELL_HARDWARE_MODEL);
#if POWERCELL_BOARD_V02
  Serial.printf("board=v0.2 stm32 rx=%d tx=%d boot_select=%d nrst=%d relay=%d lights=%d i2c sda=%d scl=%d lora cs=%d rst=%d dio0=%d can rx=%d tx=%d\n",
                PIN_STM32_RX, PIN_STM32_TX, PIN_STM32_BOOT_SELECT, PIN_STM32_NRST, PIN_RELAY, PIN_PWR_LIGHT, PIN_I2C_SDA, PIN_I2C_SCL,
                PIN_LORA_CS, PIN_LORA_RST, PIN_LORA_DIO0, PIN_CAN_RX, PIN_CAN_TX);
#endif
#if POWERCELL_BMS_JK_CAN
  { bool seen = false; const uint32_t ca = bms::canAlarmRaw(&seen);
    Serial.printf("bms=JK-CAN bitrate=250000 can_tx=%d can_rx=%d can_alarm_raw=%s0x%08lX\n", PIN_CAN_TX, PIN_CAN_RX, seen ? "" : "(none yet) ",
                  (unsigned long)ca); }
#else
  Serial.printf("bms=%s baud=%lu rx=%d tx=%d\n", POWERCELL_BMS_JKPB ? "JK-PB" : "JBD",
                (unsigned long)PIN_BMS_BAUD, PIN_BMS_RX, PIN_BMS_TX);  // 2.5.35: every image
#endif
#if POWERCELL_DSP011
  {
    DspThermalReading t;
    const bool tok = dspThermalRead(&t);
    char tc[16];
    if (tok) snprintf(tc, sizeof tc, "%.1f", t.temp_c); else snprintf(tc, sizeof tc, "null");
    Serial.printf("thermal=ntc10k ntc_pin=%d fan_pin=%d temperature_c=%s fault=%d fan_on=%d ntc_mv=%.0f over_temp_cutoff=%d\n", PIN_NTC,
                  PIN_FAN, tc, t.sampled ? (int)powercell::thermal::sensorFaulted(t.sampled, t.fault, t.age_ms) : -1,
                  t.sampled ? (int)t.fan_on : -1, t.sampled ? t.mv : 0.0f, (int)powerguard::overTempLatched());
  }
#endif
  Serial.printf("ap_ssid=%s wifi_state=%s hotspot=%d\n", id.apSsid, net::stateName(), net::apActive());
  String ofp = onboarding::fingerprint();
  Serial.printf("onboarding=2 passcode=%s default=%d claimed=%d fingerprint=%s\n", onboarding::passcodeSet() ? "set" : "unset",
                onboarding::passcodeDefault(), onboarding::claimed(), ofp.length() ? ofp.c_str() : "null");
  if (!locked) {
    // Factory label step only. After LOCK these are never printed again.
    String adm = settings::localAdminToken();
    String admMask = adm.length() >= 8 ? "set(..." + adm.substring(adm.length() - 4) + ")" : adm.length() ? "set" : "missing";
    Serial.printf("LABEL ap_pass=%s admin_token=%s\n", settings::apPassword().c_str(), admMask.c_str());
    Serial.printf("LABEL %s\n", onboarding::labelLine().c_str());
    Serial.printf("LABEL_QR WIFI:T:WPA;S:%s;P:%s;;\n", id.apSsid, settings::apPassword().c_str());
  }
}

void set(const String &key, const String &value) {
  if (isSecretKey(key) && settings::provisioningLocked()) { Serial.println("ERR locked; FACTORY_WIPE first"); return; }
  bool ok = false;
  if (key == "passcode") { Serial.println("ERR v15: no factory passcode; the customer sets it in app setup"); return; }
  if (key == "model") {
    // 2.5.4: allowed after LOCK (USB = physical presence; not a secret). Applies at once.
    ok = unitmodel::set(value);
    const pc::live::Model *m = unitmodel::get();
    if (ok && m) Serial.printf("OK model=%s rated_kva=%.1f usable_kw=%.2f\n", m->code, m->ratedKva, m->usableKw);
    else Serial.println(ok ? "OK model unset" : "ERR model must be PC3K|PC3_5K|PC5K|PC10K|PC1_5K|none");
    return;
  }
  if (key == "stm32_proto") {
    Preferences p;
    if ((value == "0" || value == "1") && p.begin("pc_cfg", false)) { ok = p.putUChar("stm32_proto", value.toInt()); p.end(); }
  } else if (key == "espnow_keys") ok = settings::setEspnowKeys(value);
  else if (key == "local_tok") {
    // Allowed after LOCK too: USB access is physical presence, and setting it reveals nothing.
    ok = settings::setLocalToken(value);
    if (ok) { web::tokenChanged(); Serial.println("OK local_token set"); return; }
  } else if (key == "device_secret") {
    String v = value; v.trim(); v.toLowerCase();
    // v15 rework/rotate: the station already holds this value, so it counts as reported.
    ok = settings::validCloudSecret(v) && fid::setSecretHex(v);
    Serial.println(ok ? "OK device_secret set (reboot to apply)" : "ERR device_secret must be 64 hex");
    return;
  } else if (key == "dev_secret") {
    // v17: merged into factory identity (SECRET / SET device_secret). Refuse so operators do not
    // think a second HMAC key still exists. Value is never stored or logged.
    Serial.println("ERR v17: use SECRET or SET device_secret (factory identity); dev_secret merged");
    return;
  }
  else if (key == "ota_url") ok = (value.startsWith("https://") || (POWERCELL_OTA_ALLOW_HTTP && value.startsWith("http://"))) && value.indexOf('@') < 0 && settings::setString("ota_url", value);
  else if (key == "ap_pass") ok = value.length() >= 8 && value.length() <= 63 && fid::setApPass(value) && settings::setString("ap_pass", "");
  else if (key == "admin_tok") ok = value.length() >= 16 && settings::setString("admin_tok", value);
  else if (key == "api_key") ok = value.length() <= 256 && value.indexOf('\r') < 0 && settings::setString("api_key", value);
  else if (key == "gw_name") ok = value.length() > 0 && value.length() < 24 && settings::setString("gw_name", value);
  else if (key == "wifi_ssid") ok = value.length() <= 32 && settings::setString("wifi_ssid", value);
  else if (key == "wifi_pass") ok = value.length() <= 63 && settings::setString("wifi_pass", value);
  Serial.println(ok ? "OK (reboot to apply)" : "ERR invalid key or value");
}

void otaConfig(const String &json) {  // 1.0.x factory format
  if (settings::provisioningLocked()) { Serial.println("ERR locked"); return; }
  JsonDocument d;
  if (deserializeJson(d, json)) { Serial.println("ERR json"); return; }
  if (d["base_url"].is<const char *>()) set("ota_url", d["base_url"].as<String>());
  // "token" (1.0.x 64-hex OTA bearer) is obsolete: the backend OTA now takes API_KEY as Bearer.
  if (d["local_token"].is<const char *>()) set("local_tok", d["local_token"].as<String>());
  if (d["api_key"].is<const char *>()) set("api_key", d["api_key"].as<String>());
  if (d["ssid"].is<const char *>()) { set("wifi_ssid", d["ssid"].as<String>()); set("wifi_pass", d["password"] | ""); }
}

void stm32(const String &arg) {
  if (arg == "STATUS") {
    pc::Stm32Status s; uint32_t age = 0;
    if (!stm32link::status(s, &age)) { Serial.println("no status yet"); return; }
    Serial.printf("sys=%s sw=%s chr=%s bat=%.2fV/%u%% grid=%.1fV temp=%.1fC vout=%.1f iout=%.2f fault=0x%08lX age=%lums\n",
                  pc::sysStateName(s.sys), pc::switchName(s.sw), pc::chargeName(s.chr), s.bat_v, s.bat_pct, s.grid_v, s.temp_c,
                  s.vout, s.iout, (unsigned long)s.fault, (unsigned long)age);
    if (s.has_ext) Serial.printf("restarts=%u xfer=0x%02X chg=%.2fA mod=%.4f up=%lus\n", s.restart_count, s.transfer_flags,
                                 s.chg_current, s.mod_index, (unsigned long)s.uptime_s);
  } else if (arg.startsWith("MODE ")) {
    String m = arg.substring(5); m.toLowerCase();
    int mode = m == "off" ? 0 : m == "grid" ? 1 : m == "inverter" ? 2 : m == "auto" ? 3 : -1;
    if (mode < 0) { Serial.println("ERR mode"); return; }
    Serial.println(stm32link::resultName(stm32link::setMode(static_cast<pc::frame::Mode>(mode))));
  } else if (arg == "FAULT_RESET") Serial.println(stm32link::resultName(stm32link::faultReset()));
  else if (arg == "VERSION") {
    uint32_t fw = 0; uint8_t pv = 0;
    auto r = stm32link::getVersion(fw, pv);
    Serial.printf("%s fw=0x%08lX proto=%u\n", stm32link::resultName(r), (unsigned long)fw, pv);
  } else Serial.println("ERR STM32 STATUS|MODE x|FAULT_RESET|VERSION");
}

// STM32 v2.1 read-only text queries (legacy 9600 link) for the station.
void stmText(const char *cmd, const char *prefix) {
  char out[100];
  auto r = stm32link::textQuery(cmd, prefix, out, sizeof out);
  if (r == stm32link::Result::Ok || r == stm32link::Result::Nack) Serial.println(out);
  else Serial.printf("ERR stm32 %s\n", stm32link::resultName(r));
}

// SELFTEST: one JSON line for the factory station.
void selftest() {
  JsonDocument d;
  d["type"] = "selftest";
  d["serial"] = fid::serial().length() ? fid::serial() : String();
  if (!fid::serial().length()) d["serial"] = nullptr;
  d["fw"] = ota::version();
  d["mac"] = settings::id().macColon;
  d["secret"] = fid::hasSecret(); d["secret_reported"] = fid::secretReported();
  d["locked"] = settings::provisioningLocked();
  if (const pc::live::Model *m = unitmodel::get()) d["model"] = m->code; else d["model"] = nullptr;
  // BMS over Serial2 (JK-PB stream or JBD poll, see POWERCELL_BMS_JKPB)
  pc::jk::Data b; uint32_t age = 0;
  bms::Stats bs = bms::stats();
  bool bok = bms::read(b, &age);
  JsonObject jb = d["bms"].to<JsonObject>();
  jb["online"] = bms::online(); jb["frame_valid"] = bok;
  jb["frames"] = bs.frames; jb["ok"] = bs.ok; jb["checksum_errors"] = bs.checksumErrors; jb["bad_frames"] = bs.badFrames; jb["timeouts"] = bs.timeouts;
  if (bok) {
    jb["age_ms"] = age; jb["cells"] = b.cellCount; jb["cell_diff_mv"] = b.cellDiffMv; jb["pack_mv"] = b.packMv; jb["soc"] = b.soc;
    if (b.tempCount > 0) jb["temp1_c"] = b.tempC[0]; else jb["temp1_c"] = nullptr;
    if (b.tempCount > 1) jb["temp2_c"] = b.tempC[1]; else jb["temp2_c"] = nullptr;
    if (b.hasMosTemp) jb["mos_c"] = b.mosTempC; else jb["mos_c"] = nullptr;
    jb["alarm_bits"] = b.alarms;
  }
#if POWERCELL_BMS_JK_CAN
  { bool seen = false; const uint32_t ca = bms::canAlarmRaw(&seen); jb["link"] = "can"; if (seen) jb["can_alarm_raw"] = ca; else jb["can_alarm_raw"] = nullptr; }
#endif
  // STM32
  JsonObject js = d["stm32"].to<JsonObject>();
  pc::Stm32Status s; uint32_t sage = 0;
  bool sok = stm32link::status(s, &sage);
  js["online"] = stm32link::online();
  if (sok) { js["age_ms"] = sage; js["fault"] = s.fault; js["bat_v"] = s.bat_v; js["grid_v"] = s.grid_v; 
    // 2.5.4: null when the STM32 did not send the key (VOUT/IOUT only while inverting)
    if (s.has_temp) js["temp_c"] = s.temp_c; else js["temp_c"] = nullptr;
    if (s.has_ntc_raw) js["ntc_raw"] = s.ntc_raw; else js["ntc_raw"] = nullptr;  // 2.5.6 (XFER4)
    if (s.has_vout) js["vout"] = s.vout; else js["vout"] = nullptr;
    if (s.has_iout) js["iout"] = s.iout; else js["iout"] = nullptr;
    js["sys"] = pc::sysStateName(s.sys); }
  char rep[100];
  if (stm32link::textQuery("VER?", "VER ", rep, sizeof rep) == stm32link::Result::Ok) js["stm32_ver"] = rep + 4; else js["stm32_ver"] = nullptr;
  stm32link::CalInfo cal;
  if (stm32link::textQuery("CAL?", "OK CAL", rep, sizeof rep) == stm32link::Result::Ok && stm32link::parseCal(rep, cal)) {
    js["cal_stored"] = cal.stored; js["cal_active"] = cal.active; js["cal_pending"] = cal.pending; js["cal_scale"] = cal.scale;
  } else { js["cal_stored"] = nullptr; js["cal_active"] = nullptr; js["cal_pending"] = nullptr; js["cal_scale"] = nullptr; }
  JsonObject jso = d["solar"].to<JsonObject>();
  jso["present"] = solar::present(); jso["failing"] = solar::failing(); jso["i2c_errors"] = solar::errors();
  {  // 2.5.7
    solar::Reading sr = solar::read();
    pc::live::SolarView pv = pc::live::solarView(sr.ok, sr.voltage, sr.current);
    jso["valid"] = pv.valid;
    if (pv.valid) { jso["voltage"] = pv.voltage; jso["current"] = pv.current; jso["power_w"] = pv.powerW; }
    else { jso["voltage"] = nullptr; jso["current"] = nullptr; jso["power_w"] = nullptr; }
    uint32_t ag = solar::lastGoodAgeMs();
    if (ag != UINT32_MAX) jso["last_good_age_ms"] = ag; else jso["last_good_age_ms"] = nullptr;
    double et = 0, eT = 0;  // 2.5.8 PV only
    if (solar::energy(et, eT)) { jso["energy_today_kwh"] = et; jso["energy_total_kwh"] = eT; }
    else { jso["energy_today_kwh"] = nullptr; jso["energy_total_kwh"] = nullptr; }
  }
#if POWERCELL_DSP011
  {
    JsonObject jp = d["pzem"].to<JsonObject>();
    jp["rx"] = PIN_PZEM_RX; jp["tx"] = PIN_PZEM_TX; jp["baud"] = 9600;
    HwPzemStats ps;
    if (hwPzemStats(&ps)) {
      jp["polls"] = ps.polls; jp["ok"] = ps.ok; jp["timeouts"] = ps.no_reply;
      jp["short_frames"] = ps.short_frames; jp["bad_frames"] = ps.bad_frames; jp["fail_run"] = ps.consecutive_fail;
      if (ps.ever_ok) jp["last_ok_age_ms"] = ps.last_ok_age_ms; else jp["last_ok_age_ms"] = nullptr;
      char rn[96]; jp["route"] = powercell::pzem_route_names(ps.route_fault, rn, sizeof rn); jp["route_heals"] = ps.route_heals;
    }
    float v = 0, a = 0, w = 0; uint32_t wh = 0, age = 0;
    const bool pv = hwPzemSample(&v, &a, &w, &wh, &age);
    jp["valid"] = pv;
    if (pv) { jp["voltage"] = v; jp["current"] = a; jp["power_w"] = w; jp["energy_wh"] = wh; jp["age_ms"] = age; }
    else { jp["voltage"] = nullptr; jp["current"] = nullptr; jp["power_w"] = nullptr; }
  }
  {
    DspGridReading grid;
    JsonObject gv = d["grid"].to<JsonObject>();
    gv["grid_v_calibrated"] = false;
    gv["grid_v_source"] = "adc_gpio39_k357";
    if (dspGridRead(&grid) && grid.valid) {
      if (grid.present) gv["voltage"] = grid.vrms;
      else gv["voltage"] = nullptr;
      gv["grid_sense_raw_v"] = grid.raw_vrms;
      gv["grid_v_clipped"] = grid.clipped;
      gv["available"] = grid.present;
    } else {
      gv["voltage"] = nullptr;
      gv["grid_sense_raw_v"] = nullptr;
      gv["grid_v_clipped"] = nullptr;
      gv["available"] = nullptr;
    }
  }
  telemetry::dspThermalBlock(d["thermal"].to<JsonObject>());
  telemetry::acEnergyTodayToJson(d.as<JsonObject>(), "energy_today_kwh");
  telemetry::acEnergyTodayToJson(d["inverter"].to<JsonObject>(), "energy_today_kwh");
  telemetry::acEnergyTodayToJson(d["live"].to<JsonObject>(), "load_energy_today_kwh");
#else
  telemetry::stmEnergyToJson(d.as<JsonObject>(), "energy_today_kwh", false);
  telemetry::stmEnergyToJson(d["inverter"].to<JsonObject>(), "energy_today_kwh", false);
  telemetry::stmEnergyToJson(d["live"].to<JsonObject>(), "load_energy_today_kwh", true);
#endif
  // Wi-Fi / heap / cloud
  JsonObject jw = d["wifi"].to<JsonObject>();
  jw["connected"] = WiFi.status() == WL_CONNECTED; jw["state"] = net::stateName(); jw["hotspot"] = net::apActive();
  if (WiFi.status() == WL_CONNECTED) jw["rssi"] = WiFi.RSSI(); else jw["rssi"] = nullptr;
  d["heap_free"] = heapguard::freeNow(); d["heap_largest"] = heapguard::largestNow(); d["heap_iram_free"] = heapguard::iramFree();  // 2.5.22: DRAM (8-bit); IRAM separate
  JsonObject jc = d["cloud"].to<JsonObject>();
  jc["api_key"] = settings::apiKey().length() > 0; jc["ws_connected"] = backend::connected(); jc["clock_trusted"] = devauth::clockTrusted();
  serializeJson(d, Serial); Serial.println();
}

void handle(String cmd) {
  cmd.trim();
  if (!cmd.length()) return;
  if (cmd == "INFO") info();
  else if (cmd == "BMS RAW") {  // TEMPORARY: next 64 raw bytes from Serial2, 2 s timeout
#if POWERCELL_BMS_JK_CAN
    Serial.printf("BMS RAW can tx=%d rx=%d 250000 bit/s (frames: id x|s dlc data)\n", PIN_CAN_TX, PIN_CAN_RX);
#else
    Serial.printf("BMS RAW rx=%d tx=%d baud=%lu\n", PIN_BMS_RX, PIN_BMS_TX, (unsigned long)PIN_BMS_BAUD);
#endif
    size_t g = bms::rawDump(Serial, 64, 2000);
    Serial.printf("BMS RAW %u/64 bytes%s\n", (unsigned)g, g < 64 ? " (timeout)" : "");
  }
#if POWERCELL_DSP011
  else if (cmd == "PZEM RAW") hwPzemRaw(Serial, 500);  // read-only: one read request, 500 ms hex dump
#endif
  else if (cmd.startsWith("SET ")) {
    int sp = cmd.indexOf(' ', 4);
    if (sp < 0) { Serial.println("ERR SET <key> <value>"); return; }
    set(cmd.substring(4, sp), cmd.substring(sp + 1));
  } else if (cmd.startsWith("OTA_CONFIG ")) otaConfig(cmd.substring(11));
  else if (cmd == "LOCK") {
    if (!fid::validSerial(fid::serial())) { Serial.println("ERR no serial (SERIAL ACE-NNNNNN first)"); return; }
    if (!fid::secretReported()) { Serial.println("ERR secret not reported to the station yet (SECRET)"); return; }
    bool ok = settings::lock(); Serial.println(ok ? "OK locked" : "ERR");
  } else if (cmd == "SERIAL") { String s = fid::serial(); Serial.printf("SERIAL %s\n", s.length() ? s.c_str() : "unset"); }
  else if (cmd.startsWith("SERIAL ")) {
    if (settings::provisioningLocked()) { Serial.println("ERR locked; FACTORY_WIPE first"); return; }
    String s = cmd.substring(7); s.trim();
    Serial.println(fid::setSerial(s) ? "OK serial set (reboot to apply SSID/ID)" : "ERR serial must be ACE-NNNNNN");
  } else if (cmd == "SECRET") {
    // Factory station only: the secret leaves the unit exactly once, before LOCK.
    char hex[65];
    if (fid::takeSecretOnce(hex)) { Serial.printf("SECRET %s\n", hex); memset(hex, 0, sizeof hex); }
    else Serial.println(fid::hasSecret() ? "ERR already reported (ROTATE_SECRET for a new one)" : "ERR no secret");
  } else if (cmd == "ROTATE_SECRET") Serial.println(fid::rotateSecret() ? "OK new secret; read it with SECRET" : "ERR locked");
  else if (cmd == "SELFTEST") selftest();
  else if (cmd == "STM VER") stmText("VER?", "VER ");
  else if (cmd == "STM CAL?") stmText("CAL?", "OK CAL");
  else if (cmd == "AP ON") { net::forceAp(); Serial.println("OK hotspot on (10 min, or until 120 s after Wi-Fi is up)"); }
  else if (cmd == "PAYMENT_UNLOCK") {
    // Bench only: clear HQ payment_lock without a signed unlock (does not clear cmd ring).
    Serial.println(fid::clearPaymentLock() ? "OK payment unlocked" : "ERR");
  } else if (cmd == "FACTORY_RESET") {
    // v15: as-bought reset (source "button"); keeps the factory identity.
    if (!resetArmedAt || millis() - resetArmedAt > 10000) { resetArmedAt = millis(); Serial.println("Type FACTORY_RESET again within 10 s"); return; }
    resetArmedAt = 0;
    onboarding::factoryReset("button");
    Serial.println("OK factory reset; rebooting");
  } else if (cmd == "FACTORY_WIPE ALL") {
    if (!resetArmedAt || millis() - resetArmedAt > 10000) { resetArmedAt = millis(); Serial.println("Type FACTORY_WIPE ALL again within 10 s (erases serial and secret)"); return; }
    const char *spaces[] = {"pc_secure", "pc_cfg", "pc_offline", "pc_ota", "registry", "forgotten", "pc_onb", "pc_factory", "sock_cfg", "sock_prio", "clock", "pc_ident"};
    for (auto ns : spaces) { Preferences p; if (p.begin(ns, false)) { p.clear(); p.end(); } }
    Serial.println("OK wiped incl. identity; rebooting");
#if POWERCELL_DSP011
    gateway::latchOutputOff();
#endif
    delay(200); ESP.restart();
  } else if (cmd == "FACTORY_WIPE") {
    // Bench/factory only: erases everything incl. API key and owner (unlocks). The factory
    // identity (serial, secret) survives; "FACTORY_WIPE ALL" erases that too.
    if (!resetArmedAt || millis() - resetArmedAt > 10000) { resetArmedAt = millis(); Serial.println("Type FACTORY_WIPE again within 10 s"); return; }
    const char *spaces[] = {"pc_secure", "pc_cfg", "pc_offline", "pc_ota", "registry", "forgotten", "pc_onb", "pc_factory", "sock_cfg", "sock_prio", "clock"};
    for (auto ns : spaces) { Preferences p; if (p.begin(ns, false)) { p.clear(); p.end(); } }
    Serial.println("OK wiped; rebooting");
#if POWERCELL_DSP011
    gateway::latchOutputOff();
#endif
    delay(200); ESP.restart();
  }
  else if (cmd.startsWith("REGISTER:")) Serial.println(registerDevice(cmd.substring(9)) ? "pairing" : "Socket not found. Plug it in and try again.");
  else if (cmd.startsWith("UNREGISTER:")) { unregisterDevice(cmd.substring(11)); Serial.println("forget pending"); }
  else if (cmd.startsWith("RELAY:")) {
    int c = cmd.indexOf(':', 6);
    String st = cmd.substring(c + 1);
    if (fid::paymentLocked()) Serial.println("rejected payment_locked");
    else if (c > 6 && (st == "ON" || st == "OFF")) {
      if (const char *why = pc::paylock::setStateBlock(false, st == "ON", powerguard::latched(), powerguard::overloadLatched()))
        Serial.printf("rejected %s\n", why);
      else Serial.println(sendRelayCommand(cmd.substring(6, c), st == "ON") ? "queued" : "rejected");
    }
  } else if (cmd.startsWith("PRIO ")) {  // INTERIM: PRIO <socket_id> E|H
    int sp = cmd.indexOf(' ', 5); String pr = cmd.substring(sp + 1);
    if (sp > 5 && (pr == "E" || pr == "H")) { powerguard::setPriority(cmd.substring(5, sp), pr == "E"); Serial.println("OK"); }
    else Serial.println("ERR PRIO <socket_id> E|H");
  } else if (cmd == "POWER_GUARD") Serial.println(powerguard::debugJson());
  else if (cmd == "SOLAR") {  // 2.5.7: live PV
    solar::Reading sr = solar::read();
    char line[160];
    double et = -1, eT = -1; if (!solar::energy(et, eT)) { et = -1; eT = -1; }
    pc::live::formatSolarLine2(line, sizeof line, pc::live::solarView(sr.ok, sr.voltage, sr.current), solar::errors(),
                               solar::failing(), solar::lastGoodAgeMs(), et, eT);
    Serial.println(line);
  }
  else if (cmd == "SOCKETS") Serial.println(buildMetricsJson());
  else if (cmd.startsWith("STM32 ")) stm32(cmd.substring(6));
  else if (cmd == "REBOOT") { ESP.restart(); }
  else if (cmd == "OTA_RETRY") { ota::clearBootJob(); Serial.println("OK boot OTA job and abandoned image cleared; the next offer is tried again"); }
#if POWERCELL_DSP011
  else if (cmd.startsWith("BBTAIL") || cmd.startsWith("BBEXPORT")) hwLogExport(cmd.startsWith("BBEXPORT"));
#endif
  else Serial.println("ERR unknown command (INFO, SERIAL, SECRET, ROTATE_SECRET, SELFTEST, BMS RAW, STM VER, STM CAL?, SET, OTA_CONFIG, LOCK, AP ON, PAYMENT_UNLOCK, FACTORY_RESET, FACTORY_WIPE, REGISTER:, UNREGISTER:, RELAY:, SOCKETS, STM32, REBOOT, OTA_RETRY)");
}
}  // namespace

void service() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (!overflow) { line[len] = 0; handle(String(line)); }
      else Serial.println("ERR line too long");
      len = 0; overflow = false;
    } else if (len < sizeof line - 1) line[len++] = c;
    else overflow = true;
  }
}
}  // namespace console
