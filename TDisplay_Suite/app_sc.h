// SC Telemetry
// Live Star Citizen data from the game PC: speed, fuel, shields, quantum travel, the tracked
// contract and the pilot's vitals. The game only serves telemetry to its own PC, so a small
// bridge runs there (tools/display_bridge.py in github.com/turkey415/csr) and this app reads
// http://<bridge>/sc about five times a second. It only shows data; it controls nothing.
//
// Pages: Flight, Quantum, Contract, Pilot, Load (the cargo loading countdown). Starting a quantum jump brings up the Quantum page
// by itself and goes back afterwards.
// Keys: BTN_B next page, BTN_A that automatic switch on / off.
//
// The page picked last and the automatic switch are kept over a restart.
//
// On the 3.5" CYD the look can be changed (sc_looks.h): setup page, or POST /api/look?v=0..3.
//
// The 3.5" CYD uses its whole 480x320 screen in colour (setNative) with six pages: Flight
// (speed, altitude, vertical speed, heading, fuel, shield faces), Systems (the ship's warning
// lights, power, weapons, countermeasures), Quantum, Contract, Pilot and Load. Tap a tab to open its
// page, tap anywhere else for the next one. A missile lock or hits flash on every page.
#pragma once
#include <HTTPClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#ifdef BOARD_CYD35
#include "mono_font.h"
#endif

