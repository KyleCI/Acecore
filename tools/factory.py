#!/usr/bin/env python3
"""One-command factory provisioning for a Powercell collector (fw 2.5.x).

    python tools\\factory.py COM11                 # bench unit: serial, API key, label
    python tools\\factory.py COM11 --register      # also register on api-dev (needs ADMIN_KEY)
    python tools\\factory.py COM11 --register --lock   # customer unit: register + LOCK
    python tools\\factory.py COM11 --dry-run       # read INFO, show the plan, change nothing
    py tools\\factory.py COM11 --serial ACE-000002 --reprovision --register --model PC5K
                                                # erased unit: restore its old serial (no counter bump)

What it does (real console commands from src/console.cpp):
  INFO -> parse state; refuse if locked, or if a serial is already set (unless --reuse)
  ROTATE_SECRET only if the unit has no factory secret (the board normally generates it itself)
  SET api_key from factory.env. SET ota_url only when OTA_URL is non-empty;
  a blank OTA_URL or API_URL uses https://api-dev.acecore.tech and is not sent empty.
  SERIAL ACE-NNNNNN from factory_state/serial_counter.json (counter bumps only after "OK serial set")
  --register: INFO hardware_model must be one of the six pc-* OTA models
              SECRET (read once, never printed) -> POST {API}/api/devices/register (X-Admin-Key)
              body adds "model" from that INFO line, not from --model
              -> SET local_tok <token from the response>
  REBOOT -> INFO -> capture LABEL lines -> factory_state/labels/<serial>.txt
  --lock: LOCK (firmware requires serial + secret reported, i.e. --register) -> REBOOT

gw_name is NOT set: once a serial exists the firmware uses the serial (ACE-NNNNNN) as the gateway
name and Powercell-NNNNNN as the hotspot SSID (src/settings.cpp), and ignores SET gw_name.
Needs pyserial: pip install pyserial
"""
import argparse
import csv
import datetime
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_STATE = os.path.join(HERE, "factory_state")
# Same host as POWERCELL_OTA_BASE_URL_DEFAULT and POWERCELL_WS_HOST in include/config.h.
DEFAULT_OTA = "https://api-dev.acecore.tech"
DEFAULT_API = DEFAULT_OTA
SERIAL_RE = re.compile(r"^ACE-\d{6}$")  # fid::validSerial
CSV_FIELDS = ["serial", "device_id", "mac", "gw_name", "ap_ssid", "fw", "registered", "locked",
              "timestamp", "hardware_model"]
# Compile-time OTA models. Not the NVS --model values PC3K/PC3_5K/PC5K/PC10K/PC1_5K.
# 2.5.33: -15kw is Powercell Prime 1.5 kVA (ratings provisional, scaled from 3.5 kVA).
OTA_MODELS = ("pc-dsp011-5kw", "pc-dsp011-35kw", "pc-dsp011-15kw",
              "pc-stm01-5kw", "pc-stm01-35kw", "pc-stm01-15kw",
              # 2.5.46-v02 (Caleb 15 Dec 2026): collector board v0.2 has its own OTA models.
              "pc-stm03-5kw", "pc-stm03-35kw", "pc-stm03-15kw")


# ---------- pure helpers (unit tested) ----------
def _filled(value):
    return str(value or "").strip()


def resolve_factory_urls(env):
    """Blank or missing OTA_URL/API_URL use the firmware default. Never return an empty URL."""
    env = env or {}
    ota = _filled(env.get("OTA_URL")) or DEFAULT_OTA
    api = _filled(env.get("API_URL")) or ota or DEFAULT_API
    return ota, api


def valid_espnow_keys(v):
    """2.5.40: ESPNOW_KEYS is 96 hex = PMK(16) + LMK(16) + AUTH(16) bytes, the same fleet keys the
    ESP-NOW smart sockets are built with. Never printed."""
    return isinstance(v, str) and len(v) == 96 and all(c in "0123456789abcdefABCDEF" for c in v)


