#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <LovyanGFX.hpp>

// --- Настройка дисплея CYD (2432S028R / 2-USB) ---
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel_instance;
  lgfx::Bus_SPI _bus_instance;
  lgfx::Light_PWM _light_instance;
public:
  LGFX(void) {
    {
      auto cfg = _bus_instance.config();
      cfg.spi_host = HSPI_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 40000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = 14;
      cfg.pin_mosi = 13;
      cfg.pin_miso = 12;
      cfg.pin_dc = 2;
      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }
    {
      auto cfg = _panel_instance.config();
      cfg.pin_cs = 15;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      cfg.invert = false; // Если цвета инвертированы, поменяй на true
      cfg.rgb_order = false;
      _panel_instance.config(cfg);
    }
    {
      auto cfg = _light_instance.config();
      cfg.pin_bl = 21;
      cfg.freq = 44100;
      cfg.pwm_channel = 7;
      _light_instance.config(cfg);
      _panel_instance.setLight(&_light_instance);
    }
    setPanel(&_panel_instance);
  }
};

LGFX tft;

// --- Настройка тачскрина CYD ---
#define XPT2046_IRQ 36
#define XPT2046_MOSI 32
#define XPT2046_MISO 39
#define XPT2046_CLK 25
#define XPT2046_CS 33

SPIClass touchSPI = SPIClass(VSPI);
XPT2046_Touchscreen ts(XPT2046_CS, XPT2046_IRQ);

// --- Сеть и сервер ---
const char* ssid = "CYD-Chess";
DNSServer dnsServer;
WebServer server(80);

// --- Игровая логика ---
char board[8][8];
bool whiteTurn = true;
bool wifiMode = false;
int selR = -1, selC = -1;
String statusMsg = "White turn";

void resetBoard() {
  const char* init[8] = {
    "rnbqkbnr",
    "pppppppp",
    "........",
    "........",
    "........",
    "........",
    "PPPPPPPP",
    "RNBQKBNR"
  };
  for (int r = 0; r < 8; r++)
    for (int c = 0; c < 8; c++)
      board[r][c] = init[r][c];
  whiteTurn = true;
  selR = -1; selC = -1;
  statusMsg = "White turn";
}

bool isWhite(char p) { return p >= 'A' && p <= 'Z'; }
bool isBlack(char p) { return p >= 'a' && p <= 'z'; }

bool isValidMove(int r1, int c1, int r2, int c2) {
  if (r1 < 0 || r1 > 7 || c1 < 0 || c1 > 7 || r2 < 0 || r2 > 7 || c2 < 0 || c2 > 7) return false;
  if (r1 == r2 && c1 == c2) return false;
  char p = board[r1][c1];
  char target = board[r2][c2];
  if (p == '.') return false;
  if (whiteTurn && !isWhite(p)) return false;
  if (!whiteTurn && !isBlack(p)) return false;
  if (target != '.' && (isWhite(p) == isWhite(target))) return false;

  int dr = r2 - r1, dc = c2 - c1;
  int adr = abs(dr), adc = abs(dc);
  char type = toupper(p);

  if (type == 'P') {
    int dir = isWhite(p) ? -1 : 1;
    int startRow = isWhite(p) ? 6 : 1;
    if (dc == 0 && target == '.') {
      if (dr == dir) return true;
      if (r1 == startRow && dr == 2 * dir && board[r1 + dir][c1] == '.') return true;
    }
    if (adc == 1 && dr == dir && target != '.') return true;
    return false;
  }
  if (type == 'N') return (adr == 2 && adc == 1) || (adr == 1 && adc == 2);
  if (type == 'K') return adr <= 1 && adc <= 1;

  if (type == 'R' || type == 'B' || type == 'Q') {
    if (type == 'R' && dr != 0 && dc != 0) return false;
    if (type == 'B' && adr != adc) return false;
    if (type == 'Q' && (dr != 0 && dc != 0 && adr != adc)) return false;
    int stepR = (dr == 0) ? 0 : (dr > 0 ? 1 : -1);
    int stepC = (dc == 0) ? 0 : (dc > 0 ? 1 : -1);
    int cr = r1 + stepR, cc = c1 + stepC;
    while (cr != r2 || cc != c2) {
      if (board[cr][cc] != '.') return false;
      cr += stepR; cc += stepC;
    }
    return true;
  }
  return false;
}

