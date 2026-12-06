#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LovyanGFX.hpp>
#include <math.h>

// ============================================================================
// Hardware Pinout Configuration (ESP32-C3 + ST7789 240x320)
// Adjust these pins to match your wiring before flashing.
// ============================================================================
#define PIN_SCK   2
#define PIN_MOSI  3
#define PIN_DC    4
#define PIN_RST   5
#define PIN_CS    7
#define PIN_BL    -1  // Set GPIO if backlight is wired to MCU, -1 if tied to 3.3V
#define PIN_BTN   9   // Onboard BOOT button (short press: next page, hold 3s: Wi-Fi setup)

// ============================================================================
// Display Driver (LovyanGFX)
// ============================================================================
class LGFX_DeskBuddy : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 _panel_instance;
  lgfx::Bus_SPI      _bus_instance;
  lgfx::Light_PWM    _light_instance;

public:
  LGFX_DeskBuddy(void) {
    {
      auto cfg = _bus_instance.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = 40000000;
      cfg.freq_read   = 16000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = PIN_SCK;
      cfg.pin_mosi    = PIN_MOSI;
      cfg.pin_miso    = -1;
      cfg.pin_dc      = PIN_DC;
      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }
    {
      auto cfg = _panel_instance.config();
      cfg.pin_cs           = PIN_CS;
      cfg.pin_rst          = PIN_RST;
      cfg.pin_busy         = -1;
      cfg.panel_width      = 240;
      cfg.panel_height     = 320;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.offset_rotation  = 0;
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits  = 1;
      cfg.readable         = false;
      cfg.invert           = true;
      cfg.rgb_order        = false;
      cfg.dlen_16bit       = false;
      cfg.bus_shared       = false;
      _panel_instance.config(cfg);
    }
    if (PIN_BL >= 0) {
      auto cfg = _light_instance.config();
      cfg.pin_bl      = PIN_BL;
      cfg.invert      = false;
      cfg.freq        = 5000;
      cfg.pwm_channel = 0;
      _light_instance.config(cfg);
      _panel_instance.setLight(&_light_instance);
    }
    setPanel(&_panel_instance);
  }
};

static LGFX_DeskBuddy lcd;
static LGFX_Sprite canvas(&lcd);

// 4-bit E-Ink Paper + Claude Code Palette (13 colors, 38.4KB RAM)
static const uint16_t COL_PAPER       = 0;
static const uint16_t COL_PAPER_DIM   = 1;
static const uint16_t COL_INK         = 2;
static const uint16_t COL_INK_MUTED   = 3;
static const uint16_t COL_DESK        = 4;
static const uint16_t COL_CLAUDE      = 5;
static const uint16_t COL_CLAUDE_TOP  = 6;
static const uint16_t COL_CLAUDE_DARK = 7;
static const uint16_t COL_KB_DECK     = 8;
static const uint16_t COL_KB_SIDE     = 9;
static const uint16_t COL_WHITE       = 10;
static const uint16_t COL_OK          = 11;
static const uint16_t COL_ACCENT      = 12;

// ============================================================================
// Persistent Settings & Captive Portal Onboarding
// ============================================================================
static Preferences prefs;
static String cfgSsid       = "";
static String cfgPass       = "";
static String cfgBridgeIp   = "";
static uint16_t cfgPort     = 8765;
static uint16_t cfgCycleSec = 10; // 0 = manual only, >0 = auto-cycle seconds

static bool portalMode = false;
static WebServer server(80);
static DNSServer dnsServer;

static int currentPage = 0; // 0: PC, 1: Net, 2: Gold & Fuel, 3: Antigravity Tokens
static const int NUM_PAGES = 4;

struct VibeData {
  bool online = false;
  String pcName = "MY-PC";
  float cpu = 0.0f;
  float ramPct = 0.0f;
  float ramUsed = 0.0f;
  float ramTot = 0.0f;
  float diskPct = 0.0f;
  float dlMbps = 0.0f;
  float ulMbps = 0.0f;
  String sjcBuy = "--", sjcSell = "--";
  String nhanBuy = "--", nhanSell = "--";
  String ron95 = "--", e5 = "--", diesel = "--";
  String priceTs = "--:--";
  long agyIn = 0;
  long agyOut = 0;
  long agyCtx = 0;
  long agyLastOut = 0;
  int agyHist[11] = {0};
  bool agyLive = false;
};

static VibeData bdata;
static float dlHist[11] = {0};
static float ulHist[11] = {0};

static unsigned long lastPollMs  = 0;
static unsigned long lastAnimMs  = 0;
static unsigned long lastCycleMs = 0;
static unsigned long lastBurstMs = 0;
static unsigned long btnDownMs   = 0;
static bool btnWasDown           = false;
static int animFrame             = 0;
static bool needsRedraw          = true;
static long lastRemoteSeq        = -1;
static long prevAgyIn            = 0;
static long prevAgyOut           = 0;
static float prevDlMbps          = 0.0f;
static int activityLevel         = 0; // 0..100

// ============================================================================
// Geometry Helpers
// ============================================================================
struct Pt { float x, y; };