def nvs_sets(api_key, ota_url, espnow_keys=None):
    """USB SET commands. An empty value is omitted so the console never sees SET <key> with no value.
    2.5.40: ESPNOW_KEYS (optional) -> SET espnow_keys, before LOCK (the firmware refuses it after LOCK)."""
    cmds = []
    key = _filled(api_key)
    url = _filled(ota_url)
    keys = _filled(espnow_keys)
    if key:
        cmds.append(("api_key", key))
    if url:
        cmds.append(("ota_url", url))
    if keys:
        if not valid_espnow_keys(keys):
            raise ValueError("ESPNOW_KEYS must be 96 hex characters (PMK + LMK + AUTH)")
        cmds.append(("espnow_keys", keys))
    return cmds


def read_env(path):
    vals = {}
    with open(path, encoding="utf-8") as f:
        for raw in f:
            line = raw.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            k, v = line.split("=", 1)
            v = v.strip()
            if len(v) >= 2 and v[0] == v[-1] and v[0] in "\"'":
                v = v[1:-1]
            vals[k.strip()] = v
    return vals


def parse_info(text):
    """Parse INFO output into a dict. Secret values are never present in INFO."""
    st = {"labels": []}
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("LABEL"):
            st["labels"].append(line)
            continue
        for k, v in re.findall(r"(\w+)=(\S*)", line):
            st.setdefault(k, v)
    return st


# Caleb 18 Nov 2026 17:03 WAT: ACE-000001..ACE-000003 were issued before this journal existed.
# They are never issued again by any tool; a new serial is always ACE-000004 or later.
PRE_ISSUED_SERIALS = ("ACE-000001", "ACE-000002", "ACE-000003")
MIN_NEW_SERIAL = 4


def format_serial(prefix, n):
    s = f"{prefix}{n:06d}"
    if not SERIAL_RE.match(s):
        raise ValueError(f"{s!r} is not a valid firmware serial (ACE-NNNNNN)")
    return s


def load_counter(path, prefix="ACE-"):
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            c = json.load(f)
    else:
        c = {"prefix": prefix, "next": MIN_NEW_SERIAL}
    c.setdefault("prefix", prefix)
    c.setdefault("next", MIN_NEW_SERIAL)
    return c


def next_new_serial(c, csv_path):
    """Next serial to hand out from counter c (bumps c["next"] in place past used numbers).
    Never below MIN_NEW_SERIAL, never a pre-issued serial, never one already in units.csv."""
    c["next"] = max(int(c["next"]), MIN_NEW_SERIAL)
    serial = format_serial(c["prefix"], int(c["next"]))
    while serial in PRE_ISSUED_SERIALS or serial_in_log(csv_path, serial):  # never double-assign
        c["next"] += 1
        serial = format_serial(c["prefix"], int(c["next"]))
    return serial


def save_counter(path, c):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(c, f, indent=2)
    os.replace(tmp, path)


def log_rows(csv_path, serial):
    if not os.path.exists(csv_path):
        return []
    with open(csv_path, newline="", encoding="utf-8") as f:
        return [r for r in csv.DictReader(f) if r.get("serial") == serial]


def _norm_id(v):
    return re.sub(r"[^0-9A-F]", "", str(v or "").upper())


def check_reprovision(csv_path, serial, device_id, unit_serial):
    """--serial X --reprovision safety check. Returns (ok, message).
    Allowed only for the same board: the unit must have no serial (erased) or already X,
    and every units.csv row for X must carry this device_id (the ESP32 MAC)."""
    if not SERIAL_RE.match(serial or ""):
        return False, f"{serial!r} is not a valid serial (ACE-NNNNNN)"
    if unit_serial not in ("unset", "", None, serial):
        return False, f"unit already has serial {unit_serial}, not {serial}"
    rows = log_rows(csv_path, serial)
    others = [r for r in rows if _norm_id(r.get("device_id")) != _norm_id(device_id)]
    if others:
        return False, (f"{serial} belongs to device_id {others[0].get('device_id')} in units.csv, "
                       f"this board is {device_id}; refusing (a serial is never moved to another board)")
    if not rows:
        return True, f"WARNING: {serial} not found in units.csv; the backend matches by device_id {device_id}"
    return True, f"{serial} was issued to this board ({device_id}) in units.csv"


