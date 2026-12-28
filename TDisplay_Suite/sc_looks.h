// The looks of SC Telemetry on the 3.5" screen: a ship MFD, and an old terminal in green or amber.
// Included by app_sc.h inside namespace sctel::big, after the plain pages (look 0).
// Everything here is drawn from scratch; no game art.
namespace looks {

enum { PLAIN, MFD, GREEN, AMBER, COUNT };
const char* NAMES[COUNT] = {"Plain", "Ship MFD", "Green terminal", "Amber terminal"};
int look = MFD;

struct Colours { uint16_t bg, text, hi, lo, off, warn, bad; };
const Colours SETS[COUNT] = {
  {},
  {0x0041, 0xE7DF, 0x4EDE, 0x2BF2, 0x0966, 0xFD45, 0xFAC7},
  {0x0040, 0x5FF1, 0x5FF1, 0x24C9, 0x0942, 0x5FF1, 0x5FF1},
  {0x0820, 0xFDA7, 0xFDA7, 0xB342, 0x28C0, 0xFDA7, 0xFDA7},
};
#define LC looks::SETS[looks::look]
bool term() { return look >= GREEN; }

void load() {
  Preferences p;
  p.begin("suite", true);
  look = constrain(p.getInt("sclook", MFD), 0, COUNT - 1);
  p.end();
}

void set(int v) {
  look = constrain(v, 0, COUNT - 1);
  Preferences p;
  p.begin("suite", false);
  p.putInt("sclook", look);
  p.end();
}

// ---------- text: one monospaced font in five sizes ----------
int adv(int px) { return px == 12 ? 7 : px == 14 ? 8 : px == 18 ? 11 : px == 26 ? 16 : 38; }

void t(const String& s, int x, int y, int px, uint16_t col, uint8_t datum = TL_DATUM) {
  spr.setFreeFont(px == 12 ? &Mono12 : px == 14 ? &Mono14 : px == 18 ? &Mono18 : px == 26 ? &Mono26 : &Mono64);
  spr.setTextSize(1);
  spr.setTextDatum(TL_DATUM);
  spr.setTextColor(col);
  int w = s.length() * adv(px);
  if (datum == TR_DATUM) x -= w;
  if (datum == TC_DATUM) x -= w / 2;
  spr.drawString(s, x, y);
}

String up(String s) { s.toUpperCase(); return s; }
String cut(const String& s, int w, int px) {
  int n = max(0, w / adv(px));
  return (int)s.length() <= n ? s : s.substring(0, max(0, n - 2)) + "..";
}

// A value that needs attention: amber or red on the MFD, a solid block on the terminal.
void flag(const String& s, int x, int y, int px, bool bad, uint8_t datum = TL_DATUM) {
  if (!term()) { t(s, x, y, px, bad ? LC.bad : LC.warn, datum); return; }
  int w = s.length() * adv(px);
  int l = datum == TR_DATUM ? x - w : datum == TC_DATUM ? x - w / 2 : x;
  if (bad && !blinkOn) { t(s, x, y, px, LC.hi, datum); return; }
  spr.fillRect(l - 3, y - 2, w + 6, px + 4, LC.hi);
  t(s, x, y, px, LC.bg, datum);
}

void wrapT(String s, int x, int y, int w, int lines, int px, int lh, uint16_t col) {
  int n = w / adv(px);
  for (int i = 0; i < lines && s.length(); i++, y += lh) {
    if ((int)s.length() <= n || i == lines - 1) { t(cut(s, w, px), x, y, px, col); return; }
    int at = s.lastIndexOf(' ', n);
    if (at <= 0) at = n;
    t(s.substring(0, at), x, y, px, col);
    s = s.substring(at);
    s.trim();
  }
}

// ---------- parts ----------
// A frame with a title: corner brackets on the MFD, a ruled heading on the terminal.
void box(int x, int y, int w, int h, const String& title = "") {
  if (term()) {
    if (!title.length()) return;
    t(title, x, y + 4, 14, LC.lo);
    int l = x + title.length() * 8 + 8;
    if (l < x + w) spr.drawFastHLine(l, y + 11, x + w - l, LC.off);
    return;
  }
  for (int i = 0; i < 2; i++) {
    int a = x + i, b = y + i, c = x + w - 1 - i, d = y + h - 1 - i;
    spr.drawFastHLine(x, b, 11, LC.lo);      spr.drawFastVLine(a, y, 11, LC.lo);
    spr.drawFastHLine(x + w - 11, b, 11, LC.lo); spr.drawFastVLine(c, y, 11, LC.lo);
    spr.drawFastHLine(x, d, 11, LC.lo);      spr.drawFastVLine(a, y + h - 11, 11, LC.lo);
    spr.drawFastHLine(x + w - 11, d, 11, LC.lo); spr.drawFastVLine(c, y + h - 11, 11, LC.lo);
  }
  if (title.length()) t(title, x + 10, y + 6, 12, LC.lo);
}

// Name, a row of segments and the percentage, on one line. pct < 0 = no value from the game.
void seg(const char* name, int pct, int x, int y, int w, int warn = 25, int nameW = 44) {
  t(name, x, y, 14, LC.lo);
  int l = x + nameW, r = x + w - 40;
  if (term()) { t("[", l - 2, y, 14, LC.lo); t("]", r - 7, y, 14, LC.lo); l += 8; r -= 9; }
  int n = (r - l) / 9, on = pct < 0 ? 0 : (min(pct, 100) * n + 50) / 100;
  if (pct > 0 && !on) on = 1;
  bool low = pct >= 0 && pct <= warn, bad = pct >= 0 && pct <= warn / 2;
  uint16_t c = bad ? LC.bad : low ? LC.warn : LC.hi;
  for (int i = 0; i < n; i++) spr.fillRect(l + i * 9, y + 1, 7, 12, i < on ? c : LC.off);
  String v = pct < 0 ? String("--") : String(pct) + "%";
  if (low) flag(v, x + w, y, 14, bad, TR_DATUM); else t(v, x + w, y, 14, pct < 0 ? LC.lo : LC.text, TR_DATUM);
}

// Name on the left, value on the right; level 1 = attention, 2 = bad, -1 = dim.
void line(const char* name, const String& v, int x, int y, int w, int level = 0, int px = 14) {
  t(name, x, y + (px - 14) / 2, 14, LC.lo);
  if (term()) {
    int a = x + (strlen(name) + 1) * 8, b = x + w - (v.length() + 1) * adv(px);
    for (; a < b; a += 8) spr.drawPixel(a + 3, y + px - 4, LC.lo);
  }
  if (level > 0) flag(v, x + w, y, px, level > 1, TR_DATUM);
  else t(v, x + w, y, px, level < 0 ? LC.lo : LC.text, TR_DATUM);
}

void message(const char* bigMsg, const char* smallMsg) {
  t(up(bigMsg), W / 2, 122, 26, LC.hi, TC_DATUM);
  t(cut(smallMsg, 464, 14), W / 2, 160, 14, LC.lo, TC_DATUM);
}

void tabsL() {
  static const char* S[PAGES] = {"FLT", "SYS", "QTM", "JOB", "PLT", "LOAD"};
  for (int i = 0; i < PAGES; i++) {
    int x = i * 80 + 3;
    bool on = i == page;
    if (term()) {
      if (on) spr.fillRect(x - 1, 2, 76, 24, LC.hi);
      if (on) t(S[i], x + 37, 7, 14, LC.bg, TC_DATUM);
      else t("F" + String(i + 1) + " " + S[i], x + 37, 8, 12, LC.lo, TC_DATUM);
    } else {
      uint16_t f = on ? LC.hi : LC.off;
      spr.fillRect(x, 3, 74, 24, f);
      spr.fillTriangle(x, 3, x + 8, 3, x, 11, LC.bg);
      spr.fillTriangle(x + 74, 27, x + 74, 18, x + 65, 27, LC.bg);
      t(S[i], x + 37, 8, 14, on ? LC.bg : LC.hi, TC_DATUM);
    }
  }
  if (term()) spr.drawFastHLine(0, 29, W, LC.lo);
}

String place() {
  String w = doc["loc"] | "";
  const char* sys = doc["sys"] | "";
  if (*sys) w += String(w.length() ? ", " : "") + sys;
  return up(w.length() ? w : String("-"));
}

void footerL() {
  int y = term() ? 272 : 294;
  const char* why = alarm("misl") ? "MISSILE LOCK" : alarm("hit") ? "TAKING HITS" : nullptr;
  if (why) {
    spr.fillRect(0, y, W, 320 - y, blinkOn ? LC.bad : LC.off);
    t(why, W / 2, y + (320 - y - 18) / 2, 18, blinkOn ? LC.bg : LC.hi, TC_DATUM);
    return;
  }
  spr.drawFastHLine(0, y, W, LC.lo);
  int crime = doc["crime"] | 0;
  bool safe = doc["safe"] | false;
  String r = crime ? "CRIMESTAT " + String(crime) : safe ? String("ARMISTICE") : up(doc["jur"] | "");
  int ry = term() ? 299 : 301;
  if (crime) flag(r, W - 10, ry, 12, true, TR_DATUM); else t(r, W - 10, ry, 12, LC.lo, TR_DATUM);
  if (term()) {
    t("LOC: " + cut(place(), 420, 14), 12, 278, 14, LC.hi);
    t("READY", 12, 299, 14, LC.lo);
    if (millis() / 600 % 2) spr.fillRect(58, 298, 8, 14, LC.hi);
  } else t(cut(place(), W - 34 - r.length() * 7, 12), 10, 301, 12, LC.text);
}

// ---------- pages ----------
String signedNum(float v) {
  int n = lround(v * 10);
  return String(n > 0 ? "+" : "") + String(n / 10.0, 1);
}

String gearText(JsonObject s) {
  if (s["land"] | false) return "LANDED";
  const char* g = s["gear"] | "";
  return *g ? String("GEAR ") + g : String("");
}

void tape(int spd) {                    // the sliding speed scale, 2 m/s a pixel
  box(8, 36, 60, 252);
  t("M/S", 38, 41, 12, LC.lo, TC_DATUM);
  for (int v = max(0, (spd - 206) / 20 * 20); v <= spd + 206; v += 20) {
    int y = 161 - (v - spd) / 2;
    if (y < 60 || y > 276) continue;
    bool major = v % 100 == 0;
    spr.drawFastHLine(major ? 46 : 54, y, major ? 20 : 12, LC.lo);
    if (major) t(String(v), 43, y - 6, 12, LC.lo, TR_DATUM);
  }
  spr.fillTriangle(70, 161, 84, 146, 84, 176, LC.hi);
  spr.fillRect(84, 146, 72, 31, LC.hi);
  t(String(spd), 152, 149, 26, LC.bg, TR_DATUM);
}

void ring(JsonObject s) {               // one arc for each shield face, in the game's order
  box(262, 36, 210, 156, "SHIELDS");
  JsonArray f = s["face"];
  int all = val(s["shd"]), cx = 367, cy = 118;
  int n = min((int)f.size(), 6);
  if (!n && all < 0) { t("NO DATA", cx, cy - 7, 14, LC.lo, TC_DATUM); return; }
  for (int i = 0; i < max(n, 1); i++) {
    int p = n ? f[i] | 0 : all, span = 360 / max(n, 1);
    int mid = 180 + i * span, a = mid - span / 2 + (n > 1 ? 4 : 0), b = mid + span / 2 - (n > 1 ? 4 : 0);
    uint16_t c = p <= 25 ? LC.bad : p <= 50 ? LC.warn : LC.hi;
    if (n < 2) spr.drawArc(cx, cy, 54, 46, 0, 360, p > 0 ? c : LC.off, LC.bg, false);
    else spr.drawArc(cx, cy, 54, 46, (a + 360) % 360, (b + 360) % 360, p > 0 ? c : LC.off, LC.bg, false);
    if (n > 1) {
      float r = (180 - i * span) * DEG_TO_RAD;           // from the top, clockwise
      int tx = cx + lround(sinf(r - PI + 0.0f) * -70), ty = cy + lround(cosf(r) * 64);
      t(String(p), tx, ty - 6, 12, p <= 50 ? c : LC.text, TC_DATUM);
    }
  }
  t(all < 0 ? String("--") : String(all), cx, cy - 13, 26, LC.text, TC_DATUM);
}

void flightMfd(JsonObject s) {
  int spd = s["spd"] | 0;
  tape(spd);
  t(cut(up(s["n"] | ""), 176, 18), 82, 40, 18, LC.text);
  const char* mode = s["mode"] | "";
  bool spool = *mode && !(s["spool"] | false);
  t(*mode ? mode : "--", 82, 64, 14, LC.warn);
  String g = gearText(s);
  if (!strcmp(s["gear"] | "", "MOVING")) flag(g, 122, 64, 14, false); else t(g, 122, 64, 14, LC.lo);
  char hb[8]; snprintf(hb, sizeof hb, "%03d", (int)(s["hdg"] | 0) % 360);
  float vs = s["vs"] | 0.0f;
  line("ALT", up(metres(s["alt"])), 82, 86, 166);
  line("V/S", signedNum(vs), 82, 105, 166, vs < -5 ? 1 : 0);
  line("HDG", hb, 82, 124, 166);
  if (spool) flag("SPOOLING", 248, 155, 12, false, TR_DATUM);
  line("RALT", up(metres(s["ralt"])), 82, 188, 166);
  line("G", String((float)(s["g"] | 0.0f), 1), 82, 207, 166);
  line("G MAX", s["gmax"].isNull() ? String("--") : String((float)s["gmax"], 1), 82, 226, 166);
  line("ATM", s["atm"].isNull() ? String("--") : String((float)s["atm"], 2), 82, 245, 166);
  line("BOOST", val(s["bst"]) < 0 ? String("--") : String(val(s["bst"])) + "%", 82, 264, 166);
  ring(s);
  seg("HYD", val(s["hyd"]), 266, 204, 204);
  seg("QTM", val(s["qf"]), 266, 226, 204);
  seg("HULL", val(s["hull"]), 266, 248, 204, 50);
  seg("SHLD", val(s["shd"]), 266, 270, 204, 50);
}

void flightTerm(JsonObject s) {
  const char* mode = s["mode"] | "";
  t("> " + cut(up(s["n"] | ""), 200, 14), 12, 38, 14, LC.hi);
  t(String("MODE:") + (*mode ? mode : "--"), 250, 38, 14, LC.hi);
  if (*mode && !(s["spool"] | false)) flag("SPOOL", 328, 38, 14, false);
  t(gearText(s), 468, 38, 14, LC.hi, TR_DATUM);
  String spd = String((int)(s["spd"] | 0));
  t(spd, 8, 62, 64, LC.hi);
  t("M/S", 14 + spd.length() * 38, 96, 14, LC.lo);
  char hb[8]; snprintf(hb, sizeof hb, "%03d", (int)(s["hdg"] | 0) % 360);
  float vs = s["vs"] | 0.0f;
  line("ALT", up(metres(s["alt"])), 250, 62, 218);
  line("RALT", up(metres(s["ralt"])), 250, 80, 218);
  line("V/S", signedNum(vs), 250, 98, 218, vs < -5 ? 1 : 0);
  line("HDG", hb, 250, 116, 218);
  seg("HYD", val(s["hyd"]), 12, 144, 320);
  seg("QTM", val(s["qf"]), 12, 166, 320);
  seg("BST", val(s["bst"]), 12, 188, 320);
  seg("SHLD", val(s["shd"]), 12, 210, 320, 50);
  seg("HULL", val(s["hull"]), 12, 232, 320, 50);
  t("SHIELD FACES", 368, 144, 12, LC.lo);
  JsonArray f = s["face"];
  if (!f.size()) t("--", 368, 164, 14, LC.lo);
  for (int i = 0; i < min((int)f.size(), 5); i++) {
    int p = f[i] | 0;
    line(String(i + 1).c_str(), String(p) + "%", 368, 163 + i * 18, 84, p <= 25 ? 2 : p <= 50 ? 1 : 0);
  }
}

const char* LK[10] = {"pwr", "wpn", "thr", "shld", "cool", "qdrv", "radr", "prox", "hit", "misl"};
const char* STATES[6] = {"OFF", "NOMINAL", "CAUTION", "CAUTION", "WARNING", "WARNING"};
const char* PKEY[9]  = {"pp", "eng", "wpn", "cool", "life", "grav", "sens", "shg", "she"};
const char* PNAME[9] = {"PLANT", "ENG", "WPN", "COOL", "LIFE", "GRAV", "SENS", "SHGEN", "SHEMT"};

void gunList(int x, int y, int w, int rows, int lh) {
  JsonArray guns = doc["wep"]["w"];
  if (!guns.size()) { t("NONE", x, y, 14, LC.lo); return; }
  int i = 0;
  for (JsonObject g : guns) {
    if (i == rows - 1 && (int)guns.size() > rows) { t("+" + String(guns.size() - i) + " MORE", x, y + i * lh, 14, LC.lo); return; }
    bool on = g["on"] | false, rdy = g["r"] | false;
    int yy = y + i * lh;
    if (!term()) spr.fillRect(x, yy + 2, 10, 10, rdy ? LC.hi : on ? LC.warn : LC.off);
    t(cut(up(g["n"] | ""), w - 58, 14), x + (term() ? 0 : 18), yy, 14, on ? LC.text : LC.lo);
    if (rdy) t("RDY", x + w, yy, 14, LC.hi, TR_DATUM);
    else if (on) flag("WAIT", x + w, yy, 14, false, TR_DATUM);
    else t("OFF", x + w, yy, 14, LC.lo, TR_DATUM);
    i++;
  }
}

String count(const char* k) {
  JsonVariant v = doc["wep"]["cm"][k];
  return v.isNull() ? String("--") : String(v.as<int>());
}

void systemsMfd(JsonObject s) {
  static const char* N[10] = {"PWR", "WPN", "THR", "SHLD", "COOL", "QDRV", "RADR", "PROX", "HIT", "MISL"};
  for (int i = 0; i < 10; i++) {
    int x = 8 + (i % 5) * 94, y = 36 + (i / 5) * 48, st = constrain(lamp(LK[i]), 0, 5);
    bool lit = st == 1 || st == 2 || st == 4 || ((st == 3 || st == 5) && blinkOn);
    uint16_t c = st >= 4 ? LC.bad : st >= 2 ? LC.warn : LC.hi;
    spr.fillRect(x, y, 88, 42, !lit ? LC.bg : st == 1 ? LC.off : c);
    spr.drawRect(x, y, 88, 42, st ? c : LC.off);
    uint16_t ink = lit && st > 1 ? LC.bg : st > 1 ? c : st ? LC.hi : LC.lo;
    t(N[i], x + 44, y + 7, 14, ink, TC_DATUM);
    t(STATES[st], x + 44, y + 25, 12, st == 1 ? LC.lo : ink, TC_DATUM);
  }
  for (int i = 0; i < 9; i++) {
    int x = 8 + i * 52;
    bool on = s["pwr"][PKEY[i]] | 0;
    spr.fillRect(x, 134, 48, 18, on ? LC.off : LC.bg);
    spr.drawRect(x, 134, 48, 18, on ? LC.lo : LC.off);
    t(PNAME[i], x + 24, 137, 12, on ? LC.hi : LC.lo, TC_DATUM);
  }
  box(8, 160, 300, 128, cut("WEAPONS " + up(doc["wep"]["p"] | ""), 190, 12));
  if (doc["wep"]["lock"] | false) flag("GIMBAL LOCK", 298, 166, 12, false, TR_DATUM);
  gunList(18, 186, 280, 5, 19);
  box(318, 160, 154, 128);
  line("DECOY", count("d"), 328, 170, 134, 0, 18);
  line("NOISE", count("n"), 328, 196, 134, 0, 18);
  bool lights = s["lights"] | false, open = s["door"]["open"] | false, locked = s["door"]["lock"] | false;
  line("LIGHTS", lights ? "ON" : "OFF", 328, 224, 134, lights ? 0 : -1);
  if (!s["door"].isNull()) {
    line("DOORS", open ? "OPEN" : "SHUT", 328, 244, 134, open ? 1 : 0);
    line("LOCK", locked ? "ON" : "OFF", 328, 264, 134, locked ? 0 : -1);
  }
}

void systemsTerm(JsonObject s) {
  static const char* N[10] = {"POWER", "WEAPONS", "THRUST", "SHIELDS", "COOLERS", "Q-DRIVE", "RADAR", "PROXIMITY", "HIT", "MISSILE"};
  t("> SHIP SYSTEMS STATUS", 12, 38, 14, LC.hi);
  for (int i = 0; i < 10; i++) {
    int st = constrain(lamp(LK[i]), 0, 5);
    line(N[i], st == 1 ? "OK" : STATES[st], 12, 60 + i * 18, 200, st >= 4 ? 2 : st >= 2 ? 1 : st ? 0 : -1);
  }
  spr.drawFastVLine(226, 60, 178, LC.lo);
  t(cut("WEAPONS " + up(doc["wep"]["p"] | ""), 228, 14), 240, 60, 14, LC.lo);
  gunList(240, 80, 228, 5, 18);
  line("DECOY", count("d"), 240, 174, 104);
  line("NOISE", count("n"), 364, 174, 104);
  bool lights = s["lights"] | false, open = s["door"]["open"] | false, locked = s["door"]["lock"] | false;
  line("LIGHTS", lights ? "ON" : "OFF", 240, 194, 228, lights ? 0 : -1);
  if (!s["door"].isNull())
    line("DOORS", String(open ? "OPEN" : "SHUT") + (locked ? "/LOCKED" : ""), 240, 214, 228, open ? 1 : 0);
  int x = 12;
  for (int i = 0; i < 9; i++) {
    bool on = s["pwr"][PKEY[i]] | 0;
    t(PNAME[i], x, 250, 14, on ? LC.hi : LC.off);
    x += (strlen(PNAME[i]) + 1) * 8 + 11;
  }
}

void quantumL() {
  JsonObject q = doc["qt"];
  const char *st = q["s"] | "", *to = q["to"] | "";
  box(8, 36, 464, 66, "DESTINATION");
  t(*st ? st : "--", 462, 42, 14, jumping() ? LC.hi : LC.lo, TR_DATUM);
  t(cut(*to ? up(to) : String("NONE SET"), 440, 26), 18, 64, 26, *to ? LC.text : LC.lo);
  if (!strcmp(st, "TRAVELING")) {
    box(8, 110, 464, 108, "ARRIVAL IN");
    t(hms(val(q["eta"])), 14, 134, 64, LC.hi);
    if (!q["m"].isNull()) {
      t("DISTANCE", 462, 116, 12, LC.lo, TR_DATUM);
      t(up(dist(q["m"].as<double>())), 462, 156, 26, LC.text, TR_DATUM);
    }
  } else {
    box(8, 110, 464, 108, "DRIVE");
    seg("SPOOL", val(q["spool"]), 18, 142, 444, -1, 100);
    seg("CALIBRATE", val(q["cal"]), 18, 176, 444, -1, 100);
  }
  seg("QTM FUEL", val(doc["ship"]["qf"]), 18, 238, 444, 25, 100);
}

void contractL() {
  JsonObject j = doc["job"];
  if (j.isNull()) { message("No contract", "Track one in the mobiGlas"); return; }
  box(8, 36, 464, 230);
  wrapT(up(j["t"] | ""), 18, 44, 444, 2, 18, 22, LC.hi);
  const char* by = j["by"] | "";
  if (*by) t(cut("FROM " + up(by), 444, 12), 18, 92, 12, LC.lo);
  wrapT(up(j["o"] | ""), 18, 114, 444, 5, 14, 19, LC.text);
  int of = j["of"] | 0, n = j["n"] | 0, left = val(j["left"]);
  if (of) {
    t(String(n) + "/" + of + " DONE", 18, 224, 26, LC.text);
  }
  if (left >= 0) {
    if (left < 1800) flag(hms(left), 462, 224, 26, left < 600, TR_DATUM);
    else t(hms(left), 462, 224, 26, LC.hi, TR_DATUM);
  }
}

void pilotL() {
  JsonObject m = doc["me"];
  box(8, 36, 464, 64);
  seg("HP", val(m["hp"]), 18, 46, 212, 50);
  seg("O2", val(m["o2"]), 250, 46, 212, 50);
  seg("FOOD", val(m["food"]), 18, 72, 212, 30);
  seg("H2O", val(m["water"]), 250, 72, 212, 30);
  float grav = m["grav"] | 0.0f, pres = m["pres"] | 0.0f, rad = m["rad"] | 0.0f;
  line("HEART", m["hr"].isNull() ? String("--") : String(m["hr"].as<int>()) + " BPM", 18, 112, 212);
  line("BODY", temp(m["bt"]), 18, 134, 212);
  line("OUTSIDE", temp(m["temp"]), 18, 156, 212);
  line("GRAVITY", m["grav"].isNull() ? String("--") : String(grav, 2) + " G", 250, 112, 212);
  line("PRESSURE", m["pres"].isNull() ? String("--") : String(pres, 2) + " ATM", 250, 134, 212, !m["pres"].isNull() && pres < 0.5 ? 1 : 0);
  line("RADIATION", m["rad"].isNull() ? String("--") : String(rad, 2), 250, 156, 212, rad > 0 ? 1 : 0);
  if (!m["air"].isNull()) {
    if (m["air"] | false) t("AIR BREATHABLE", 18, 184, 14, LC.hi); else flag("NO AIR: HELMET ON", 18, 184, 14, true);
  }
  int tox = m["tox"] | 0;
  if (tox > 0) flag("INTOXICATED " + String(tox), 250, 184, 14, false);
  t(doc["role"] | "", 462, 184, 14, LC.hi, TR_DATUM);
  JsonObject v = doc["srv"];
  if (v.isNull()) return;
  box(8, 204, 464, 62, term() ? "GAME" : "");
  line("FPS", String((int)(v["fps"] | 0)), 18, term() ? 224 : 218, 212);
  line("PING", String((int)(v["ping"] | 0)) + " MS", 250, term() ? 224 : 218, 212);
  line("SERVER FPS", String((int)(v["sfps"] | 0)), 18, term() ? 246 : 241, 212);
  line("LOSS", String((float)(v["loss"] | 0.0f), 1) + "%", 250, term() ? 246 : 241, 212);
}

void loadL() {
  if (doc["load"].isNull()) { message("Nothing loading", "Starts when you buy or sell with auto-load"); return; }
  int left = loadLeft();
  box(8, 36, 464, 58, "CARGO");
  t(cut(up(loadCargo()), 444, 18), 18, 62, 18, LC.text);
  box(8, 102, 464, 164, left > 0 ? "SHIP READY IN" : "");
  uint16_t c = loadGuess() ? LC.warn : LC.hi;
  if (left > 0) t(hms(left), W / 2, 126, 64, c, TC_DATUM);
  else {
    t(loadGuess() ? "SHOULD BE READY" : "SHIP READY", W / 2, 134, 26, c, TC_DATUM);
    t(hms(-left) + " AGO", W / 2, 170, 14, LC.lo, TC_DATUM);
  }
  int n = 49, on = loadPct() * n / 100;
  for (int i = 0; i < n; i++) spr.fillRect(20 + i * 9, 206, 7, 16, i < on ? c : LC.off);
  t(cut(up(loadNote()), 444, 14), W / 2, 238, 14, LC.lo, TC_DATUM);
}

void renderL() {
  spr.fillSprite(LC.bg);
  // Scan lines, behind the text: across it they make the small letters unreadable.
  if (term()) for (int y = 1; y < 320; y += 3) spr.drawFastHLine(0, y, W, look == GREEN ? 0x00C1 : 0x1860);
  const char *bigMsg = "", *smallMsg = "";
  if (problem(bigMsg, smallMsg)) {
    t(term() ? "> STAR CITIZEN LINK" : "STAR CITIZEN LINK", 12, 12, 14, LC.lo);
    spr.drawFastHLine(0, 34, W, LC.lo);
    message(bigMsg, smallMsg);
    if (cfg.scBridge.length()) t(cfg.scBridge, W / 2, 240, 14, LC.lo, TC_DATUM);
    if (term() && millis() / 600 % 2) spr.fillRect(12, 296, 8, 14, LC.hi);
  } else {
    tabsL();
    JsonObject s = doc["ship"];
    if (page < 2 && s.isNull()) message("Not in a ship", "Sit in a seat to see the ship");
    else if (page == 0) { if (term()) flightTerm(s); else flightMfd(s); }
    else if (page == 1) { if (term()) systemsTerm(s); else systemsMfd(s); }
    else if (page == 2) quantumL();
    else if (page == 3) contractL();
    else if (page == 4) pilotL();
    else loadL();
    footerL();
    if (noteAt && millis() - noteAt < 2000) {
      spr.fillRect(110, 130, 260, 46, LC.bg);
      spr.drawRect(110, 130, 260, 46, LC.hi);
      t(autoJump ? "AUTO QUANTUM PAGE ON" : "AUTO QUANTUM PAGE OFF", W / 2, 146, 14, LC.hi, TC_DATUM);
    }
  }
  show(-40);
}

}  // namespace looks
