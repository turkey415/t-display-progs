// Remote control over the LAN: a small web page at http://<the display's IP>/ and the API behind
// it, so a display built into an enclosure can be changed without touching it.
//   GET  /api/state              what it is, what it is showing, and the apps it has (JSON)
//   POST /api/app?name=Big Clock switch apps (kept, like picking it in the menu)
//   POST /api/key?k=top|bottom   a short press of a key (top = usually the next page)
//   POST /api/bright?v=0..4      backlight step, 0 = brightest
//   POST /api/screen?on=0|1      screen off or on (the app keeps running)
//   POST /api/name?v=Desk        what this display is called
//   POST /api/look?v=0..3        how SC Telemetry looks (3.5" CYD only)
//   POST /api/restart
// POSTs answer with the new state. They need the header "X-Display: 1" and the display's own IP as
// the host, which stops web pages on other sites from sending them. There is no login: anyone on
// the LAN can switch apps. Settings, keys and passwords are not reachable from here, and neither is
// power off (nothing on the network could turn it back on).
#pragma once
#include <WebServer.h>
#include "version.h"
#include "common.h"

namespace remote {

// What the main sketch does for us.
struct Hooks {
  void (*pickApp)(int i);       // remember app i as the current one (not drawn yet)
  void (*redraw)();             // start the current app again
  void (*key)(int pin);         // a short press in the current app
} hooks;
const App* list = nullptr;
int        count = 0;
const int* running = nullptr;

#if defined(BOARD_CYD35)
const char* BOARD = "cyd35";
#elif defined(BOARD_CYD)
const char* BOARD = "cyd";
#else
const char* BOARD = "s3";
#endif

WebServer server(80);
String name;
bool   on = false;

const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Display</title><style>
body{background:#111110;color:#f0efec;font:16px/1.4 system-ui,sans-serif;margin:0 auto;max-width:560px;padding:18px}
h1{font-size:21px;margin:0}small{color:#898781}h2{font-size:12px;letter-spacing:1px;text-transform:uppercase;color:#898781;margin:20px 0 8px}
.g{display:grid;grid-template-columns:1fr 1fr;gap:8px}
button{background:#2b2b29;color:inherit;border:1px solid #444;border-radius:9px;padding:13px 8px;font:inherit;cursor:pointer}
button.on{background:#3987e5;border-color:#3987e5}button:disabled{opacity:.5}input{width:100%;accent-color:#f4a92a}#m{color:#e66767;min-height:1.4em}
</style></head><body><h1 id="n">...</h1><small id="i"></small><div id="m" role="status"></div>
<h2>Keys</h2><div class="g"><button data-p="key?k=top">Top key (next page)</button><button data-p="key?k=bottom">Bottom key</button></div>
<h2>App</h2><div class="g" id="a"></div>
<div id="lb" hidden><h2>Star Citizen look</h2><div class="g" id="l"></div></div>
<h2><label for="b">Brightness</label></h2><input type="range" id="b" min="0" max="4">
<h2>Display</h2><div class="g"><button id="s">Screen off</button><button id="r">Rename</button><button id="x">Restart</button></div>
<script>
const $=i=>document.getElementById(i);let s;
function draw(d){s=d;document.title=$('n').textContent=d.name;$('s').textContent=d.screen?'Screen off':'Screen on';$('i').textContent='v'+d.version+' \u00b7 '+d.ip+' \u00b7 '+d.rssi+' dBm';
$('b').max=d.levels-1;$('b').value=d.levels-1-d.bright;$('a').replaceChildren(...d.apps.map(n=>{const b=document.createElement('button');
b.textContent=n;b.className=n===d.app?'on':'';b.dataset.p='app?name='+encodeURIComponent(n);return b}));
$('lb').hidden=!d.looks;if(d.looks)$('l').replaceChildren(...d.looks.map((n,i)=>{const b=document.createElement('button');b.textContent=n;b.className=i===d.look?'on':'';b.dataset.p='look?v='+i;return b}))}
async function go(p){const o=p?{method:'POST',headers:{'X-Display':'1'}}:{};try{const r=await fetch('/api/'+(p||'state'),o),d=await r.json();
if(!r.ok)throw Error(d.error);draw(d);$('m').textContent=''}catch(e){$('m').textContent=p?'Not done: '+e.message:'Display not answering'}}
document.addEventListener('click',e=>{const p=e.target.dataset.p;if(p)go(p)});
$('b').onchange=e=>go('bright?v='+(s.levels-1-e.target.value));
$('r').onclick=()=>{const v=prompt('Name for this display',s.name);if(v)go('name?v='+encodeURIComponent(v))};
$('s').onclick=()=>go('screen?on='+(s.screen?0:1));
$('x').onclick=()=>{if(confirm('Restart this display?'))go('restart')};
go();setInterval(()=>go(),10000);
</script></body></html>)HTML";

// Names go into JSON as they are, so quotes, backslashes and control characters are dropped.
// Kept to about 32 bytes.
String clean(const String& in) {
  String out;
  for (char c : in) {
    if (out.length() >= 32 && ((uint8_t)c & 0xC0) != 0x80) break;    // full, but never cut inside a UTF-8 letter
    if ((uint8_t)c >= 0x20 && c != '"' && c != '\\' && c != 0x7F) out += c;
  }
  out.trim();
  return out;
}

void sendState() {
  String j;
  j.reserve(700);
  j = "{\"suite\":\"t-display-progs\",\"name\":\"" + name + "\",\"board\":\"" + BOARD + "\",\"version\":\"" FW_VERSION "\"";
  j += ",\"mac\":\"" + WiFi.macAddress() + "\",\"ip\":\"" + WiFi.localIP().toString() + "\",\"rssi\":" + String(WiFi.RSSI());
  j += ",\"uptime\":" + String((uint32_t)(esp_timer_get_time() / 1000000));
  j += ",\"heap\":" + String(ESP.getFreeHeap()) + ",\"block\":" + String(ESP.getMaxAllocHeap());
  j += ",\"bright\":" + String(cfg.bright) + ",\"levels\":" + String(NUM_BRIGHT);
  j += String(",\"screen\":") + (screenOff() ? "false" : "true");
  j += ",\"backlight\":" + String(backlightPct());
#ifdef BOARD_CYD35
  j += ",\"look\":" + String(sctel::big::looks::look) + ",\"looks\":[";
  for (int i = 0; i < sctel::big::looks::COUNT; i++) j += String(i ? "," : "") + "\"" + sctel::big::looks::NAMES[i] + "\"";
  j += "]";
#endif
  j += ",\"app\":\"" + String(list[*running].name) + "\",\"apps\":[";
  for (int i = 0; i < count; i++) { if (i) j += ','; j += '"'; j += list[i].name; j += '"'; }
  j += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

void fail(int code, const char* why) {
  server.send(code, "application/json", String("{\"error\":\"") + why + "\"}");
}

bool allowed() {
  if (server.header("X-Display") == "1" && server.hostHeader() == WiFi.localIP().toString()) return true;
  fail(403, "forbidden");
  return false;
}

void onApp() {
  if (!allowed()) return;
  String want = server.arg("name");
  for (int i = 0; i < count; i++) {
    if (want != list[i].name) continue;
    hooks.pickApp(i);
    sendState();                 // answer first: an app's start() can take seconds to fetch things
    hooks.redraw();
    return;
  }
  fail(404, "no such app");
}

void onKey() {
  if (!allowed()) return;
  String k = server.arg("k");
  if (k != "top" && k != "bottom") { fail(400, "k is top or bottom"); return; }
  sendState();
  hooks.key(k == "top" ? BTN_B : BTN_A);
}

void onBright() {
  if (!allowed()) return;
  String v = server.arg("v");
  if (v.length() != 1 || v[0] < '0' || v[0] >= '0' + NUM_BRIGHT) { fail(400, "v is 0 to 4"); return; }
  setBrightness(v[0] - '0');
  sendState();
}

void onScreen() {
  if (!allowed()) return;
  String v = server.arg("on");
  if (v != "0" && v != "1") { fail(400, "on is 0 or 1"); return; }
  setScreen(v == "1");
  sendState();
}

#ifdef BOARD_CYD35
void onLook() {
  if (!allowed()) return;
  String v = server.arg("v");
  if (v.length() != 1 || v[0] < '0' || v[0] >= '0' + sctel::big::looks::COUNT) { fail(400, "v is 0 to 3"); return; }
  sctel::big::looks::set(v[0] - '0');
  sctel::dirty = true;
  sendState();
}

#ifdef SHOT
// Test builds only: a page of SC Telemetry as raw RGB565 (big-endian), 480x320 and the rest of the last strip.
void onShot() {
  if (server.hasArg("src")) { cfg.scBridge = server.arg("src"); sendState(); return; }   // until the restart
  int keepP = sctel::page, keepL = sctel::big::looks::look;
  sctel::page = server.arg("page").toInt();
  sctel::big::looks::look = server.arg("look").toInt();
  if (server.hasArg("t")) sctel::doc["load"]["left"] = server.arg("t").toInt();
  server.setContentLength(6 * 480 * 56 * 2);
  server.send(200, "application/octet-stream", "");
  uint32_t us = 0;
  for (band = 0; band < 6; band++) {
    spr.setOrigin(0, -56 * band);
    uint32_t t0 = micros();
    sctel::big::render();
    us += micros() - t0;
    server.client().write((uint8_t*)spr.getPointer(), 480 * 56 * 2);
  }
  band = 0; spr.setOrigin(0, 0);
  Serial.printf("shot page %d look %d: %u ms\n", sctel::page, sctel::big::looks::look, us / 1000);
  sctel::page = keepP; sctel::big::looks::look = keepL;
}
#endif
#endif

void onName() {
  if (!allowed()) return;
  String v = clean(server.arg("v"));
  if (!v.length()) { fail(400, "empty name"); return; }
  name = v;
  Preferences p;
  p.begin("suite", false);
  p.putString("dname", name);
  p.end();
  sendState();
}

void onRestart() {
  if (!allowed()) return;
  sendState();
  delay(300);
  ESP.restart();
}

void begin(const App* apps, int n, const int* current, Hooks h) {
  list = apps; count = n; running = current; hooks = h;
  Preferences p;
  p.begin("suite", true);
  name = p.getString("dname", "");
  p.end();
  if (!name.length()) {          // until it is named: the board and the end of its MAC address
    String mac = WiFi.macAddress();
#if defined(BOARD_CYD35)
    name = "CYD 3.5 ";
#elif defined(BOARD_CYD)
    name = "CYD 2.8 ";
#else
    name = "T-Display ";
#endif
    name += mac.substring(12, 14) + mac.substring(15, 17);
  }
  static const char* HEADERS[] = {"X-Display"};
  server.collectHeaders(HEADERS, 1);
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html; charset=utf-8", PAGE); });
  server.on("/api/state", HTTP_GET, sendState);
  server.on("/api/app", HTTP_POST, onApp);
  server.on("/api/key", HTTP_POST, onKey);
  server.on("/api/bright", HTTP_POST, onBright);
  server.on("/api/screen", HTTP_POST, onScreen);
#ifdef BOARD_CYD35
  server.on("/api/look", HTTP_POST, onLook);
#ifdef SHOT
  server.on("/api/shot", HTTP_GET, onShot);
#endif
#endif
  server.on("/api/name", HTTP_POST, onName);
  server.on("/api/restart", HTTP_POST, onRestart);
  server.onNotFound([] { fail(404, "not found"); });
  server.begin();
  on = true;
  Serial.printf("remote: http://%s/  heap %u free, %u largest\n", WiFi.localIP().toString().c_str(),
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void tick() { if (on) server.handleClient(); }

// The setup hotspot has its own web server on port 80.
void stop() { if (on) { server.stop(); on = false; } }

}  // namespace remote