def serial_in_log(csv_path, serial):
    if not os.path.exists(csv_path):
        return False
    with open(csv_path, newline="", encoding="utf-8") as f:
        return any(r.get("serial") == serial for r in csv.DictReader(f))


MODELS = ("PC3K", "PC3_5K", "PC5K", "PC10K", "PC1_5K")  # firmware pc::live::findModel (2.5.4/2.5.13/2.5.33)


def require_ota_model(info):
    """The OTA model is read from INFO hardware_model=. Missing or anything else refuses registration."""
    m = str((info or {}).get("hardware_model") or "")
    if m not in OTA_MODELS:
        raise ValueError(
            "hardware_model %r is not one of %s; refusing to register "
            "(this is the image model from INFO, not --model)" % (m, ", ".join(OTA_MODELS)))
    return m


def register_payload(device_id, device_secret, mac, gateway_id, firmware_version, hardware_model):
    """POST /api/devices/register body. model is the OTA hardware model."""
    if hardware_model not in OTA_MODELS:
        raise ValueError("refusing to register hardware_model %r" % (hardware_model,))
    return {
        "device_id": device_id,
        "device_secret": device_secret,
        "mac": mac or "",
        "gateway_id": gateway_id,
        "firmware_version": firmware_version,
        "device_kind": "collector",
        "model": hardware_model,
        "onboarding_version": 2,
        # No factory passcode. Firmware v15 sets passcode_fingerprint during app setup.
        "passcode_is_default": True,
    }


def label_file_text(label, extra_lines, hardware_model):
    """Label printer line, then the OTA model, then any LABEL_QR lines."""
    parts = [label]
    if hardware_model:
        parts.append("hardware_model=" + hardware_model)
    for line in extra_lines or []:
        if str(line).startswith("LABEL_QR"):
            parts.append(line)
    return "\n".join(parts) + "\n"


def normalize_model(m):
    """'pc5k', '5K', '5kva' -> 'PC5K'; '3.5K'/'PC35K'/'pc3_5k' -> 'PC3_5K';
    '1.5K'/'PC15K'/'pc1_5k' -> 'PC1_5K'."""
    s = "".join(str(m).split()).upper()
    if s.endswith("KVA"):
        s = s[:-2]
    if not s.startswith("PC"):
        s = "PC" + s
    s = s.replace(".", "_")  # PC3.5K -> PC3_5K
    if s == "PC35K":
        s = "PC3_5K"
    if s == "PC15K":
        s = "PC1_5K"
    if s not in MODELS:
        raise ValueError(f"model must be one of {', '.join(MODELS)}")
    return s


def model_hw_mismatch_warning(nvs_model, hardware_model):
    """Warn when --model rating disagrees with INFO hardware_model. Never a hard fail."""
    m = str(nvs_model or "")
    hw = str(hardware_model or "")
    if not m or not hw:
        return None
    if hw.endswith("-35kw") and m == "PC5K":
        return ("WARNING: --model PC5K on a 35kw image (%s); prefer PC3_5K for "
                "Powercell Prime Plus 3.5 kVA" % hw)
    if hw.endswith("-5kw") and m == "PC3_5K":
        return ("WARNING: --model PC3_5K on a 5kw image (%s); prefer PC5K for "
                "Powercell Ultra 5 kVA" % hw)
    if hw.endswith("-35kw") and m == "PC3K":
        return ("WARNING: --model PC3K (legacy 3 kVA) on a 35kw image (%s); "
                "prefer PC3_5K" % hw)
    if hw.endswith("-5kw") and m == "PC3K":
        return ("WARNING: --model PC3K (legacy 3 kVA) on a 5kw image (%s); "
                "prefer PC5K" % hw)
    # 2.5.33 Powercell Prime 1.5 kVA (-15kw). Note "-15kw" does not end with "-5kw".
    if hw.endswith("-15kw") and m in ("PC5K", "PC3_5K", "PC3K"):
        return ("WARNING: --model %s on a 15kw image (%s); prefer PC1_5K for "
                "Powercell Prime 1.5 kVA" % (m, hw))
    if hw.endswith("-35kw") and m == "PC1_5K":
        return ("WARNING: --model PC1_5K on a 35kw image (%s); prefer PC3_5K for "
                "Powercell Prime Plus 3.5 kVA" % hw)
    if hw.endswith("-5kw") and m == "PC1_5K":
        return ("WARNING: --model PC1_5K on a 5kw image (%s); prefer PC5K for "
                "Powercell Ultra 5 kVA" % hw)
    if hw.endswith(("-5kw", "-35kw", "-15kw")) and m == "PC10K":
        return ("WARNING: --model PC10K on image %s; that NVS model is for a "
                "10 kVA unit" % hw)
    return None