void drawQuad(Pt p0, Pt p1, Pt p2, Pt p3, int fillCol, int strokeCol = -1) {
  if (fillCol >= 0) {
    canvas.fillTriangle((int)p0.x, (int)p0.y, (int)p1.x, (int)p1.y, (int)p2.x, (int)p2.y, fillCol);
    canvas.fillTriangle((int)p0.x, (int)p0.y, (int)p2.x, (int)p2.y, (int)p3.x, (int)p3.y, fillCol);
  }
  if (strokeCol >= 0) {
    canvas.drawLine((int)p0.x, (int)p0.y, (int)p1.x, (int)p1.y, strokeCol);
    canvas.drawLine((int)p1.x, (int)p1.y, (int)p2.x, (int)p2.y, strokeCol);
    canvas.drawLine((int)p2.x, (int)p2.y, (int)p3.x, (int)p3.y, strokeCol);
    canvas.drawLine((int)p3.x, (int)p3.y, (int)p0.x, (int)p0.y, strokeCol);
  }
}

Pt bilerp(const Pt q[4], float u, float v) {
  float tx = q[0].x + (q[1].x - q[0].x) * u;
  float ty = q[0].y + (q[1].y - q[0].y) * u;
  float bx = q[3].x + (q[2].x - q[3].x) * u;
  float by = q[3].y + (q[2].y - q[3].y) * u;
  return { tx + (bx - tx) * v, ty + (by - ty) * v };
}

Pt rotPt(float cx, float cy, float lx, float ly, float ca, float sa) {
  return { cx + lx * ca - ly * sa, cy + lx * sa + ly * ca };
}