namespace sctel {

#ifdef BOARD_CYD35
const int      PAGES    = 6;          // Flight, Systems, Quantum, Contract, Pilot, Load
const int      Q_PAGE   = 2;
#else
const int      PAGES    = 5;          // Flight, Quantum, Contract, Pilot, Load
const int      Q_PAGE   = 1;
#endif
const int      L_PAGE   = PAGES - 1;
const uint32_t POLL_MS  = 200;
const uint32_t RETRY_MS = 3000;       // between tries while the bridge doesn't answer
const uint32_t LOST_MS  = 4000;       // no answer this long: say so

WiFiClient   net;
HTTPClient   http;
JsonDocument doc;
int      page = 0, backTo = -1;       // backTo: the page to return to after a jump
bool     autoJump = true, wasJumping = false;   // page and autoJump are kept in flash
uint32_t lastTry = 0, lastOk = 0, noteAt = 0;
bool     failed = false, dirty = true;

int  val(JsonVariant v)  { return v.isNull() ? -1 : v.as<int>(); }
bool has(const char* k)  { return !doc[k].isNull(); }

void label(const char* s, int x, int y, uint8_t datum = TL_DATUM) {
  spr.setTextFont(1);
  spr.setTextDatum(datum);
  spr.setTextColor(C_DIM, C_BG);
  spr.drawString(s, x, y);
}

void put(const String& s, int x, int y, int font, uint16_t col, uint8_t datum = TL_DATUM, int size = 1) {
  spr.setTextFont(font);
  spr.setTextSize(size);
  spr.setTextDatum(datum);
  spr.setTextColor(col, C_BG);
  spr.drawString(s, x, y);
  spr.setTextSize(1);
}

// A labelled bar for a percentage; pct < 0 = the game sends no value.
void meter(const char* name, int pct, int x, int y, int w, uint16_t col, int warn = 25) {
  label(name, x, y);
  uint16_t c = pct < 0 ? C_DIM : pct <= warn / 2 ? C_BAD : pct <= warn ? C_WARN : col;
  put(pct < 0 ? String("-") : String(pct) + "%", x + w, y, 1, c, TR_DATUM);
  spr.drawRect(x, y + 10, w, 9, C_HDR);
  if (pct > 0) spr.fillRect(x + 1, y + 11, (w - 2) * pct / 100, 7, c);
}

String hms(int s) {
  if (s < 0) return "--:--";
  char b[16];
  if (s >= 3600) snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
  else           snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
  return b;
}

String dist(double m) {
  if (m >= 1e9) return String(m / 1e9, 1) + " Gm";
  if (m >= 1e6) return String(m / 1e6, 1) + " Mm";
  return String(m / 1e3, 0) + " km";
}

// Word-wraps text in font 2, up to `lines` lines.
void wrap(String s, int x, int y, int w, int lines, uint16_t col) {
  for (int n = 0; n < lines && s.length(); n++, y += 17) {
    if (n == lines - 1 || spr.textWidth(s, 2) <= w) { put(fit(s, w, 2), x, y, 2, col); return; }
    int cut = 0;
    for (int i = s.indexOf(' '); i > 0; i = s.indexOf(' ', i + 1)) {
      if (spr.textWidth(s.substring(0, i), 2) > w) break;
      cut = i;
    }
    if (!cut) { put(fit(s, w, 2), x, y, 2, col); return; }
    put(s.substring(0, cut), x, y, 2, col);
    s = s.substring(cut + 1);
  }
}

// ---------- pages ----------
void whereLine(int y) {
  String w = doc["loc"] | "";
  const char* sys = doc["sys"] | "";
  if (*sys) w += String(w.length() ? ", " : "") + sys;
  bool safe = doc["safe"] | false;
  put(fit(w.length() ? w : String("-"), safe ? 230 : 304, 2), 8, y, 2, C_TEXT);
  if (safe) put("ARMISTICE", 312, y + 4, 1, C_GOOD, TR_DATUM);
}

void pageFlight() {
  JsonObject s = doc["ship"];
  if (s.isNull()) {
    centered("Not in a ship", 72, 4, C_DIM);
    whereLine(146);
    return;
  }
  put(String((int)(s["spd"] | 0)), 8, 26, 7, C_TEXT);          // 48 px digits
  label("m/s", 12, 80);
  const char* mode = s["mode"] | "";
  put(mode, 312, 24, 4, !strcmp(mode, "SCM") ? C_SLOW : C_ACC, TR_DATUM);
  const char* gear = s["gear"] | "";
  bool landed = s["land"] | false;
  put(landed ? String("LANDED") : *gear ? String("GEAR ") + gear : String(""), 312, 52, 2,
      landed || !strcmp(gear, "DOWN") ? C_GOOD : !strcmp(gear, "MOVING") ? C_WARN : C_DIM, TR_DATUM);
  put(String((float)(s["g"] | 0.0f), 1) + " G", 312, 72, 2, C_DIM, TR_DATUM);
  meter("HYDROGEN", val(s["hyd"]), 8, 96, 148, C_ACC);
  meter("QUANTUM",  val(s["qf"]), 164, 96, 148, C_ACC);
  meter("SHIELDS",  val(s["shd"]), 8, 120, 96, C_GOOD, 50);
  meter("HULL",     val(s["hull"]), 112, 120, 96, C_GOOD, 50);
  meter("BOOST",    val(s["bst"]), 216, 120, 96, C_GOOD);
  whereLine(148);
}

bool jumping() {
  const char* q = doc["qt"]["s"] | "";
  return !strcmp(q, "ALIGNING") || !strcmp(q, "TRAVELING");
}

void pageQuantum() {
  JsonObject q = doc["qt"];
  const char* st = q["s"] | "";
  const char* to = q["to"] | "";
  label("DESTINATION", 8, 26);
  put(st, 312, 24, 2, jumping() ? C_ACC : C_DIM, TR_DATUM);
  put(fit(*to ? String(to) : String("none set"), 304, 4), 8, 42, 4, *to ? C_TEXT : C_DIM);
  if (!strcmp(st, "TRAVELING")) {
    put(hms(val(q["eta"])), 8, 78, 7, C_GOOD);
    label("ARRIVAL", 312, 80, TR_DATUM);
    if (!q["m"].isNull()) put(dist(q["m"].as<double>()), 312, 94, 4, C_TEXT, TR_DATUM);
  } else {
    meter("SPOOL", val(q["spool"]), 8, 84, 304, C_ACC, 0);
    meter("CALIBRATION", val(q["cal"]), 8, 110, 304, C_ACC, 0);
  }
  meter("QUANTUM FUEL", val(doc["ship"]["qf"]), 8, 142, 304, C_ACC);
}

void pageContract() {
  JsonObject j = doc["job"];
  if (j.isNull()) {
    centered("No contract tracked", 72, 4, C_DIM);
    centered("Track one in the mobiGlas", 102, 2, C_DIM);
    return;
  }
  wrap(j["t"] | "", 8, 24, 304, 2, C_ACC);
  wrap(j["o"] | "", 8, 64, 304, 4, C_TEXT);
  spr.drawFastHLine(8, 136, 304, C_HDR);
  int of = j["of"] | 0, left = val(j["left"]);
  if (of) put(String((int)(j["n"] | 0)) + " / " + String(of) + " done", 8, 140, 4, C_TEXT);
  if (left >= 0) put(hms(left), 312, 140, 4, left < 600 ? C_BAD : left < 1800 ? C_WARN : C_GOOD, TR_DATUM);
  else           put(fit(String(j["by"] | ""), 150, 2), 312, 146, 2, C_DIM, TR_DATUM);
}

void pagePilot() {
  JsonObject m = doc["me"];
  meter("HEALTH", val(m["hp"]), 8, 28, 148, C_GOOD, 50);
  meter("OXYGEN", val(m["o2"]), 164, 28, 148, C_ACC, 50);
  meter("FOOD",   val(m["food"]), 8, 58, 148, C_GOOD, 30);
  meter("WATER",  val(m["water"]), 164, 58, 148, C_ACC, 30);
  label("HEART RATE", 8, 92);
  put(m["hr"].isNull() ? String("-") : String(m["hr"].as<int>()) + " bpm", 8, 103, 4, C_TEXT);
  label("OUTSIDE", 164, 92);
  if (m["temp"].isNull()) put("-", 164, 103, 4, C_DIM);
  else {
    int c = m["temp"].as<int>();
    put(cfg.fahrenheit ? String(lround(c * 9 / 5.0 + 32)) + " F" : String(c) + " C", 164, 103, 4, C_TEXT);
  }
  int crime = doc["crime"] | 0;
  if (crime) put("CRIMESTAT " + String(crime), 312, 130, 2, C_BAD, TR_DATUM);
  put(fit(String(doc["jur"] | ""), 190, 2), 8, 130, 2, C_DIM);
  whereLine(149);
}

// The cargo load countdown. "real" = read off the ASOP terminal, otherwise a guess.
bool loadGuess() { return !(doc["load"]["real"] | false); }
int  loadLeft()  { return doc["load"]["left"] | 0; }
int  loadPct()   { return constrain(100 - loadLeft() * 100 / max(1, doc["load"]["of"] | 1), 0, 100); }
String loadCargo() {
  String s = doc["load"]["what"] | "";
  const char* way = (doc["load"]["out"] | false) ? "Unloading " : "Loading ";
  int scu = doc["load"]["scu"] | 0;
  return way + (scu ? String(scu) + " SCU " + s : s);
}
const char* loadNote() {
  if (loadGuess()) return "Estimate: open an ASOP for the real time";
  return loadLeft() > 0 ? "Time from the ASOP" : (doc["load"]["out"] | false) ? "Cargo is unloaded" : "Cargo is aboard";
}

void pageLoad() {
  if (doc["load"].isNull()) {
    centered("Nothing loading", 72, 4, C_DIM);
    centered("Starts when you buy or sell with auto-load", 102, 2, C_DIM);
    return;
  }
  int left = loadLeft();
  uint16_t col = loadGuess() ? C_WARN : C_GOOD;
  put(fit(loadCargo(), 304, 2), 8, 26, 2, C_TEXT);
  if (left > 0) put(hms(left), 160, 52, 7, col, TC_DATUM);
  else {
    put(loadGuess() ? "SHOULD BE READY" : "SHIP READY", 160, 56, 4, col, TC_DATUM);
    put(hms(-left) + " ago", 160, 84, 2, C_DIM, TC_DATUM);
  }
  spr.drawRect(8, 114, 304, 14, C_HDR);
  int w = 302 * loadPct() / 100;
  if (w > 0) spr.fillRect(9, 115, w, 12, col);
  put(loadNote(), 160, 142, 2, C_DIM, TC_DATUM);
}

// ---------- drawing ----------
// What is wrong, in plain words, when there is nothing live to show.
bool problem(const char*& big, const char*& small) {
  if (!cfg.scBridge.length()) { big = "No PC address"; small = "Set 'Star Citizen PC' on the setup page"; return true; }
  if (!lastOk || millis() - lastOk > LOST_MS) {
    big = lastTry ? "PC not answering" : "Connecting";
    small = "Is the display bridge running on the PC?";
    return true;
  }
  if (page == L_PAGE) return false;       // the load timer doesn't need the game's telemetry
  const char* st = doc["st"] | "";
  if (!strcmp(st, "live")) return false;
  big = "No game data"; small = "Waiting for the game to send something";
  if (!strcmp(st, "nogame"))   { big = "Game not running"; small = "Or its telemetry is turned off"; }
  if (!strcmp(st, "nopass"))   { big = "Needs a passphrase"; small = "Run the bridge with --set-passphrase"; }
  if (!strcmp(st, "badpass"))  { big = "Wrong passphrase"; small = "Check the game's Options > Comms"; }
  if (!strcmp(st, "noexe"))    { big = "Game not found"; small = "Pick its folder in SC Screens on the PC"; }
  if (!strcmp(st, "noschema")) { big = "Can't read the game"; small = "The bridge found no StarCitizen.exe"; }
  return true;
}

#ifdef BOARD_CYD35
// ---------- the 3.5" screen: 480x320, 16-bit colour ----------
namespace big {

const int W = 480, TAB_H = 30, FOOT_Y = 296;
const uint16_t PANEL = 0x0861, EDGE = 0x2124, SLOT = 0x18C3, TAB_ON = 0x1A6B;
const uint16_t K_GREEN = 0x0240, K_AMBER = 0x4A00, K_RED = 0x6000;   // dark lamp fills
const char* TABS[PAGES] = {"FLIGHT", "SYSTEMS", "QUANTUM", "CONTRACT", "PILOT", "LOAD"};
bool blinkOn = false;                 // one phase per frame, so every strip agrees

void txt(const String& s, int x, int y, int font, uint16_t col, uint8_t datum = TL_DATUM) {
  spr.setTextFont(font);
  spr.setTextSize(1);
  spr.setTextDatum(datum);
  spr.setTextColor(col);              // no background: text sits on panels
  spr.drawString(s, x, y);
}

void panel(int x, int y, int w, int h, const String& title = "") {
  spr.fillRoundRect(x, y, w, h, 5, PANEL);
  spr.drawRoundRect(x, y, w, h, 5, EDGE);
  if (title.length()) txt(fit(title, w - 12, 2), x + 8, y + 4, 2, C_DIM);
}

// A labelled bar, 32 px tall. pct < 0 = no value from the game.
void meter(const char* name, int pct, int x, int y, int w, uint16_t col, int warn = 25) {
  uint16_t c = pct < 0 ? C_DIM : pct <= warn / 2 ? C_BAD : pct <= warn ? C_WARN : col;
  txt(name, x, y, 2, C_DIM);
  txt(pct < 0 ? String("-") : String(pct) + "%", x + w, y, 2, c, TR_DATUM);
  spr.fillRoundRect(x, y + 18, w, 12, 3, SLOT);
  if (pct > 0) spr.fillRoundRect(x, y + 18, max(6, w * min(pct, 100) / 100), 12, 3, c);
}

// Label on the left, big value on the right, in one row of a panel.
void row(const char* name, const String& v, int x, int y, int w, uint16_t col = C_TEXT) {
  txt(name, x, y + 6, 2, C_DIM);
  txt(v, x + w, y, 4, col, TR_DATUM);
}

String metres(JsonVariant v) {
  if (v.isNull()) return "-";
  double m = v.as<double>();
  if (fabs(m) >= 100000) return String(m / 1000, 0) + " km";
  if (fabs(m) >= 10000)  return String(m / 1000, 1) + " km";
  return String((long)lround(m)) + " m";
}

String temp(JsonVariant v) {
  if (v.isNull()) return "-";
  double c = v.as<double>();
  return cfg.fahrenheit ? String(lround(c * 9 / 5.0 + 32)) + " F" : String(lround(c)) + " C";
}

// Wraps text in a font, `lines` lines at most, `lh` apart.
void wrapIn(String s, int x, int y, int w, int lines, int font, int lh, uint16_t col) {
  for (int n = 0; n < lines && s.length(); n++, y += lh) {
    if (n == lines - 1 || spr.textWidth(s, font) <= w) { txt(fit(s, w, font), x, y, font, col); return; }
    int cut = 0;
    for (int i = s.indexOf(' '); i > 0; i = s.indexOf(' ', i + 1)) {
      if (spr.textWidth(s.substring(0, i), font) > w) break;
      cut = i;
    }
    if (!cut) { txt(fit(s, w, font), x, y, font, col); return; }
    txt(s.substring(0, cut), x, y, font, col);
    s = s.substring(cut + 1);
  }
}

int lamp(const char* k) { return doc["ship"]["ann"][k] | 0; }
bool alarm(const char* k) { return lamp(k) >= 4; }

void tabs() {
  int w = W / PAGES;
  for (int i = 0; i < PAGES; i++) {
    bool on = i == page;
    spr.fillRect(i * w, 0, w - 2, TAB_H - 2, on ? TAB_ON : PANEL);
    if (on) spr.fillRect(i * w, TAB_H - 4, w - 2, 2, C_ACC);
    txt(TABS[i], i * w + w / 2 - 1, TAB_H / 2 - 1, 2, on ? C_TEXT : C_DIM, MC_DATUM);
  }
}

// Where you are, along the bottom; a missile lock or hits take it over.
void footer() {
  int y = FOOT_Y;
  const char* why = alarm("misl") ? "MISSILE LOCK" : alarm("hit") ? "TAKING HITS" : nullptr;
  if (why) {
    spr.fillRect(0, y, W, 320 - y, blinkOn ? C_BAD : K_RED);
    txt(why, W / 2, y + 12, 4, C_TEXT, MC_DATUM);
    return;
  }
  spr.drawFastHLine(0, y, W, EDGE);
  String w = doc["loc"] | "";
  const char* sys = doc["sys"] | "";
  if (*sys) w += String(w.length() ? ", " : "") + sys;
  bool safe = doc["safe"] | false;
  int crime = doc["crime"] | 0;
  String right = crime ? "CRIMESTAT " + String(crime) : safe ? String("ARMISTICE") : String(doc["jur"] | "");
  uint16_t rc = crime ? C_BAD : safe ? C_GOOD : C_DIM;
  spr.setTextFont(2);
  int rw = spr.textWidth(right);
  txt(fit(w.length() ? w : String("-"), W - rw - 28, 2), 8, y + 5, 2, C_TEXT);
  txt(right, W - 8, y + 5, 2, rc, TR_DATUM);
}

void notInShip() {
  txt("Not in a ship", W / 2, 140, 4, C_DIM, MC_DATUM);
  txt("Sit in a seat to see the ship", W / 2, 172, 2, C_DIM, MC_DATUM);
}

void pageFlight() {
  JsonObject s = doc["ship"];
  if (s.isNull()) { notInShip(); return; }
  // speed, mode, gear
  panel(6, 36, 228, 150, s["n"] | "");
  txt(String((int)(s["spd"] | 0)), 220, 58, 7, C_TEXT, TR_DATUM);
  txt("m/s", 220, 110, 2, C_DIM, TR_DATUM);
  const char* mode = s["mode"] | "";
  txt(*mode ? mode : "-", 16, 128, 4, !strcmp(mode, "SCM") ? C_SLOW : C_ACC);
  if (*mode && !(s["spool"] | false)) txt("spooling", 16, 156, 2, C_WARN);
  bool landed = s["land"] | false;
  const char* gear = s["gear"] | "";
  String g = landed ? String("LANDED") : *gear ? String("GEAR ") + gear : String("");
  txt(g, 220, 128, 2, landed || !strcmp(gear, "DOWN") ? C_GOOD : !strcmp(gear, "MOVING") ? C_WARN : C_DIM, TR_DATUM);
  String gs = String((float)(s["g"] | 0.0f), 1) + " G";
  if (!s["gmax"].isNull()) gs += "  max " + String((float)s["gmax"], 1);
  txt(gs, 220, 156, 2, C_DIM, TR_DATUM);
  // nav data
  panel(240, 36, 234, 150);
  int vs10 = lround((float)(s["vs"] | 0.0f) * 10);
  String vs = String(vs10 > 0 ? "+" : "") + String(vs10 / 10.0, 1);
  int hdg = (int)(s["hdg"] | 0) % 360;
  char hb[8]; snprintf(hb, sizeof hb, "%03d", hdg);
  row("ALTITUDE", metres(s["alt"]), 250, 42, 214);
  row("RADAR ALT", metres(s["ralt"]), 250, 70, 214, s["ralt"].isNull() ? C_DIM : C_TEXT);
  row("VERT SPEED", vs, 250, 98, 214, vs10 < -50 ? C_WARN : C_TEXT);
  row("HEADING", hb, 250, 126, 214);
  row("ATMOSPHERE", s["atm"].isNull() ? String("-") : String((float)s["atm"], 2), 250, 154, 214, C_DIM);
  // fuel and defences
  panel(6, 192, 468, 100);
  meter("HYDROGEN", val(s["hyd"]), 16, 198, 216, C_ACC);
  meter("QUANTUM FUEL", val(s["qf"]), 248, 198, 216, C_ACC);
  meter("SHIELDS", val(s["shd"]), 16, 240, 140, C_GOOD, 50);
  meter("HULL", val(s["hull"]), 170, 240, 140, C_GOOD, 50);
  meter("BOOST", val(s["bst"]), 324, 240, 140, C_GOOD);
  JsonArray f = s["face"];
  if (f.size()) {                       // one small bar per shield face, under the shield bar
    int n = min((int)f.size(), 6), fw = (140 - (n - 1) * 4) / n;
    for (int i = 0; i < n; i++) {
      int p = f[i] | 0;
      spr.fillRect(16 + i * (fw + 4), 276, fw, 5, SLOT);
      if (p > 0) spr.fillRect(16 + i * (fw + 4), 276, max(2, fw * p / 100), 5, p <= 25 ? C_BAD : p <= 50 ? C_WARN : C_GOOD);
    }
  }
}

void pageSystems() {
  JsonObject s = doc["ship"];
  if (s.isNull()) { notInShip(); return; }
  // warning lights, like the ship's own annunciator panel
  static const char* KEYS[10]  = {"pwr", "wpn", "thr", "shld", "cool", "qdrv", "radr", "prox", "hit", "misl"};
  static const char* NAMES[10] = {"POWER", "WEAPONS", "THRUST", "SHIELDS", "COOLING",
                                  "Q-DRIVE", "RADAR", "PROXIMITY", "HIT", "MISSILE"};
  bool haveAnn = !s["ann"].isNull();
  for (int i = 0; i < 10; i++) {
    int x = 6 + (i % 5) * 94, y = 36 + (i / 5) * 46, st = haveAnn ? lamp(KEYS[i]) : 0;
    bool lit = st == 1 || st == 2 || st == 4 || ((st == 3 || st == 5) && blinkOn);
    uint16_t fill = !lit ? SLOT : st == 1 ? K_GREEN : st <= 3 ? K_AMBER : K_RED;
    uint16_t ink  = !lit ? 0x4208 : st == 1 ? C_GOOD : st <= 3 ? C_WARN : C_TEXT;
    spr.fillRoundRect(x, y, 90, 40, 4, fill);
    spr.drawRoundRect(x, y, 90, 40, 4, st >= 4 ? C_BAD : EDGE);
    txt(NAMES[i], x + 45, y + 20, 2, ink, MC_DATUM);
  }
  // power switches
  static const char* PK[9] = {"pp", "eng", "wpn", "cool", "life", "grav", "sens", "shg", "she"};
  static const char* PN[9] = {"PLANT", "ENG", "WPN", "COOL", "LIFE", "GRAV", "SENS", "SHGEN", "SHEMT"};
  JsonObject pw = s["pwr"];
  for (int i = 0; i < 9; i++) {
    int x = 6 + i * 52;
    bool on = !pw.isNull() && (pw[PK[i]] | 0);
    spr.fillRoundRect(x, 130, 50, 24, 4, on ? K_GREEN : SLOT);
    txt(PN[i], x + 25, 142, 2, on ? C_GOOD : 0x4208, MC_DATUM);
  }
  // weapons
  JsonObject w = doc["wep"];
  String head = "WEAPONS";
  if (!w.isNull() && strlen(w["p"] | "")) head += String("  ") + (const char*)(w["p"] | "");
  panel(6, 160, 300, 132, head);
  if (!w.isNull() && (w["lock"] | false)) txt("GIMBAL LOCK", 298, 164, 2, C_WARN, TR_DATUM);
  JsonArray guns = w["w"];
  if (guns.isNull() || !guns.size()) txt("none", 16, 186, 2, C_DIM);
  int i = 0;
  for (JsonObject g : guns) {
    if (i == 5) { txt("+" + String(guns.size() - 5) + " more", 296, 186 + 5 * 20, 2, C_DIM, TR_DATUM); break; }
    int y = 186 + i * 20;
    bool on = g["on"] | false, rdy = g["r"] | false;
    spr.fillCircle(22, y + 8, 5, rdy ? C_GOOD : on ? C_WARN : 0x4208);
    txt(fit(g["n"] | "", 200, 2), 34, y, 2, on ? C_TEXT : C_DIM);
    txt(rdy ? "READY" : on ? "NOT READY" : "OFF", 296, y, 2, rdy ? C_GOOD : on ? C_WARN : C_DIM, TR_DATUM);
    i++;
  }
  // countermeasures and the ship's lights and doors
  panel(312, 160, 162, 82, "COUNTERMEASURES");
  JsonObject cm = w["cm"];
  row("DECOY", cm["d"].isNull() ? String("-") : String((int)cm["d"]), 320, 182, 146);
  row("NOISE", cm["n"].isNull() ? String("-") : String((int)cm["n"]), 320, 210, 146);
  panel(312, 248, 162, 44);
  bool lights = s["lights"] | false;
  txt(lights ? "LIGHTS ON" : "LIGHTS OFF", 320, 254, 2, lights ? C_WARN : C_DIM);
  JsonObject d = s["door"];
  if (!d.isNull()) {
    bool open = d["open"] | false, locked = d["lock"] | false;
    txt(String(open ? "DOORS OPEN" : "DOORS SHUT") + (locked ? ", LOCKED" : ""), 320, 272, 2, open ? C_WARN : C_DIM);
  }
}

void pageQuantum() {
  JsonObject q = doc["qt"];
  const char* st = q["s"] | "";
  const char* to = q["to"] | "";
  panel(6, 36, 468, 70, "DESTINATION");
  txt(*st ? st : "-", 464, 40, 2, jumping() ? C_ACC : C_DIM, TR_DATUM);
  txt(fit(*to ? String(to) : String("none set"), 448, 4), 16, 66, 4, *to ? C_TEXT : C_DIM);
  panel(6, 112, 468, 112);
  if (!strcmp(st, "TRAVELING")) {
    txt("ARRIVAL IN", 16, 118, 2, C_DIM);
    txt(hms(val(q["eta"])), 16, 140, 7, C_GOOD);
    txt("DISTANCE", 464, 118, 2, C_DIM, TR_DATUM);
    if (!q["m"].isNull()) txt(dist(q["m"].as<double>()), 464, 150, 4, C_TEXT, TR_DATUM);
  } else {
    meter("SPOOL", val(q["spool"]), 16, 124, 448, C_ACC, 0);
    meter("CALIBRATION", val(q["cal"]), 16, 172, 448, C_ACC, 0);
  }
  panel(6, 230, 468, 62);
  meter("QUANTUM FUEL", val(doc["ship"]["qf"]), 16, 242, 448, C_ACC);
}

void pageContract() {
  JsonObject j = doc["job"];
  if (j.isNull()) {
    txt("No contract tracked", W / 2, 140, 4, C_DIM, MC_DATUM);
    txt("Track one in the mobiGlas", W / 2, 172, 2, C_DIM, MC_DATUM);
    return;
  }
  panel(6, 36, 468, 256);
  wrapIn(j["t"] | "", 16, 44, 448, 2, 4, 28, C_ACC);
  const char* by = j["by"] | "";
  if (*by) txt(fit(by, 448, 2), 16, 102, 2, C_DIM);
  wrapIn(j["o"] | "", 16, 126, 448, 6, 2, 18, C_TEXT);
  spr.drawFastHLine(16, 240, 448, EDGE);
  int of = j["of"] | 0, left = val(j["left"]);
  if (of) txt(String((int)(j["n"] | 0)) + " / " + String(of) + " done", 16, 252, 4, C_TEXT);
  if (left >= 0) txt(hms(left), 464, 252, 4, left < 600 ? C_BAD : left < 1800 ? C_WARN : C_GOOD, TR_DATUM);
}

void pagePilot() {
  JsonObject m = doc["me"];
  panel(6, 36, 468, 82);
  meter("HEALTH", val(m["hp"]), 16, 42, 216, C_GOOD, 50);
  meter("OXYGEN", val(m["o2"]), 248, 42, 216, C_ACC, 50);
  meter("FOOD",   val(m["food"]), 16, 80, 216, C_GOOD, 30);
  meter("WATER",  val(m["water"]), 248, 80, 216, C_ACC, 30);
  // readouts: three across, two down
  struct Cell { const char* name; String v; uint16_t col; };
  float grav = m["grav"] | 0.0f, pres = m["pres"] | 0.0f, rad = m["rad"] | 0.0f;
  Cell cells[6] = {
    {"HEART RATE", m["hr"].isNull() ? String("-") : String(m["hr"].as<int>()) + " bpm", C_TEXT},
    {"BODY TEMP",  temp(m["bt"]), C_TEXT},
    {"OUTSIDE",    temp(m["temp"]), C_TEXT},
    {"GRAVITY",    m["grav"].isNull() ? String("-") : String(grav, 2) + " g", C_TEXT},
    {"PRESSURE",   m["pres"].isNull() ? String("-") : String(pres, 2) + " atm", pres < 0.5 ? C_WARN : C_TEXT},
    {"RADIATION",  m["rad"].isNull() ? String("-") : String(rad, 2), rad > 0 ? C_WARN : C_DIM},
  };
  for (int i = 0; i < 6; i++) {
    int x = 6 + (i % 3) * 158, y = 124 + (i / 3) * 58;
    panel(x, y, 152, 52, cells[i].name);
    txt(cells[i].v, x + 144, y + 22, 4, cells[i].col, TR_DATUM);
  }
  // air, role, game stats
  bool air = m["air"] | false;
  txt(m["air"].isNull() ? "" : air ? "AIR BREATHABLE" : "NO AIR: HELMET ON", 8, 244, 2, air ? C_GOOD : C_BAD);
  const char* role = doc["role"] | "";
  if (*role) txt(role, 472, 244, 2, C_ACC, TR_DATUM);
  int tox = m["tox"] | 0;
  if (tox > 0) txt("INTOXICATED " + String(tox), 240, 244, 2, C_WARN, TC_DATUM);
  JsonObject sv = doc["srv"];
  if (!sv.isNull()) {
    String l = "FPS " + String((int)(sv["fps"] | 0)) + "   PING " + String((int)(sv["ping"] | 0)) + " ms" +
               "   LOSS " + String((float)(sv["loss"] | 0.0f), 1) + "%   SERVER " + String((int)(sv["sfps"] | 0)) + " fps";
    txt(fit(l, 464, 2), 8, 270, 2, C_DIM);
  }
}

void pageLoad() {
  if (doc["load"].isNull()) {
    txt("Nothing loading", W / 2, 140, 4, C_DIM, MC_DATUM);
    txt("Starts when you buy or sell with auto-load", W / 2, 172, 2, C_DIM, MC_DATUM);
    return;
  }
  int left = loadLeft();
  uint16_t col = loadGuess() ? C_WARN : C_GOOD;
  panel(6, 36, 468, 56, "CARGO");
  txt(fit(loadCargo(), 448, 4), 16, 60, 4, C_TEXT);
  panel(6, 98, 468, 194, left > 0 ? "SHIP READY IN" : "");
  if (left > 0) txt(hms(left), W / 2, 150, 7, col, TC_DATUM);
  else {
    txt(loadGuess() ? "SHOULD BE READY" : "SHIP READY", W / 2, 150, 4, col, TC_DATUM);
    txt(hms(-left) + " ago", W / 2, 182, 2, C_DIM, TC_DATUM);
  }
  spr.fillRoundRect(16, 222, 448, 18, 4, SLOT);
  int w = 448 * loadPct() / 100;
  if (w > 0) spr.fillRoundRect(16, 222, max(8, w), 18, 4, col);
  txt(loadNote(), W / 2, 256, 2, C_DIM, TC_DATUM);
}

#include "sc_looks.h"

void render() {
  if (looks::look != looks::PLAIN) { looks::renderL(); return; }
  spr.fillSprite(C_BG);
  const char *bigMsg = "", *smallMsg = "";
  if (problem(bigMsg, smallMsg)) {
    panel(6, 6, 468, 30);
    txt("STAR CITIZEN", 16, 13, 2, C_WARN);
    txt(bigMsg, W / 2, 150, 4, C_TEXT, MC_DATUM);
    txt(smallMsg, W / 2, 184, 2, C_DIM, MC_DATUM);
    if (cfg.scBridge.length()) txt(cfg.scBridge, W / 2, 240, 2, C_DIM, MC_DATUM);
  } else {
    tabs();
    if (page == 0) pageFlight();
    else if (page == 1) pageSystems();
    else if (page == 2) pageQuantum();
    else if (page == 3) pageContract();
    else if (page == 4) pagePilot();
    else pageLoad();
    footer();
    if (noteAt && millis() - noteAt < 2000) {
      panel(110, 130, 260, 50);
      txt(autoJump ? "Auto quantum page ON" : "Auto quantum page OFF", W / 2, 155, 2, C_TEXT, MC_DATUM);
    }
  }
  show(-40);                            // no battery badge on top of the tabs
}

}  // namespace big
#endif

void draw() {
#ifdef BOARD_CYD35
  big::blinkOn = millis() / 350 % 2;
  frame(big::render);
  return;
#endif
  static const char* TITLES[] = {"FLIGHT", "QUANTUM", "CONTRACT", "PILOT", "LOAD"};
  const char *big = "", *small = "";
  spr.fillSprite(C_BG);
  bool bad = problem(big, small);
  String right = String(page + 1) + "/" + PAGES;
  if (noteAt && millis() - noteAt < 2000) right = autoJump ? "auto quantum ON" : "auto quantum OFF";
  else if (!bad && page == 0) right = doc["ship"]["n"] | right.c_str();
  header(bad ? "STAR CITIZEN" : TITLES[page], right, bad ? C_WARN : C_ACC);
  if (bad) {
    centered(big, 78, 4, C_TEXT);
    centered(small, 108, 2, C_DIM);
    if (cfg.scBridge.length()) centered(cfg.scBridge, 150, 1, C_DIM);
  } else if (page == 0) pageFlight();
  else if (page == 1) pageQuantum();
  else if (page == 2) pageContract();
  else if (page == 3) pagePilot();
  else pageLoad();
  show();
}

// ---------- kept over a restart ----------
void savePage() {
  Preferences p;
  p.begin("suite", false);
  if (p.getInt("scpage", 0) != page) p.putInt("scpage", page);
  if (p.getBool("scauto", true) != autoJump) p.putBool("scauto", autoJump);
  p.end();
}

void loadPage() {
  Preferences p;
  p.begin("suite", true);
  page = constrain(p.getInt("scpage", 0), 0, PAGES - 1);
  autoJump = p.getBool("scauto", true);
  p.end();
}

// Two screens side by side: the left one stays on Flight, the right one shows the second page
// (Systems on the 3.5" screen) and goes to Quantum during a jump.
void setSide(bool left) {
  page = left ? 0 : 1;
  autoJump = !left;
  savePage();
}

// ---------- data ----------
void follow() {
  bool now = jumping();
  if (autoJump && now && !wasJumping && page != Q_PAGE) { backTo = page; page = Q_PAGE; }
  if (!now && wasJumping && backTo >= 0) { page = backTo; backTo = -1; }
  wasJumping = now;
}

void poll() {
  if (!cfg.scBridge.length() || !wifiUp()) return;
  if (lastTry && millis() - lastTry < (failed ? RETRY_MS : POLL_MS)) return;
  http.setReuse(true);                       // one connection, kept open
  http.setConnectTimeout(700);
  http.setTimeout(700);
  bool ok = false;
  if (http.begin(net, "http://" + cfg.scBridge + "/sc")) {
    if (http.GET() == 200) {
      JsonDocument d;
      if (!deserializeJson(d, http.getString()) && !strcmp(d["app"] | "", "sc")) {
        doc = std::move(d);
        ok = true;
      }
    }
    http.end();
  }
  lastTry = millis();
  if (ok) { lastOk = lastTry; follow(); }
  else net.stop();
  failed = !ok;
  dirty = true;
}

void start() {
  http.end();
  net.stop();
  doc.clear();
  lastTry = lastOk = noteAt = 0;
  failed = wasJumping = false;
  backTo = -1;
  loadPage();
#ifdef BOARD_CYD35
  big::looks::load();
  setNative();
#endif
  draw();
}

void run() {
  poll();
  if (dirty || redrawNow) { dirty = false; draw(); }
}

void press(int pin) {
#ifdef BOARD_CYD35
  if (pin == BTN_B && touch::pressTap && touch::pressY < big::TAB_H) {
    page = constrain(touch::pressX * PAGES / big::W, 0, PAGES - 1);
    backTo = -1;
    savePage();
    draw();
    return;
  }
#endif
  if (pin == BTN_B) { page = (page + 1) % PAGES; backTo = -1; }
  else              { autoJump = !autoJump; noteAt = millis(); }
  // During a jump the page is a temporary one, so keep the one to return to.
  if (backTo < 0) savePage();
  draw();
}

}  // namespace sctel