def append_csv(csv_path, row):
    os.makedirs(os.path.dirname(csv_path) or ".", exist_ok=True)
    existing = None
    if os.path.exists(csv_path) and os.path.getsize(csv_path) > 0:
        with open(csv_path, newline="", encoding="utf-8") as f:
            reader = csv.DictReader(f)
            if list(reader.fieldnames or []) == list(CSV_FIELDS):
                existing = False
            else:
                existing = list(reader)
    out_row = {k: row.get(k, "") for k in CSV_FIELDS}
    if existing is False:
        with open(csv_path, "a", newline="", encoding="utf-8") as f:
            csv.DictWriter(f, fieldnames=CSV_FIELDS).writerow(out_row)
        return
    with open(csv_path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=CSV_FIELDS, extrasaction="ignore")
        w.writeheader()
        for old in existing or []:
            w.writerow({k: old.get(k, "") for k in CSV_FIELDS})
        w.writerow(out_row)


def pick_label(labels):
    """Return the onboarding label line (LABEL PWC1/PWC2;S=..;P=..;D=..)."""
    for l in labels:
        if re.match(r"^LABEL PWC\d;", l):
            return l[len("LABEL "):]
    return ""


# ---------- serial I/O ----------
class Console:
    def __init__(self, port_name, dry=False):
        import serial  # pyserial
        self.p = serial.Serial(port_name, 115200, timeout=0.2)
        self.dry = dry

    def boot_wait(self, secs=5.0):
        time.sleep(secs)
        self.p.reset_input_buffer()

    def info(self, wait=1.5):
        self.p.reset_input_buffer()
        self.p.write(b"INFO\n")
        end, buf = time.time() + wait, b""
        while time.time() < end:
            buf += self.p.read(512)
        return parse_info(buf.decode("utf-8", "replace"))

    def cmd(self, line, prefixes=("OK", "ERR"), timeout=4.0, show=None):
        """Send one command and return the first reply line starting with a prefix."""
        print(f"  > {show or line}")
        if self.dry:
            return "DRY"
        self.p.reset_input_buffer()
        self.p.write((line + "\n").encode())
        end, buf = time.time() + timeout, ""
        while time.time() < end:
            buf += self.p.read(256).decode("utf-8", "replace")
            for l in buf.splitlines():
                s = l.strip()
                if s.startswith(prefixes):
                    return s
        return "TIMEOUT"

    def raw(self, line):
        print(f"  > {line}")
        if not self.dry:
            self.p.write((line + "\n").encode())

    def close(self):
        self.p.close()