// ============================================================================
// Captive Portal HTML & Handlers
// ============================================================================
const char PORTAL_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>DeskBuddy Setup</title>
  <style>
    body{font-family:system-ui,sans-serif;background:#F8F6F0;color:#18181B;margin:0;padding:18px}
    .card{max-width:400px;margin:0 auto;background:#fff;border:2px solid #18181B;border-radius:12px;padding:20px}
    h2{margin:0 0 4px;color:#EB6B2C;font-size:20px}
    .sub{margin:0 0 16px;font-size:13px;color:#6B6862}
    label{display:block;font-size:13px;font-weight:700;margin:12px 0 4px}
    .hint{font-size:11px;color:#6B6862;margin:3px 0 0;line-height:1.35}
    input,select{width:100%;box-sizing:border-box;padding:10px;border:1.5px solid #D4D0C8;border-radius:7px;font-size:14px;background:#fff}
    .row{display:flex;gap:8px;align-items:center}
    .btn-sm{padding:10px 12px;background:#EFECE4;color:#18181B;border:1.5px solid #D4D0C8;border-radius:7px;font-size:12px;font-weight:600;cursor:pointer;white-space:nowrap}
    .btn-main{width:100%;margin-top:18px;padding:12px;background:#EB6B2C;color:#fff;border:none;border-radius:8px;font-size:15px;font-weight:700;cursor:pointer}
  </style>
</head>
<body>
  <div class="card">
    <h2>DeskBuddy Claude Setup</h2>
    <p class="sub">Connect your desk monitor to Wi-Fi and your computer.</p>
    <form method="POST" action="/save">
      <label>1. Choose Wi-Fi Network</label>
      <div class="row">
        <select id="wifiSel" onchange="onWifiPick()">
          %WIFI_OPTIONS%
          <option value="__manual__">Type Wi-Fi name manually...</option>
        </select>
        <button type="button" class="btn-sm" onclick="location.href='/rescan'">Scan</button>
      </div>
      <input id="ssidInput" name="ssid" required placeholder="Enter Wi-Fi Name (SSID)" value="%SSID%" style="margin-top:8px">

      <label>2. Wi-Fi Password</label>
      <input name="pass" type="password" placeholder="Leave blank if open Wi-Fi" value="%PASS%">

      <label>3. Your Computer's IP Address</label>
      <input name="ip" required placeholder="e.g. 192.168.1.100" value="%IP%">
      <div class="hint">Run <b>python pc_stats_server.py</b> on your PC and enter the Bridge IP shown in the terminal.</div>

      <label>4. Page Switching</label>
      <select name="cycle">
        <option value="10" %C10%>Auto-switch every 10 seconds (Recommended)</option>
        <option value="5"  %C5%>Auto-switch every 5 seconds</option>
        <option value="30" %C30%>Auto-switch every 30 seconds</option>
        <option value="0"  %C0%>Manual only (press BOOT button)</option>
      </select>
      <div class="hint">Switches between PC Stats, Network Speed, Gold/Fuel, and Antigravity Tokens.</div>

      <input type="hidden" name="port" value="%PORT%">
      <button type="submit" class="btn-main">Save &amp; Start DeskBuddy</button>
    </form>
  </div>
  <script>
    function onWifiPick(){
      var sel = document.getElementById('wifiSel');
      var inp = document.getElementById('ssidInput');
      if(sel.value === '__manual__'){ inp.style.display='block'; inp.value=''; inp.focus(); }
      else { inp.value = sel.value; }
    }
    window.onload = function(){
      var sel = document.getElementById('wifiSel');
      var inp = document.getElementById('ssidInput');
      if(!inp.value && sel.options.length > 1){ inp.value = sel.options[0].value; }
    };
  </script>
</body>
</html>
)rawliteral";

static String scannedWifiOptions = "";

void scanNearbyWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  WiFi.disconnect();
  delay(100);
  int n = WiFi.scanNetworks();
  scannedWifiOptions = "";
  for (int i = 0; i < n && i < 15; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    // Skip duplicates
    if (scannedWifiOptions.indexOf("\"" + s + "\"") >= 0) continue;
    int rssi = WiFi.RSSI(i);
    String bars = (rssi > -60) ? "Strong" : ((rssi > -75) ? "Good" : "Weak");
    scannedWifiOptions += "<option value=\"" + s + "\">" + s + " (" + bars + ")</option>\n";
  }
  WiFi.scanDelete();
}

void sendPortalPage() {
  String html = FPSTR(PORTAL_HTML);
  html.replace("%WIFI_OPTIONS%", scannedWifiOptions);
  html.replace("%SSID%", cfgSsid);
  html.replace("%PASS%", cfgPass);
  html.replace("%IP%", cfgBridgeIp);
  html.replace("%PORT%", String(cfgPort));
  html.replace("%C10%", cfgCycleSec == 10 ? "selected" : "");
  html.replace("%C5%",  cfgCycleSec == 5  ? "selected" : "");
  html.replace("%C30%", cfgCycleSec == 30 ? "selected" : "");
  html.replace("%C0%",  cfgCycleSec == 0  ? "selected" : "");
  server.send(200, "text/html", html);
}

void sendCaptiveRedirect() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

void startOnboardingPortal() {
  portalMode = true;
  scanNearbyWifi();
  WiFi.mode(WIFI_AP);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP("DeskBuddy-Setup", "12345678");
  delay(300);

  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer.start(53, "*", WiFi.softAPIP());

  server.on("/", HTTP_GET, sendPortalPage);
  server.on("/rescan", HTTP_GET, []() {
    scanNearbyWifi();
    WiFi.mode(WIFI_AP);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    WiFi.softAP("DeskBuddy-Setup", "12345678");
    sendPortalPage();
  });

  // Android / iOS / macOS / Windows / Firefox Captive Portal auto-popup probes
  server.on("/generate_204", HTTP_GET, sendCaptiveRedirect);
  server.on("/gen_204", HTTP_GET, sendCaptiveRedirect);
  server.on("/hotspot-detect.html", HTTP_GET, sendCaptiveRedirect);
  server.on("/library/test/success.html", HTTP_GET, sendCaptiveRedirect);
  server.on("/connecttest.txt", HTTP_GET, sendCaptiveRedirect);
  server.on("/ncsi.txt", HTTP_GET, sendCaptiveRedirect);
  server.on("/redirect", HTTP_GET, sendCaptiveRedirect);
  server.on("/canonical.html", HTTP_GET, sendCaptiveRedirect);
  server.on("/success.txt", HTTP_GET, sendCaptiveRedirect);

  server.on("/save", HTTP_POST, []() {
    prefs.begin("deskbuddy", false);
    prefs.putString("ssid", server.arg("ssid"));
    prefs.putString("pass", server.arg("pass"));
    prefs.putString("ip",   server.arg("ip"));
    prefs.putUShort("port", server.arg("port").toInt() > 0 ? server.arg("port").toInt() : 8765);
    prefs.putUShort("cycle", server.arg("cycle").toInt());
    prefs.end();

    server.send(200, "text/html", "<html><body style='font-family:sans-serif;padding:30px;text-align:center'><h2>Saved! Rebooting DeskBuddy...</h2></body></html>");
    delay(1200);
    ESP.restart();
  });

  server.onNotFound([]() {
    if (server.hostHeader() == "192.168.4.1") {
      sendPortalPage();
    } else {
      sendCaptiveRedirect();
    }
  });

  server.begin();
}

void drawOnboardingScreen() {
  canvas.fillSprite(COL_PAPER);

  canvas.fillRect(0, 0, 320, 28, COL_CLAUDE);
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_WHITE, COL_CLAUDE);
  canvas.setTextDatum(MC_DATUM);
  canvas.drawString("DESKBUDDY CLAUDE - SETUP", 160, 14);

  canvas.fillRoundRect(16, 40, 288, 184, 10, COL_WHITE);
  canvas.drawRoundRect(16, 40, 288, 184, 10, COL_INK);

  canvas.setTextDatum(TL_DATUM);
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_INK_MUTED, COL_WHITE);
  canvas.drawString("1. Connect your phone/PC to Wi-Fi:", 28, 52);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_CLAUDE, COL_WHITE);
  canvas.drawString("DeskBuddy-Setup", 28, 72);

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_INK, COL_WHITE);
  canvas.drawString("Pass: 12345678", 28, 96);

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_INK_MUTED, COL_WHITE);
  canvas.drawString("2. Open browser and go to:", 28, 120);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_INK, COL_WHITE);
  canvas.drawString("http://192.168.4.1", 28, 142);

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_OK, COL_WHITE);
  canvas.drawString("3. Enter Wi-Fi & PC Bridge IP!", 28, 174);

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_WHITE);
  canvas.drawString("Hold BOOT (IO9) 3s anytime to re-open setup.", 28, 198);

  canvas.pushSprite(0, 0);
}