void drawBoard();

bool makeMove(int r1, int c1, int r2, int c2) {
  if (!isValidMove(r1, c1, r2, c2)) return false;
  char captured = board[r2][c2];
  board[r2][c2] = board[r1][c1];
  board[r1][c1] = '.';
  if (board[r2][c2] == 'P' && r2 == 0) board[r2][c2] = 'Q';
  if (board[r2][c2] == 'p' && r2 == 7) board[r2][c2] = 'q';

  if (captured == 'k') statusMsg = "WHITE WINS!";
  else if (captured == 'K') statusMsg = "BLACK WINS!";
  else {
    whiteTurn = !whiteTurn;
    statusMsg = whiteTurn ? "White turn" : "Black turn";
  }
  selR = -1; selC = -1;
  drawBoard();
  return true;
}
// --- Отрисовка на экране CYD (240x320 портретный режим) ---
void drawBoard() {
  int sq = 30;
  for (int r = 0; r < 8; r++) {
    for (int c = 0; c < 8; c++) {
      uint16_t color = ((r + c) % 2 == 0) ? 0xF7BE : 0x738E;
      if (r == selR && c == selC) color = 0xFFE0;
      tft.fillRect(c * sq, r * sq, sq, sq, color);

      char p = board[r][c];
      if (p != '.') {
        tft.setTextSize(2);
        tft.setTextDatum(MC_DATUM);
        if (isWhite(p)) {
          tft.fillCircle(c * sq + 15, r * sq + 15, 11, TFT_DARKGREY);
          tft.setTextColor(TFT_WHITE);
        } else {
          tft.fillCircle(c * sq + 15, r * sq + 15, 11, TFT_BLACK);
          tft.setTextColor(TFT_CYAN);
        }
        char buf[2] = { (char)toupper(p), 0 };
        tft.drawString(buf, c * sq + 15, r * sq + 15);
      }
    }
  }
  tft.fillRect(0, 240, 240, 80, TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.setTextSize(2);
  tft.setTextColor(TFT_GREEN);
  tft.drawString(statusMsg, 8, 246);

  if (wifiMode) {
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY);
    tft.drawString("WiFi: CYD-Chess | 192.168.4.1", 8, 270);
  }
  tft.fillRoundRect(160, 285, 72, 28, 4, TFT_RED);
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(1);
  tft.setTextColor(TFT_WHITE);
  tft.drawString("RESET", 196, 299);
}

void drawMenu() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(2);
  tft.setTextColor(TFT_YELLOW);
  tft.drawString("CYD CHESS", 120, 40);

  tft.fillRoundRect(20, 90, 200, 60, 8, TFT_BLUE);
  tft.setTextColor(TFT_WHITE);
  tft.drawString("1. Local (2P)", 120, 120);

  tft.fillRoundRect(20, 175, 200, 60, 8, TFT_DARKGREEN);
  tft.drawString("2. Wi-Fi Phone", 120, 205);
}

