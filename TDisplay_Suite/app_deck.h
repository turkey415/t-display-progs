// Auto Deck
// Shows whatever is going on: the 3D printers that are printing (each for the same time), Star
// Citizen flight data and trade routes while the game runs, and otherwise the house board. A
// house alarm takes over. With several screens on this app, each shows something else. A small server picks the pages (github.com/turkey415/deck-hub,
// GET http://<hub>/deck), so its rules can change without new firmware. It only shows data.
//
// Keys: BTN_B (a tap) steps through every page, and the automatic order comes back after a
// minute; on the 3.5" CYD a tap on a Star Citizen tab opens that tab instead. BTN_A keeps the page that is showing, or lets go of it.
//
// Drawn at 480x320 on the 3.5" CYD, 320x240 on the 2.8" one and 320x170 on the T-Display.
#pragma once
#include <HTTPClient.h>
#include <ArduinoJson.h>

namespace deck {

const uint32_t POLL_MS = 3000, LOST_MS = 20000, MANUAL_MS = 60000;

WiFiClient   net;
HTTPClient   http;
JsonDocument doc;
uint32_t lastTry = 0, lastOk = 0, pageAt = 0, drawnAt = 0, manualAt = 0;
bool     blinkOn = false;               // set once a frame: the CYDs draw a frame in strips
bool     pinned = false, manual = false, inSc = false, dirty = true;
String   page = "";                      // "p0".."p9" (a printer), "house", "trade" or "sc"

#ifdef BOARD_CYD35
#define DECK_PICK(big, mid, small) (big)
const uint16_t PANEL = 0x10A2, SLOT = 0x2124;
#elif defined(BOARD_CYD)
#define DECK_PICK(big, mid, small) (mid)
const uint16_t PANEL = C_BG, SLOT = C_HDR;
#else
#define DECK_PICK(big, mid, small) (small)
const uint16_t PANEL = C_BG, SLOT = C_HDR;
#endif
const int W = DECK_PICK(480, 320, 320), H = DECK_PICK(320, 240, 170);
const int HEAD = DECK_PICK(34, 24, 20);
const int M = DECK_PICK(12, 8, 6);

int textW(const String& s, int font) { return spr.textWidth(s, font); }

void txt(const String& s, int x, int y, int font, uint16_t col, uint8_t datum = TL_DATUM) {
  spr.setTextFont(font);
  spr.setTextDatum(datum);
  spr.setTextColor(col);
  spr.drawString(s, x, y);
}

String ago(long s) {
  if (s < 3600) return String(max(0L, s / 60)) + " min";
  if (s < 172800) return String(s / 3600) + " h";
  return String(s / 86400) + " days";
}

String money(long v) {                   // 1,234,567
  String s = String(labs(v));
  for (int i = (int)s.length() - 3; i > 0; i -= 3) s = s.substring(0, i) + "," + s.substring(i);
  return (v < 0 ? "-" : "") + s;
}

bool showing(const String& p) {
  for (JsonVariant v : doc["show"].as<JsonArray>()) if (p == (v | "")) return true;
  return false;
}

// ---------- drawing ----------
void head(const String& left, const String& right, uint16_t col, uint16_t rcol) {
  spr.fillRect(0, 0, W, HEAD, C_HDR);
  int f = DECK_PICK(4, 2, 2), n = doc["show"].size(), x = W - M;
  txt(left, M, HEAD / 2 + 1, f, col, ML_DATUM);
  if (pinned) { txt("HELD", x, HEAD / 2 + 1, 2, C_WARN, MR_DATUM); x -= textW("HELD", 2) + 10; }
  else if (!manual && n > 1) {           // a dot per page in the rotation
    for (int i = n - 1; i >= 0; i--, x -= 11) {
      bool on = page == (doc["show"][i] | "");
      spr.fillCircle(x - 4, HEAD / 2, 3, on ? C_ACC : C_DIM);
    }
    x -= 8;
  }
  txt(right, x, HEAD / 2 + 1, 2, rcol, MR_DATUM);
}

void cell(const char* name, const String& v, int x, int y, int w, int h, uint16_t col = C_TEXT) {
  spr.fillRoundRect(x, y, w, h, 4, PANEL);
  spr.drawRoundRect(x, y, w, h, 4, SLOT);
  txt(fit(name, w - 10, DECK_PICK(2, 1, 1)), x + 7, y + 4, DECK_PICK(2, 1, 1), C_DIM);
  int f = textW(v, 4) <= w - 12 ? 4 : 2;
  txt(fit(v, w - 12, f), x + 7, y + h - 4, f, col, BL_DATUM);
}

String heat(JsonVariant now, JsonVariant want) {
  if (now.isNull()) return "-";
  String s = String(now.as<int>());
  if ((want | 0) > 0 && abs(now.as<int>() - want.as<int>()) > 3) s += "/" + String(want.as<int>());
  return s + " C";
}

void printerPage(JsonObject p) {
  const char* s = p["s"] | "offline";
  bool run = !strcmp(s, "printing"), done = !strcmp(s, "done"), pause = !strcmp(s, "paused"), err = !strcmp(s, "error");
  uint16_t col = run ? C_ACC : done ? C_GOOD : pause ? C_WARN : err ? C_BAD : C_DIM;
  String word = s;
  word.toUpperCase();
  head(p["n"] | "Printer", word, C_TEXT, col);
  if (!run && !done && !pause && !err) {
    bool off = !strcmp(s, "offline");
    txt(off ? "Not reachable" : "Ready", W / 2, H / 2 - 14, 4, off ? C_DIM : C_GOOD, MC_DATUM);
    String l = off ? String("Turned off, or not on Wi-Fi")
                   : "Nozzle " + heat(p["nz"], p["nt"]) + "    Bed " + heat(p["bd"], p["bt"]);
    txt(l, W / 2, H / 2 + 16, 2, C_DIM, MC_DATUM);
    return;
  }
  int pct = done ? 100 : constrain(p["pct"] | 0, 0, 100);
  long left = p["left"] | 0;
  String job = p["job"] | "";
  if (!job.length()) job = "Print";
  int y = HEAD + DECK_PICK(10, 6, 3), jf = DECK_PICK(4, 4, 2);
  txt(fit(job, W - 2 * M, jf), M, y, jf, C_TEXT);
  y += DECK_PICK(36, 30, 18);
  String n = String(pct);                // font 7 has digits only, so the % is a smaller letter
  txt(n, M, y, 7, col);
  txt("%", M + textW(n, 7) + 6, y + 26, 4, col);
  String big = done ? String("DONE") : err ? String("FAILED") : pause ? String("PAUSED")
             : left > 0 ? fmtDur(left) : String("-");
  txt(run ? "TIME LEFT" : "", W - M, y, 2, C_DIM, TR_DATUM);
  txt(big, W - M, y + 20, 4, run ? C_TEXT : col, TR_DATUM);
  y += DECK_PICK(62, 54, 52);
  int bh = DECK_PICK(22, 16, 10);
  spr.fillRoundRect(M, y, W - 2 * M, bh, 4, SLOT);
  if (pct > 0) spr.fillRoundRect(M, y, max(8, (W - 2 * M) * pct / 100), bh, 4, col);
  y += bh + DECK_PICK(12, 8, 4);

  String at = "-";
  if (run && left > 0) {
    time_t e = (time_t)(doc["t"] | 0L) + left;
    tm t;
    localtime_r(&e, &t);
    char b[12];
    strftime(b, sizeof b, cfg.clock24 ? "%H:%M" : "%I:%M %p", &t);
    at = b[0] == '0' && !cfg.clock24 ? b + 1 : b;
  }
  String layer = p["of"].isNull() || !(p["of"] | 0) ? String("-") : String(p["ly"] | 0) + "/" + String(p["of"] | 0);
  String watts = p["w"].isNull() ? String("-") : String(p["w"] | 0) + " W";
  const char* names[] = {"DONE AT", "LAYER", "POWER", "NOZZLE", "BED"};
  String vals[] = {at, layer, watts, heat(p["nz"], p["nt"]), heat(p["bd"], p["bt"])};
#if defined(BOARD_CYD)
  int gap = 6, h = (H - y - gap - 4) / 2;
  int w3 = (W - 2 * M - 2 * gap) / 3, w2 = (W - 2 * M - gap) / 2;
  for (int i = 0; i < 3; i++) cell(names[i], vals[i], M + i * (w3 + gap), y, w3, h);
  for (int i = 0; i < 2; i++) cell(names[3 + i], vals[3 + i], M + i * (w2 + gap), y + h + gap, w2, h);
#else
  int gap = 4, w = (W - 2 * M - 3 * gap) / 4;
  const int pick[] = {0, 1, 3, 4};
  for (int i = 0; i < 4; i++) cell(names[pick[i]], vals[pick[i]], M + i * (w + gap), y, w, H - y - 3);
#endif
}

void housePage() {
  JsonObject h = doc["house"];
  JsonArray alert = h["alert"], note = h["note"];
  bool bad = alert.size() > 0;
  time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  char b[24];
  strftime(b, sizeof b, cfg.clock24 ? "%a %b %e  %H:%M" : "%a %b %e  %I:%M %p", &t);
  head("House", b, bad ? C_BAD : C_TEXT, C_TEXT);

  // six readings
  JsonObject ups = h["ups"], pump = h["pump"];
  const char* names[6] = {"UPS", "UPS LOAD", "PUMP", "", "", "PRINTERS"};
  String vals[6];
  uint16_t cols[6] = {C_TEXT, C_TEXT, C_TEXT, C_TEXT, C_TEXT, C_TEXT};
  if (ups.isNull()) { vals[0] = "PC off"; cols[0] = C_DIM; }
  else {
    bool batt = strstr(ups["s"] | "", "OB") != nullptr;
    vals[0] = String(ups["pct"] | 0) + "%";
    cols[0] = batt ? C_BAD : C_GOOD;
    if (batt && !ups["min"].isNull()) { names[0] = "UPS ON BATTERY"; vals[0] += " " + String(ups["min"] | 0) + "m"; }
  }
  vals[1] = h["load"].isNull() ? String("-") : String(h["load"] | 0) + " W";
  bool on = pump["on"] | false, going = pump["run"] | false;
  long last = pump["last"] | 0L, nowS = doc["t"] | 0L;
  vals[2] = pump["on"].isNull() ? String("-") : !on ? String("OFF") : going ? String("Running") : String("Ready");
  cols[2] = pump["on"].isNull() ? C_DIM : !on ? C_BAD : going ? C_ACC : C_GOOD;
  static String pumpName;                // outlives the draw: names[] keeps its pointer
  pumpName = last && !going ? "PUMP (" + ago(nowS - last) + ")" : String("PUMP");
  pumpName.toUpperCase();
  names[2] = pumpName.c_str();
  static String tn[2];
  for (int i = 0; i < 2; i++) {
    JsonObject r = h["temps"][i];
    tn[i] = r.isNull() ? "TEMP" : (const char*)(r["n"] | "TEMP");
    tn[i].toUpperCase();
    names[3 + i] = tn[i].c_str();
    int f = r["f"] | 0;
    vals[3 + i] = r.isNull() ? String("-") : cfg.fahrenheit ? String(f) + " F" : String(lround((f - 32) / 1.8)) + " C";
    cols[3 + i] = r["bad"] | false ? C_BAD : C_TEXT;
  }
  int busy = 0, up = 0;
  for (JsonObject p : doc["pr"].as<JsonArray>()) {
    const char* s = p["s"] | "offline";
    if (strcmp(s, "offline")) up++;
    if (!strcmp(s, "printing")) busy++;
  }
  vals[5] = busy ? String(busy) + " going" : up ? String(up) + " ready" : String("Off");
  cols[5] = busy ? C_ACC : up ? C_TEXT : C_DIM;

  int foot = DECK_PICK(74, 56, 40), gap = DECK_PICK(8, 6, 4);
  int w = (W - 2 * M - 2 * gap) / 3, ch = (H - HEAD - foot - 3 * gap) / 2;
  for (int i = 0; i < 6; i++) {
    int x = M + (i % 3) * (w + gap), y = HEAD + gap + (i / 3) * (ch + gap);
    cell(names[i], vals[i], x, y, w, ch, cols[i]);
  }
  // services, then the alarm or a note
  JsonArray sv = h["sv"];
  int y = H - foot + 2, sw = (W - 2 * M) / max(1, (int)sv.size()), i = 0, lh = DECK_PICK(24, 18, 16);
  for (JsonObject s : sv) {
    int x = M + sw * i++;
    spr.fillCircle(x + 5, y + 8, 4, s["up"] | false ? C_GOOD : C_BAD);
    txt(fit(s["n"] | "", sw - 16, 2), x + 14, y, 2, C_TEXT);
  }
  y += lh;
  if (bad) {
    spr.fillRect(0, y - 1, W, H - y + 1, blinkOn ? C_BAD : 0x8000);
    String a = alert[0] | "";
    if (alert.size() > 1) a += "  +" + String((int)alert.size() - 1);
    int f = textW(a, 4) <= W - 2 * M && H - y > 26 ? 4 : 2;
    txt(fit(a, W - 2 * M, f), W / 2, y + (H - y) / 2, f, C_TEXT, MC_DATUM);
  } else if (!note.size()) {
    txt("All good", M, y + 2, 2, C_GOOD);
  } else {
    for (JsonVariant n : note) {
      if (y + 18 > H) break;
      txt(fit(n | "", W - 2 * M, 2), M, y + 2, 2, C_WARN);
      y += lh;
    }
  }
}

void tradePage() {
  JsonObject t = doc["trade"];
  head("Best trades", "own prices, per SCU", C_TEXT, C_DIM);
  JsonArray r = t["r"];
  if (t.isNull() || !r.size()) {
    txt(t.isNull() ? "PC is off" : "No routes yet", W / 2, H / 2, 4, C_DIM, MC_DATUM);
    return;
  }
  int foot = DECK_PICK(30, 22, 0), rows = DECK_PICK(5, 5, 4), y = HEAD + 4;
  int rh = (H - HEAD - foot - 6) / rows, i = 0;
  for (JsonObject x : r) {
    if (i++ == rows) break;
    int age = x["d"] | 0, tr = x["tr"] | 0;
    String gain = "+" + money(x["g"] | 0L);
    int gf = DECK_PICK(4, 4, 2), gw = textW(gain, gf);
    txt(gain, W - M, y + 2, gf, C_GOOD, TR_DATUM);
    if (tr) {                            // the sell price since the visit before
      int ax = W - M - gw - 12, ay = y + DECK_PICK(12, 12, 9);
      if (tr > 0) spr.fillTriangle(ax - 5, ay + 4, ax + 5, ay + 4, ax, ay - 5, C_GOOD);
      else        spr.fillTriangle(ax - 5, ay - 4, ax + 5, ay - 4, ax, ay + 5, C_BAD);
    }
    String old = age ? String(age) + "d old" : String("today");
    uint16_t oc = age > 14 ? C_SLOW : C_DIM;
#ifdef BOARD_CYD35
    txt(fit(x["i"] | "", W - 2 * M - gw - 30, 4), M, y + 2, 4, C_ACC);
    txt(fit(String(x["a"] | "") + "  >  " + (x["z"] | ""), W - 2 * M - 70, 2), M, y + 28, 2, C_TEXT);
    txt(old, W - M, y + 28, 2, oc, TR_DATUM);
#else
    int nw = W - 2 * M - gw - 30;
    txt(fit(x["i"] | "", nw - textW(old, 1) - 10, 2), M, y, 2, C_ACC);
    txt(old, M + nw, y + 5, 1, oc, TR_DATUM);
    txt(fit(String(x["a"] | "") + " > " + (x["z"] | ""), nw, 1), M, y + 17, 1, C_TEXT);
#endif
    y += rh;
    spr.drawFastHLine(M, y - 2, W - 2 * M, SLOT);
  }
  if (foot) {
    long ses = t["ses"] | 0L, day = t["day"] | 0L;
    txt("Session " + money(ses), M, H - foot + DECK_PICK(8, 4, 0), 2, ses < 0 ? C_BAD : ses ? C_GOOD : C_DIM);
    txt("Today " + money(day), W - M, H - foot + DECK_PICK(8, 4, 0), 2, day < 0 ? C_BAD : day ? C_GOOD : C_DIM, TR_DATUM);
  }
}

void render() {
  spr.fillSprite(C_BG);
  if (!lastOk || millis() - lastOk > LOST_MS) {
    head("Auto Deck", "", C_WARN, C_DIM);
    txt(!cfg.deck.length() ? "No hub address" : lastTry && !lastOk ? "Hub not answering" : lastOk ? "Lost the hub" : "Connecting",
        W / 2, H / 2 - 10, 4, C_TEXT, MC_DATUM);
    txt(cfg.deck.length() ? cfg.deck : String("Set 'Auto Deck hub' on the setup page"), W / 2, H / 2 + 20, 2, C_DIM, MC_DATUM);
  } else if (page[0] == 'p') printerPage(doc["pr"][page.substring(1).toInt()]);
  else if (page == "trade") tradePage();
  else housePage();
  show(-40);
}

// ---------- pages ----------
// The Star Citizen page is the SC Telemetry app itself, so the screen is handed over and back.
void layout(bool sc) {
#ifdef BOARD_CYD
  fullScreen = wideOK = native = false;
#endif
  setPortrait(false);
  if (sc) sctel::start();
  else {
    sctel::http.end();
    sctel::net.stop();
    sctel::doc.clear();
    setNative();
  }
  inSc = sc;
}

void go(const String& p) {
  pageAt = millis();
  if (p == page) return;
  page = p;
  bool sc = p == "sc";
  if (sc != inSc) layout(sc);
  dirty = true;
}

void nextAuto() {
  JsonArray s = doc["show"];
  if (!s.size()) { go("house"); return; }
  int at = -1;
  for (int i = 0; i < (int)s.size(); i++) if (page == (s[i] | "")) at = i;
  go(s[(at + 1) % s.size()] | "house");
}

void nextManual() {                      // every printer, house, trade, sc
  int n = doc["pr"].size();
  if (page[0] == 'p') { int i = page.substring(1).toInt() + 1; go(i < n ? "p" + String(i) : String("house")); }
  else if (page == "house") go("trade");
  else if (page == "trade") go("sc");
  else go(n ? "p0" : "house");
}

void choose() {
  if (pinned) return;
  if (manual) {
    if (millis() - manualAt < MANUAL_MS) return;
    manual = false;
  }
  bool alarm = doc["house"]["alert"].size() > 0;
  if (!page.length() || !showing(page) || (alarm && page != "house")) { nextAuto(); return; }
  if (doc["show"].size() > 1 && millis() - pageAt >= 1000UL * (doc["secs"] | 12)) nextAuto();
}

void poll() {
  if (!cfg.deck.length() || !wifiUp()) return;
  if (lastTry && millis() - lastTry < POLL_MS) return;
  // Says which screen this is and what it's doing, so the hub gives every screen something else.
  String url = "http://" + cfg.deck + "/deck?id=" + WiFi.macAddress() + "&w=" + W + "&page=" + page +
               "&hold=" + (pinned || manual ? 1 : 0) + "&off=" + (screenOff() ? 1 : 0);
  http.setConnectTimeout(800);
  http.setTimeout(1500);
  if (http.begin(net, url)) {
    if (http.GET() == 200) {
      JsonDocument d;
      if (!deserializeJson(d, http.getString()) && !strcmp(d["app"] | "", "deck")) {
        doc = std::move(d);
        lastOk = millis();
      }
    }
    http.end();
  }
  lastTry = millis();
  dirty = true;
}

void start() {
  lastTry = lastOk = 0;
  pinned = manual = false;
  page = "";
  doc.clear();
  layout(false);
  frame(render);
}

void run() {
  poll();
  if (lastOk) choose();
  if (inSc) { sctel::run(); return; }
  if (dirty || redrawNow || millis() - drawnAt >= 500) {
    dirty = false;
    drawnAt = millis();
    blinkOn = drawnAt / 500 % 2;
    frame(render);
  }
}

#ifdef BOARD_CYD35
// A tap on one of the Star Citizen page's tabs. They are not drawn while it shows a problem.
bool onScTab() {
  const char *big, *small;
  return inSc && touch::pressTap && touch::pressY < sctel::big::TAB_H && !sctel::problem(big, small);
}
#endif

void press(int pin) {
#ifdef BOARD_CYD35
  if (pin == BTN_B && onScTab()) {       // open the tab and stay here a minute, then automatic again
    sctel::press(pin);
    if (!pinned) { manual = true; manualAt = millis(); }
    return;
  }
#endif
  if (pin == BTN_B) {
    pinned = false;
    manual = true;
    manualAt = millis();
    nextManual();
  } else {
    pinned = !pinned;
    manual = false;
    pageAt = millis();
  }
  dirty = true;
}

}  // namespace deck