// ============================================================================
// Fetch Data from PC Bridge
// ============================================================================
void pollBridge(bool forcePriceRefresh = false) {
  if (WiFi.status() != WL_CONNECTED || cfgBridgeIp.length() == 0) {
    bdata.online = false;
    return;
  }

  WiFiClient client;
  if (!client.connect(cfgBridgeIp.c_str(), cfgPort, 500)) {
    bdata.online = false;
    Serial.printf("[POLL] Failed to connect to %s:%d\n", cfgBridgeIp.c_str(), cfgPort);
    return;
  }

  HTTPClient http;
  http.setTimeout(800);
  String path = forcePriceRefresh ? "/api/refresh" : "/api/status";
  String url  = "http://" + cfgBridgeIp + ":" + String(cfgPort) + path;
  if (!http.begin(client, url)) {
    bdata.online = false;
    Serial.println("[POLL] http.begin failed");
    return;
  }

  int code = http.GET();
  Serial.printf("[POLL] HTTP %d\n", code);
  if (code == 200) {
    String payload = http.getString();
    JsonDocument doc;
    if (!deserializeJson(doc, payload)) {
      bdata.online   = true;
      bdata.pcName   = doc["pc"] | "MY-PC";
      bdata.cpu      = doc["cpu"] | 0.0f;
      bdata.ramPct   = doc["ram_pct"] | 0.0f;
      bdata.ramUsed  = doc["ram_used"] | 0.0f;
      bdata.ramTot   = doc["ram_tot"] | 0.0f;
      bdata.diskPct  = doc["disk_pct"] | 0.0f;
      bdata.dlMbps   = doc["dl_mbps"] | 0.0f;
      bdata.ulMbps   = doc["ul_mbps"] | 0.0f;
      bdata.sjcBuy   = doc["sjc_buy"] | "--";
      bdata.sjcSell  = doc["sjc_sell"] | "--";
      bdata.nhanBuy  = doc["nhan_buy"] | "--";
      bdata.nhanSell = doc["nhan_sell"] | "--";
      bdata.ron95    = doc["ron95"] | "--";
      bdata.e5       = doc["e5"] | "--";
      bdata.diesel   = doc["do"] | "--";
      bdata.priceTs  = doc["price_ts"] | "--:--";
      bdata.agyIn      = doc["agy_in"] | 0L;
      bdata.agyOut     = doc["agy_out"] | 0L;
      bdata.agyCtx     = doc["agy_ctx"] | 0L;
      bdata.agyLastOut = doc["agy_last_out"] | 0L;
      bdata.agyLive    = doc["agy_live"] | false;

      if ((bdata.agyOut > prevAgyOut && prevAgyOut > 0) || (bdata.agyIn > prevAgyIn && prevAgyIn > 0)) {
        lastBurstMs = millis();
      }
      prevAgyIn  = bdata.agyIn;
      prevAgyOut = bdata.agyOut;

      // Compute unified activity level (0..100) from CPU, RAM, Network & Token burst
      int cpuScore = constrain((int)bdata.cpu, 0, 100);
      int ramScore = constrain((int)((bdata.ramPct - 45.0f) * 1.6f), 0, 100);
      int netScore = constrain((int)((bdata.dlMbps + bdata.ulMbps) * 10.0f), 0, 100);
      bool tokenBurst = (lastBurstMs > 0 && (millis() - lastBurstMs) < 6000UL);
      int tokScore = tokenBurst ? 95 : (bdata.agyLive ? 45 : 0);
      activityLevel = max(max(cpuScore, ramScore), max(netScore, tokScore));
      JsonArray arr = doc["agy_hist"].as<JsonArray>();
      if (!arr.isNull()) {
        int idx = 0;
        for (JsonVariant v : arr) {
          if (idx < 11) bdata.agyHist[idx++] = v.as<int>();
        }
      }
      long rSeq = doc["remote_seq"] | -1L;
      if (rSeq > 0 && rSeq != lastRemoteSeq) {
        lastRemoteSeq = rSeq;
        int rPage = doc["remote_page"] | -1;
        if (rPage >= 0 && rPage < NUM_PAGES) {
          currentPage = rPage;
          lastCycleMs = millis();
        }
        int rCycle = doc["remote_cycle"] | -1;
        if (rCycle >= 0) {
          cfgCycleSec = (uint16_t)rCycle;
        }
      }

      for (int i = 0; i < 10; i++) {
        dlHist[i] = dlHist[i + 1];
        ulHist[i] = ulHist[i + 1];
      }
      dlHist[10] = bdata.dlMbps;
      ulHist[10] = bdata.ulMbps;
    }
  } else {
    bdata.online = false;
  }
  http.end();
}

// ============================================================================
// Claude Code Buddy + Diagonal Desk + 65% Mechanical Computer Keyboard
// ============================================================================
static float deskY(float x) {
  return 82.0f + (128.0f - 82.0f) * (x / 164.0f);
}