// --- Веб-страница для смартфона ---
const char HTML_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>CYD Chess</title>
<style>
body{background:#181818;color:#fff;font-family:sans-serif;text-align:center;margin:0;padding:10px}
#b{display:grid;grid-template-columns:repeat(8,11.5vw);max-width:400px;margin:10px auto;border:2px solid #555}
.c{width:11.5vw;height:11.5vw;max-width:50px;max-height:50px;display:flex;align-items:center;justify-content:center;font-size:7vw;cursor:pointer;user-select:none}
@media(min-width:440px){.c{font-size:32px}}
.w{background:#eee;color:#111}.bl{background:#668;color:#111}.sel{background:#ff0!important}
button{padding:10px 20px;font-size:16px;margin-top:10px;background:#c33;color:#fff;border:none;border-radius:6px}
</style></head><body>
<h3 id="st">Loading...</h3><div id="b"></div>
<button onclick="fetch('/reset').then(upd)">Reset Game</button>
<script>
const map={'P':'♙','R':'♖','N':'♘','B':'♗','Q':'♕','K':'♔','p':'♟','r':'♜','n':'♞','b':'♝','q':'♛','k':'♚','.':''};
let s=null;
function upd(){
 fetch('/state').then(r=>r.json()).then(d=>{
  document.getElementById('st').innerText=d.st;
  let h='';
  for(let r=0;r<8;r++)for(let c=0;c<8;c++){
   let p=d.b[r][c],cls=((r+c)%2==0?'w':'bl')+(s&&s[0]==r&&s[1]==c?' sel':'');
   h+=`<div class="c ${cls}" onclick="clk(${r},${c})">${map[p]}</div>`;
  }
  document.getElementById('b').innerHTML=h;
 });
}
function clk(r,c){
 if(!s){s=[r,c];upd();}
 else{fetch(`/move?r1=${s[0]}&c1=${s[1]}&r2=${r}&c2=${c}`).then(()=>{s=null;upd();});}
}
setInterval(upd,1500);upd();
</script></body></html>
)rawliteral";

void setupWiFi() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid);
  dnsServer.start(53, "*", WiFi.softAPIP());

  server.on("/", []() { server.send_P(200, "text/html", HTML_PAGE); });
  server.onNotFound([]() { server.send_P(200, "text/html", HTML_PAGE); });
  server.on("/state", []() {
    String json = "{\"st\":\"" + statusMsg + "\",\"b\":[";
    for (int r = 0; r < 8; r++) {
      json += "\"";
      for (int c = 0; c < 8; c++) json += board[r][c];
      json += (r < 7) ? "\"," : "\"";
    }
    json += "]}";
    server.send(200, "application/json", json);
  });
  server.on("/move", []() {
    if (server.hasArg("r1")) {
      makeMove(server.arg("r1").toInt(), server.arg("c1").toInt(),
               server.arg("r2").toInt(), server.arg("c2").toInt());
    }
    server.send(200, "text/plain", "OK");
  });
  server.on("/reset", []() {
    resetBoard();
    drawBoard();
    server.send(200, "text/plain", "OK");
  });
  server.begin();
}

bool inMenu = true;

void setup() {
  tft.init();
  tft.setRotation(0);
  touchSPI.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
  ts.begin(touchSPI);
  ts.setRotation(0);

  resetBoard();
  drawMenu();
}

void loop() {
  if (wifiMode) {
    dnsServer.processNextRequest();
    server.handleClient();
  }

  if (ts.tirqTouched() && ts.touched()) {
    TS_Point p = ts.getPoint();
    int x = map(p.x, 200, 3800, 0, 240);
    int y = map(p.y, 240, 3800, 0, 320);
    x = constrain(x, 0, 239);
    y = constrain(y, 0, 319);

    if (inMenu) {
      if (y >= 90 && y <= 150) {
        wifiMode = false; inMenu = false; drawBoard();
      } else if (y >= 175 && y <= 235) {
        wifiMode = true; inMenu = false; setupWiFi(); drawBoard();
      }
      delay(300);
      return;
    }

    if (x >= 160 && y >= 285) {
      resetBoard();
      drawBoard();
      delay(300);
      return;
    }

    if (y < 240) {
      int r = y / 30;
      int c = x / 30;
      if (selR == -1) {
        char piece = board[r][c];
        if (piece != '.' && ((whiteTurn && isWhite(piece)) || (!whiteTurn && isBlack(piece)))) {
          selR = r; selC = c;
          drawBoard();
        }
      } else {
        if (selR == r && selC == c) {
          selR = -1; selC = -1; drawBoard();
        } else if (!makeMove(selR, selC, r, c)) {
          char piece = board[r][c];
          if (piece != '.' && ((whiteTurn && isWhite(piece)) || (!whiteTurn && isBlack(piece)))) {
            selR = r; selC = c; drawBoard();
          }
        }
      }
      delay(250);
    }
  }
}