def register_backend(api, admin_key, payload):
    req = urllib.request.Request(api.rstrip("/") + "/api/devices/register", data=json.dumps(payload).encode(),
                                 headers={"Content-Type": "application/json", "X-Admin-Key": admin_key}, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return json.loads(r.read().decode())
    except urllib.error.HTTPError as e:
        raise RuntimeError(f"HTTP {e.code}: {e.read().decode(errors='replace')[:200]}")


def die(msg):
    print("FAILED: " + msg)
    sys.exit(1)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Powercell factory provisioning")
    ap.add_argument("port")
    ap.add_argument("--state", default=DEFAULT_STATE, help="factory_state folder (counter, env, csv, labels)")
    ap.add_argument("--env", help="default <state>/factory.env")
    ap.add_argument("--reuse", action="store_true", help="unit already has a serial: keep it, redo the rest")
    ap.add_argument("--register", action="store_true", help="register on the backend (POST /api/devices/register)")
    ap.add_argument("--lock", action="store_true", help="LOCK after labelling (customer units only; needs --register)")
    ap.add_argument("--model", help="Powercell model PC3K|PC3_5K|PC5K|PC10K|PC1_5K (fw 2.5.4+, SET model; stored in NVS)")
    ap.add_argument("--serial", help="with --reprovision: restore this serial (ACE-NNNNNN) on an erased board")
    ap.add_argument("--reprovision", action="store_true",
                    help="erased board: write --serial again (no counter bump), new secret; with --register the "
                         "backend upserts by device_id (MAC) and replaces the secret hash")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args(argv)
    if a.model:
        try:
            a.model = normalize_model(a.model)
        except ValueError as e:
            die(str(e))

    env_path = a.env or os.path.join(a.state, "factory.env")
    if not os.path.exists(env_path):
        die(f"{env_path} not found (copy factory.env.example to factory.env and fill API_KEY)")
    env = read_env(env_path)
    api_key = _filled(env.get("API_KEY"))
    ota, api = resolve_factory_urls(env)
    if not api_key:
        die("API_KEY missing in " + env_path)
    if a.register and not env.get("ADMIN_KEY"):
        die("--register needs ADMIN_KEY in " + env_path)
    if a.lock and not a.register:
        die("--lock needs --register (firmware refuses LOCK until the secret has been reported)")
    counter_path = os.path.join(a.state, "serial_counter.json")
    csv_path = os.path.join(a.state, "units.csv")

    con = Console(a.port, dry=a.dry_run)
    print(f"opening {a.port} (the board resets; waiting for boot)...")
    con.boot_wait()
    st = con.info()
    if "device_id" not in st:
        die("no INFO reply; close the Serial Monitor and check the port")
    print(f"unit device_id={st.get('device_id')} fw={st.get('fw')} serial={st.get('serial')} "
          f"hardware_model={st.get('hardware_model')} secret={st.get('secret')} "
          f"api_key={st.get('api_key')} locked={st.get('locked')}")
    ota_model = ""
    if a.register:
        try:
            ota_model = require_ota_model(st)
        except ValueError as e:
            die(str(e))
    if st.get("locked") == "1":
        die("unit is LOCKED; nothing to do (FACTORY_WIPE first to re-provision)")
    if a.model:
        warn = model_hw_mismatch_warning(a.model, st.get("hardware_model"))
        if warn:
            print(warn)

    cur = st.get("serial", "unset")
    if a.serial or a.reprovision:
        if not (a.serial and a.reprovision):
            die("--serial and --reprovision go together")
        ok, msg = check_reprovision(csv_path, a.serial, st.get("device_id"), cur)
        print("reprovision: " + msg)
        if not ok:
            die(msg)
        serial, new_serial = a.serial, cur != a.serial
        c = None
    elif cur != "unset":
        if not a.reuse:
            die(f"unit already has serial {cur}; rerun with --reuse to keep it (no new serial is assigned)")
        serial, new_serial = cur, False
    else:
        c = load_counter(counter_path)
        serial = next_new_serial(c, csv_path)
        new_serial = True
    print(f"serial: {serial}{' (new)' if new_serial else ' (kept)'}")

    if st.get("secret") != "set":
        r = con.cmd("ROTATE_SECRET")
        if not (r.startswith("OK") or r == "DRY"):
            die("could not generate device secret: " + r)
    try:
        sets = nvs_sets(api_key, ota, env.get("ESPNOW_KEYS"))
    except ValueError as e:
        die(str(e))
    if not any(k == "espnow_keys" for k, _ in sets):
        print("note: ESPNOW_KEYS is empty in factory.env; ESP-NOW smart sockets stay off until SET espnow_keys (before LOCK)")
    for key, val in sets:
        r = con.cmd(f"SET {key} {val}", show=f"SET {key} ****")
        if not (r.startswith("OK") or r == "DRY"):
            die(f"SET {key}: {r}")
    if a.model:
        r = con.cmd(f"SET model {a.model}")
        if not (r.startswith("OK model=") or r == "DRY"):
            die(f"SET model: {r} (firmware older than 2.5.4?)")
    if new_serial:
        r = con.cmd(f"SERIAL {serial}")
        if r != "DRY":
            if not r.startswith("OK serial set"):
                die("SERIAL: " + r)
            if c is not None:  # --reprovision keeps the counter
                c["next"] = int(c["next"]) + 1
                save_counter(counter_path, c)

    registered = False
    if a.register:
        r = con.cmd("SECRET", prefixes=("SECRET ", "ERR"), show="SECRET  (value kept in memory, not shown)")
        if r != "DRY":
            if not r.startswith("SECRET "):
                die("SECRET: " + r + " (already reported: the backend has it; use ROTATE_SECRET + rerun to re-register)")
            secret = r.split(" ", 1)[1].strip()
            payload = register_payload(st["device_id"], secret, st.get("mac", ""), serial,
                                       st.get("fw"), ota_model)
            try:
                resp = register_backend(api, env["ADMIN_KEY"], payload)
            except Exception as e:
                con.cmd("ROTATE_SECRET")  # secret left the unit but was not stored; make a fresh one
                die(f"backend registration failed ({e}); unit secret rotated, rerun with --reuse --register")
            finally:
                secret = payload["device_secret"] = None
            tok = (resp.get("local_access") or {}).get("token", "")
            if tok:
                r2 = con.cmd(f"SET local_tok {tok}", show="SET local_tok ****")
                print("  local token: " + r2.split(" fingerprint")[0])
            registered = True
            print("  registered on " + api)

    con.raw("REBOOT")
    if a.dry_run:
        st2 = st
    else:
        time.sleep(1)
        con.boot_wait(6)
        st2 = con.info()
    label = pick_label(st2.get("labels", []))
    if not label and not a.dry_run:
        die("no LABEL line after reboot (is the unit locked?)")

    locked = False
    if a.lock:
        r = con.cmd("LOCK")
        if not (r.startswith("OK") or r == "DRY"):
            die("LOCK: " + r)
        locked = r != "DRY"
        con.raw("REBOOT")
    con.close()

    if a.dry_run:
        print("\nDRY RUN: nothing written to the unit, counter or log.")
        return 0
    recorded_model = st2.get("hardware_model") or ota_model
    row = {"serial": serial, "device_id": st2.get("device_id"), "mac": st2.get("mac"), "gw_name": st2.get("gateway"),
           "ap_ssid": st2.get("ap_ssid"), "fw": st2.get("fw"), "registered": int(registered), "locked": int(locked),
           "timestamp": datetime.datetime.now().astimezone().isoformat(timespec="seconds"),
           "hardware_model": recorded_model}
    append_csv(csv_path, row)
    os.makedirs(os.path.join(a.state, "labels"), exist_ok=True)
    with open(os.path.join(a.state, "labels", serial + ".txt"), "w", encoding="utf-8") as f:
        f.write(label_file_text(label, st2.get("labels", []), recorded_model))
    print("\n" + "=" * 60)
    print(f"  {label}")
    print("=" * 60)
    print(f"serial={serial} hotspot={st2.get('ap_ssid')} hardware_model={recorded_model} "
          f"registered={registered} locked={locked}")
    if not registered:
        print("NOT registered on the backend: rerun later with --reuse --register, or add it in the admin.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