void drawClaudeVibeScene() {
  int tap = animFrame % 4;
  float bob = (tap == 1 || tap == 3) ? -2.0f : 0.0f;

  canvas.setClipRect(0, 29, 164, 211);

  const float rad = 15.7f * 3.14159265f / 180.0f;
  const float ca = cosf(rad);
  const float sa = sinf(rad);
  const float cx = 102.0f;
  const float cy = deskY(102.0f) + 4.0f + bob;

  // 3D Top Bevel
  drawQuad(
    rotPt(cx, cy, -34, -44, ca, sa),
    rotPt(cx, cy, -28, -50, ca, sa),
    rotPt(cx, cy,  34, -50, ca, sa),
    rotPt(cx, cy,  28, -44, ca, sa),
    COL_CLAUDE_TOP, COL_INK
  );
  // 3D Right Side
  drawQuad(
    rotPt(cx, cy, 28, -44, ca, sa),
    rotPt(cx, cy, 34, -50, ca, sa),
    rotPt(cx, cy, 34,   4, ca, sa),
    rotPt(cx, cy, 28,  10, ca, sa),
    COL_CLAUDE_DARK, COL_INK
  );
  // Front Orange Blocky Body
  drawQuad(
    rotPt(cx, cy, -34, -44, ca, sa),
    rotPt(cx, cy,  28, -44, ca, sa),
    rotPt(cx, cy,  28,  10, ca, sa),
    rotPt(cx, cy, -34,  10, ca, sa),
    COL_CLAUDE, COL_INK
  );

  // 8-bit "Deal With It" Pixel Sunglasses
  static const char* glasses[5] = {
    "########################",
    " #W#W#####    #W#W##### ",
    "  ##W#W###    ##W#W###  ",
    "   ###W#W#     ###W#W#  ",
    "    #####       #####   "
  };
  const float p = 2.6f;
  const float gx = -34.0f;
  const float gy = -34.0f;
  bool glint = (animFrame % 8 == 0);

  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 24; c++) {
      char ch = glasses[r][c];
      if (ch == ' ') continue;
      uint16_t col = (ch == 'W') ? COL_WHITE : COL_INK;
      if (glint && r == 1 && (c == 6 || c == 19)) col = COL_WHITE;
      float lx = gx + c * p;
      float ly = gy + r * p;
      drawQuad(
        rotPt(cx, cy, lx,     ly,     ca, sa),
        rotPt(cx, cy, lx + p, ly,     ca, sa),
        rotPt(cx, cy, lx + p, ly + p, ca, sa),
        rotPt(cx, cy, lx,     ly + p, ca, sa),
        col, -1
      );
    }
  }

  // Foreground Desk Area
  drawQuad({0, deskY(0)}, {164, deskY(164)}, {164, 240}, {0, 240}, COL_DESK, -1);

  // 65% Computer Mechanical Keyboard
  const Pt kbTop[4] = {
    { 46.0f,  deskY(46.0f) + 2.0f },
    { 152.0f, deskY(152.0f) + 2.0f },
    { 112.0f, 194.0f },
    { 8.0f,   162.0f }
  };

  drawQuad(
    kbTop[3], kbTop[2],
    { kbTop[2].x, kbTop[2].y + 18.0f },
    { kbTop[3].x, kbTop[3].y + 18.0f },
    COL_WHITE, COL_INK
  );
  canvas.fillCircle(78, 195, 3, COL_INK);
  canvas.fillRect(48, 184, 6, 3, COL_INK);
  canvas.fillRect(58, 187, 5, 3, COL_INK);

  drawQuad(
    kbTop[2], kbTop[1],
    { kbTop[1].x, kbTop[1].y + 15.0f },
    { kbTop[2].x, kbTop[2].y + 18.0f },
    COL_KB_SIDE, COL_INK
  );

  drawQuad(kbTop[0], kbTop[1], kbTop[2], kbTop[3], COL_KB_DECK, COL_INK);

  struct KeySpan { float u0, u1; };
  static const KeySpan row0[6]  = { {0.04f,0.14f}, {0.15f,0.24f}, {0.25f,0.65f}, {0.66f,0.76f}, {0.77f,0.86f}, {0.87f,0.96f} };
  static const KeySpan row1[9]  = { {0.04f,0.18f}, {0.19f,0.27f}, {0.28f,0.36f}, {0.37f,0.45f}, {0.46f,0.54f}, {0.55f,0.63f}, {0.64f,0.72f}, {0.73f,0.82f}, {0.83f,0.96f} };
  static const KeySpan row2[9]  = { {0.04f,0.16f}, {0.17f,0.25f}, {0.26f,0.34f}, {0.35f,0.43f}, {0.44f,0.52f}, {0.53f,0.61f}, {0.62f,0.70f}, {0.71f,0.79f}, {0.80f,0.96f} };
  static const KeySpan row3[10] = { {0.04f,0.13f}, {0.14f,0.22f}, {0.23f,0.31f}, {0.32f,0.40f}, {0.41f,0.49f}, {0.50f,0.58f}, {0.59f,0.67f}, {0.68f,0.76f}, {0.77f,0.85f}, {0.86f,0.96f} };
  const KeySpan* rows[4] = { row0, row1, row2, row3 };
  const int counts[4] = { 6, 9, 9, 10 };

  for (int r = 0; r < 4; r++) {
    float v0 = 0.07f + r * 0.22f;
    float v1 = v0 + 0.17f;
    for (int c = 0; c < counts[r]; c++) {
      uint16_t fill = COL_WHITE;
      if ((r == 3 && c == 9) || (r == 2 && c == 0)) fill = COL_CLAUDE_TOP;
      if (tap == 0 && r == 1 && c == 2) fill = COL_CLAUDE;
      if (tap == 2 && r == 1 && c == 6) fill = COL_CLAUDE;
      drawQuad(
        bilerp(kbTop, rows[r][c].u0, v0),
        bilerp(kbTop, rows[r][c].u1, v0),
        bilerp(kbTop, rows[r][c].u1, v1),
        bilerp(kbTop, rows[r][c].u0, v1),
        fill, COL_INK
      );
    }
  }

  // Diagonal Desk Edge Line
  canvas.drawLine(0, (int)deskY(0),     164, (int)deskY(164),     COL_INK);
  canvas.drawLine(0, (int)deskY(0) + 1, 164, (int)deskY(164) + 1, COL_INK);

  // Blocky Orange Arms (chill = gentle tap, busy/turbo = energetic slam + sparks)
  bool showSparks = (activityLevel >= 45);
  if (tap == 0) {
    drawQuad({56, 94}, {72, 98}, {62, 134}, {46, 130}, COL_CLAUDE, COL_INK);
    if (showSparks) {
      canvas.drawLine(42, 132, 35, 136, COL_CLAUDE);
      canvas.drawLine(66, 138, 72, 142, COL_CLAUDE);
    }
  } else {
    drawQuad({58, 72}, {73, 76}, {69, 98}, {54, 94}, COL_CLAUDE, COL_INK);
  }

  if (tap == 2) {
    drawQuad({124, 114}, {140, 118}, {126, 156}, {110, 152}, COL_CLAUDE, COL_INK);
    if (showSparks) {
      canvas.drawLine(130, 158, 137, 162, COL_CLAUDE);
      canvas.drawLine(106, 154, 100, 158, COL_CLAUDE);
    }
  } else {
    drawQuad({124, 92}, {139, 96}, {135, 118}, {120, 114}, COL_CLAUDE, COL_INK);
  }

  static const char* syms[4] = { "</>", "{ }", ">>", "*" };
  canvas.setFont(&fonts::Font0);
  canvas.setTextDatum(TL_DATUM);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString(syms[(animFrame / 3) % 4], 10, 44 - (animFrame % 4));

  const char* vibeLabel = (activityLevel >= 80) ? "TURBO VIBE!!" :
                          (activityLevel >= 50) ? "VIBE CODING!" :
                          (activityLevel >= 25) ? "CODING..." : "CHILL MODE...";
  canvas.setTextColor((activityLevel >= 50) ? COL_CLAUDE : COL_INK_MUTED, COL_DESK);
  canvas.drawString(vibeLabel, 10, 224);

  canvas.clearClipRect();
}

// ============================================================================
// Header & Right Info Panel (3 Pages)
// ============================================================================
void drawHeader() {
  const char* titles[] = { "1:PC", "2:NET", "3:VN", "4:AGY" };
  int x = 8;
  for (int i = 0; i < 4; i++) {
    bool act = (i == currentPage);
    canvas.setFont(&fonts::Font2);
    int w = canvas.textWidth(titles[i]) + 10;
    uint16_t bg = act ? COL_CLAUDE : COL_PAPER;
    uint16_t fg = act ? COL_WHITE : COL_INK_MUTED;
    canvas.fillRoundRect(x, 4, w, 19, 4, bg);
    if (!act) canvas.drawRoundRect(x, 4, w, 19, 4, COL_PAPER_DIM);
    canvas.setTextColor(fg, bg);
    canvas.setTextDatum(MC_DATUM);
    canvas.drawString(titles[i], x + w / 2, 13);
    x += w + 5;
  }

  canvas.setFont(&fonts::Font0);
  canvas.setTextDatum(MR_DATUM);
  bool wifiOk = (WiFi.status() == WL_CONNECTED);
  canvas.setTextColor(wifiOk ? (bdata.online ? COL_OK : COL_CLAUDE) : COL_ACCENT, COL_PAPER);
  canvas.drawString(wifiOk ? (bdata.online ? "LIVE" : "WAIT") : "WIFI", 312, 14);

  canvas.drawFastHLine(8, 28, 304, COL_PAPER_DIM);
}

void drawProgressBar(int x, int y, int w, int h, float pct, uint16_t fillCol) {
  int p = constrain((int)(pct + 0.5f), 0, 100);
  canvas.fillRoundRect(x, y, w, h, 3, COL_PAPER_DIM);
  int fw = (w * p) / 100;
  if (fw > 0) canvas.fillRoundRect(x, y, max(4, fw), h, 3, fillCol);
}

void drawPagePC() {
  int rx = 168, rw = 144;
  canvas.fillRoundRect(rx, 35, rw, 196, 8, COL_PAPER);
  canvas.drawRoundRect(rx, 35, rw, 196, 8, COL_PAPER_DIM);

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.setTextDatum(TL_DATUM);
  canvas.drawString(bdata.online ? bdata.pcName : "OFFLINE", rx + 10, 42);

  char buf[32];
  snprintf(buf, sizeof(buf), "CPU %.0f%%", bdata.cpu);
  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor((bdata.cpu > 80) ? COL_ACCENT : COL_INK, COL_PAPER);
  canvas.drawString(buf, rx + 10, 66);
  drawProgressBar(rx + 10, 88, rw - 20, 10, bdata.cpu, COL_CLAUDE);

  snprintf(buf, sizeof(buf), "RAM %.0f%%", bdata.ramPct);
  canvas.setTextColor(COL_INK, COL_PAPER);
  canvas.drawString(buf, rx + 10, 110);
  drawProgressBar(rx + 10, 132, rw - 20, 10, bdata.ramPct, COL_INK);

  snprintf(buf, sizeof(buf), "DSK %.0f%%", bdata.diskPct);
  canvas.setTextColor((bdata.diskPct > 90) ? COL_ACCENT : COL_INK, COL_PAPER);
  canvas.drawString(buf, rx + 10, 154);
  drawProgressBar(rx + 10, 176, rw - 20, 10, bdata.diskPct, (bdata.diskPct > 90) ? COL_ACCENT : COL_OK);

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  snprintf(buf, sizeof(buf), "%.1f / %.1f GB RAM", bdata.ramUsed, bdata.ramTot);
  canvas.drawString(buf, rx + 10, 210);
}

void drawPageNet() {
  int rx = 168, rw = 144;
  canvas.fillRoundRect(rx, 35, rw, 196, 8, COL_PAPER);
  canvas.drawRoundRect(rx, 35, rw, 196, 8, COL_PAPER_DIM);

  char buf[32];
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_OK, COL_PAPER);
  canvas.setTextDatum(TL_DATUM);
  canvas.drawString("v DOWNLOAD", rx + 10, 42);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_INK, COL_PAPER);
  if (bdata.dlMbps < 1.0f) snprintf(buf, sizeof(buf), "%.0f KB/s", bdata.dlMbps * 125.0f);
  else                     snprintf(buf, sizeof(buf), "%.1f Mbps", bdata.dlMbps);
  canvas.drawString(buf, rx + 10, 64);

  float maxDl = 1.0f;
  for (int i = 0; i < 11; i++) if (dlHist[i] > maxDl) maxDl = dlHist[i];
  for (int i = 0; i < 11; i++) {
    int bh = constrain((int)(dlHist[i] / maxDl * 22.0f), 2, 22);
    canvas.fillRect(rx + 10 + i * 11, 114 - bh, 8, bh, COL_OK);
  }

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_CLAUDE, COL_PAPER);
  canvas.drawString("^ UPLOAD", rx + 10, 126);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_INK, COL_PAPER);
  if (bdata.ulMbps < 1.0f) snprintf(buf, sizeof(buf), "%.0f KB/s", bdata.ulMbps * 125.0f);
  else                     snprintf(buf, sizeof(buf), "%.1f Mbps", bdata.ulMbps);
  canvas.drawString(buf, rx + 10, 148);

  float maxUl = 0.5f;
  for (int i = 0; i < 11; i++) if (ulHist[i] > maxUl) maxUl = ulHist[i];
  for (int i = 0; i < 11; i++) {
    int bh = constrain((int)(ulHist[i] / maxUl * 22.0f), 2, 22);
    canvas.fillRect(rx + 10 + i * 11, 198 - bh, 8, bh, COL_CLAUDE);
  }

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString("Live Traffic", rx + 10, 212);
}

void drawPagePrices() {
  int rx = 168, rw = 144;
  canvas.fillRoundRect(rx, 35, rw, 196, 8, COL_PAPER);
  canvas.drawRoundRect(rx, 35, rw, 196, 8, COL_PAPER_DIM);

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_CLAUDE, COL_PAPER);
  canvas.setTextDatum(TL_DATUM);
  canvas.drawString("VANG (tr)", rx + 10, 42);

  canvas.setTextDatum(TR_DATUM);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString(bdata.priceTs, rx + rw - 10, 46);

  canvas.setTextDatum(TL_DATUM);
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_INK, COL_PAPER);
  canvas.drawString("SJC " + bdata.sjcBuy + "/" + bdata.sjcSell, rx + 10, 66);
  canvas.drawString("999 " + bdata.nhanBuy + "/" + bdata.nhanSell, rx + 10, 88);

  canvas.drawFastHLine(rx + 10, 114, rw - 20, COL_PAPER_DIM);

  canvas.setTextColor(COL_OK, COL_PAPER);
  canvas.drawString("XANG (d/lit)", rx + 10, 124);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_INK, COL_PAPER);
  canvas.drawString("95:" + bdata.ron95, rx + 10, 146);
  canvas.drawString("E5:" + bdata.e5,    rx + 10, 170);
  canvas.drawString("DO:" + bdata.diesel, rx + 10, 194);
}

String fmtTokens(long n) {
  char buf[16];
  if (n >= 1000000L) snprintf(buf, sizeof(buf), "%.2fM", n / 1000000.0f);
  else if (n >= 1000L) snprintf(buf, sizeof(buf), "%.1fK", n / 1000.0f);
  else snprintf(buf, sizeof(buf), "%ld", n);
  return String(buf);
}

void drawPageAntigravity() {
  int rx = 168, rw = 144;
  canvas.fillRoundRect(rx, 35, rw, 196, 8, COL_PAPER);
  canvas.drawRoundRect(rx, 35, rw, 196, 8, COL_PAPER_DIM);

  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(COL_CLAUDE, COL_PAPER);
  canvas.setTextDatum(TL_DATUM);
  canvas.drawString("ANTIGRAVITY", rx + 10, 42);

  canvas.setTextDatum(TR_DATUM);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(bdata.agyLive ? COL_OK : COL_INK_MUTED, COL_PAPER);
  canvas.drawString(bdata.agyLive ? "LIVE" : "IDLE", rx + rw - 10, 46);

  // INPUT TOKENS
  canvas.setTextDatum(TL_DATUM);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString("INPUT TOKENS", rx + 10, 64);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_INK, COL_PAPER);
  canvas.drawString(fmtTokens(bdata.agyIn), rx + 10, 76);

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString("CTX: " + fmtTokens(bdata.agyCtx), rx + 10, 100);

  canvas.drawFastHLine(rx + 10, 114, rw - 20, COL_PAPER_DIM);

  // OUTPUT TOKENS
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString("OUTPUT TOKENS", rx + 10, 122);

  canvas.setFont(&fonts::DejaVu18);
  canvas.setTextColor(COL_CLAUDE, COL_PAPER);
  canvas.drawString(fmtTokens(bdata.agyOut), rx + 10, 134);

  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(COL_INK_MUTED, COL_PAPER);
  canvas.drawString("LAST: +" + fmtTokens(bdata.agyLastOut), rx + 10, 158);

  // Output per-step sparkline
  int maxH = 100;
  for (int i = 0; i < 11; i++) if (bdata.agyHist[i] > maxH) maxH = bdata.agyHist[i];
  for (int i = 0; i < 11; i++) {
    int bh = constrain((int)((float)bdata.agyHist[i] / (float)maxH * 26.0f), 2, 26);
    canvas.fillRect(rx + 10 + i * 11, 214 - bh, 8, bh, (i == 10 && bdata.agyLive) ? COL_CLAUDE : COL_INK);
  }
}

void renderFrame() {
  canvas.fillSprite(COL_PAPER);
  drawClaudeVibeScene();
  drawHeader();
  if (currentPage == 0)      drawPagePC();
  else if (currentPage == 1) drawPageNet();
  else if (currentPage == 2) drawPagePrices();
  else                       drawPageAntigravity();
  canvas.pushSprite(0, 0);
}

// ============================================================================
// Setup & Main Loop
// ============================================================================
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN, INPUT_PULLUP);

  lcd.init();
  lcd.setRotation(3);
  if (PIN_BL >= 0) lcd.setBrightness(220);

  canvas.setColorDepth(4);
  canvas.createSprite(320, 240);
  canvas.setPaletteColor(COL_PAPER,       248, 246, 240);
  canvas.setPaletteColor(COL_PAPER_DIM,   228, 223, 213);
  canvas.setPaletteColor(COL_INK,         24,  24,  27);
  canvas.setPaletteColor(COL_INK_MUTED,   107, 104, 98);
  canvas.setPaletteColor(COL_DESK,        239, 236, 228);
  canvas.setPaletteColor(COL_CLAUDE,      235, 107, 44);
  canvas.setPaletteColor(COL_CLAUDE_TOP,  249, 140, 82);
  canvas.setPaletteColor(COL_CLAUDE_DARK, 189, 75,  22);
  canvas.setPaletteColor(COL_KB_DECK,     39,  39,  42);
  canvas.setPaletteColor(COL_KB_SIDE,     212, 208, 200);
  canvas.setPaletteColor(COL_WHITE,       255, 255, 255);
  canvas.setPaletteColor(COL_OK,          46,  96,  78);
  canvas.setPaletteColor(COL_ACCENT,      198, 62,  34);

  prefs.begin("deskbuddy", true);
  cfgSsid     = prefs.getString("ssid", "");
  cfgPass     = prefs.getString("pass", "");
  cfgBridgeIp = prefs.getString("ip", "");
  cfgPort     = prefs.getUShort("port", 8765);
  cfgCycleSec = prefs.getUShort("cycle", 10);
  prefs.end();
  Serial.printf("[CFG] ssid='%s' ip='%s' port=%d\n", cfgSsid.c_str(), cfgBridgeIp.c_str(), cfgPort);

  // Enter Onboarding Captive Portal if unconfigured or BOOT held at startup
  if (cfgSsid.length() == 0 || digitalRead(PIN_BTN) == LOW) {
    startOnboardingPortal();
    drawOnboardingScreen();
    return;
  }

  renderFrame();

  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  WiFi.begin(cfgSsid.c_str(), cfgPass.c_str());
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) {
    delay(250);
    animFrame++;
    renderFrame();
  }

  pollBridge(false);
  lastCycleMs = millis();
  renderFrame();
}

void loop() {
  if (portalMode) {
    dnsServer.processNextRequest();
    server.handleClient();
    delay(10);
    return;
  }

  unsigned long now = millis();

  // BOOT button: short press = next page, hold 3s = Wi-Fi Onboarding Portal
  bool btnDown = (digitalRead(PIN_BTN) == LOW);
  if (btnDown && !btnWasDown) {
    btnWasDown = true;
    btnDownMs = now;
  } else if (btnDown && btnWasDown && (now - btnDownMs >= 3000)) {
    startOnboardingPortal();
    drawOnboardingScreen();
    return;
  } else if (!btnDown && btnWasDown) {
    btnWasDown = false;
    if (now - btnDownMs > 40 && now - btnDownMs < 3000) {
      currentPage = (currentPage + 1) % NUM_PAGES;
      lastCycleMs = now;
      needsRedraw = true;
    }
  }

  // Auto-cycle pages
  if (cfgCycleSec > 0 && (now - lastCycleMs >= (unsigned long)cfgCycleSec * 1000UL)) {
    lastCycleMs = now;
    currentPage = (currentPage + 1) % NUM_PAGES;
    needsRedraw = true;
  }

  unsigned long pollInterval = bdata.online ? 1500UL : 5000UL;
  if (now - lastPollMs >= pollInterval) {
    lastPollMs = now;
    pollBridge(false);
    needsRedraw = true;
  }

  // Dynamic typing speed: chill (680ms) -> normal (300ms) -> fast (165ms) -> turbo (95ms)
  unsigned long animInterval = (activityLevel >= 80) ? 95 :
                               (activityLevel >= 50) ? 165 :
                               (activityLevel >= 25) ? 300 : 680;
  if (now - lastAnimMs >= animInterval) {
    lastAnimMs = now;
    animFrame++;
    needsRedraw = true;
  }

  if (needsRedraw) {
    needsRedraw = false;
    renderFrame();
  }

  delay(15);
}
