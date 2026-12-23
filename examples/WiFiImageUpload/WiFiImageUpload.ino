/**
 * @file      WiFiImageUpload.ino
 * @brief     LilyGo T5 2.66" e-paper image uploader over WiFi.
 *
 * Open the IP address printed on the display / Serial Monitor in a browser,
 * pick any image (PNG, JPG, GIF, ...) and it is converted to the panel's
 * 1-bit format in the browser and sent to the ESP32 as 5624 raw bytes.
 *
 * The browser-side conversion keeps the ESP32 side tiny: no image decoder
 * library and no PSRAM are required.
 *
 * @license   MIT
 */

#include <SPI.h>
#include <WiFi.h>
#include <GxEPD2_BW.h>

// ---------------------------------------------------------------------------
// Hardware / display configuration
// ---------------------------------------------------------------------------

#define EPD_PWR_EN (12) // Display power control on some T5 boards
#define PANEL_NAME "DEPG0266BN"

// The 2.66" T5 uses a different pin map than the 2.13" LilyGo repo examples.
// Default is the known TTGO T5 2.66 wiring. If the panel stays blank, change
// PANEL_WIRING to PANEL_WIRING_LILYGO_REPO and reflash.
#define PANEL_WIRING_TTGO_266 1
#define PANEL_WIRING_LILYGO_REPO 2
#ifndef PANEL_WIRING
#define PANEL_WIRING PANEL_WIRING_TTGO_266
#endif

#if PANEL_WIRING == PANEL_WIRING_TTGO_266
static const char PANEL_WIRING_NAME[] PROGMEM = "TTGO T5 2.66 (CS=5 DC=19 RST=4 BUSY=34)";
GxEPD2_BW<GxEPD2_266_BN, GxEPD2_266_BN::HEIGHT> display(
    GxEPD2_266_BN(/*CS=*/5, /*DC=*/19, /*RST=*/4, /*BUSY=*/34));
#elif PANEL_WIRING == PANEL_WIRING_LILYGO_REPO
static const char PANEL_WIRING_NAME[] PROGMEM = "LilyGo repo pins (CS=5 DC=17 RST=16 BUSY=4)";
GxEPD2_BW<GxEPD2_266_BN, GxEPD2_266_BN::HEIGHT> display(
    GxEPD2_266_BN(/*CS=*/5, /*DC=*/17, /*RST=*/16, /*BUSY=*/4));
#else
#error "PANEL_WIRING must be PANEL_WIRING_TTGO_266 or PANEL_WIRING_LILYGO_REPO"
#endif

// ---------------------------------------------------------------------------
// Image / server configuration
// ---------------------------------------------------------------------------

#define IMAGE_W (152)
#define IMAGE_H (296)
#define ROW_BYTES ((IMAGE_W + 7) / 8)     // 19 bytes per row
#define FRAME_BYTES (ROW_BYTES * IMAGE_H) // 5624 bytes
#define MAX_BODY (50000)                  // room for a 152x296 PGM
#define HTTP_PORT (80)

// Fill in your WiFi credentials. If they are left unset (or the connection
// fails), the board starts its own access point instead.
const char *WIFI_SSID = "FRITZ!Box 4040 BU";
const char *WIFI_PASSWORD = "00748951917669104150";
const char *AP_SSID = "LilyGo-T5-Upload";
const char *AP_PASSWORD = "12345678"; // must be >= 8 chars

const uint32_t WIFI_TIMEOUT_MS = 15000;

// ---------------------------------------------------------------------------
// Web page (served from flash)
// ---------------------------------------------------------------------------

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>LilyGo T5 - Image Upload</title>
<style>
  :root { color-scheme: light dark; }
  * { box-sizing: border-box; }
  body {
    margin: 0; padding: 24px 16px 40px;
    font: 15px/1.5 system-ui, -apple-system, "Segoe UI", Roboto, sans-serif;
    background: #f4f5f7; color: #1d2127;
  }
  @media (prefers-color-scheme: dark) {
    body { background: #16191d; color: #e8eaed; }
    .card { background: #20242a !important; border-color: #323840 !important; }
    input[type=range] { accent-color: #4a90e2; }
  }
  main { max-width: 760px; margin: 0 auto; }
  h1 { font-size: 22px; margin: 0 0 4px; }
  .meta { margin: 0 0 18px; opacity: .7; font-size: 13px; }
  .card {
    background: #fff; border: 1px solid #e2e5e9; border-radius: 12px;
    padding: 18px; margin-bottom: 16px;
  }
  .row { display: flex; gap: 20px; flex-wrap: wrap; align-items: flex-start; }
  .controls { flex: 1 1 300px; min-width: 260px; }
  .preview-box { flex: 0 0 auto; text-align: center; }
  canvas {
    width: 244px; max-width: 70vw; height: auto;
    border: 1px solid #b9bec6; background: #fff;
    image-rendering: pixelated;
  }
  label { display: block; font-weight: 600; margin: 14px 0 5px; }
  input[type=file], select { width: 100%; padding: 9px; border-radius: 7px; border: 1px solid #b9bec6; background: transparent; }
  input[type=range] { width: 100%; }
  .check { display: flex; align-items: center; gap: 8px; font-weight: 400; margin-top: 10px; }
  .check input { width: auto; }
  .value { float: right; font-weight: 400; opacity: .7; }
  button {
    font: inherit; font-weight: 600; padding: 10px 14px; border: 0;
    border-radius: 7px; background: #1d2127; color: #fff; cursor: pointer;
  }
  @media (prefers-color-scheme: dark) { button { background: #4a90e2; color: #fff; } }
  button:hover { opacity: .85; }
  button:disabled { opacity: .4; cursor: not-allowed; }
  .actions { display: flex; gap: 8px; flex-wrap: wrap; margin-top: 18px; }
  .secondary { background: transparent; color: inherit; border: 1px solid #9aa1aa; }
  .status { margin-top: 14px; min-height: 22px; font-weight: 600; }
  .status.error { color: #c0392b; }
  .hint { font-size: 12px; opacity: .65; margin-top: 6px; }
  code { background: rgba(128,128,128,.16); padding: 1px 5px; border-radius: 4px; }
</style>
</head>
<body>
<main>
  <h1>LilyGo T5 - E-Paper Image Upload</h1>
  <p class="meta">Panel: %PANEL% &middot; 152 &times; 296 px &middot; Device: <b>%IP%</b></p>

  <div class="card">
    <div class="row">
      <div class="controls">
        <label for="file">1. Choose an image</label>
        <input id="file" type="file" accept="image/*">

        <label for="fit">Fit to screen <span class="value" id="fitValue"></span></label>
        <select id="fit">
          <option value="contain" selected>Fit (keep aspect ratio)</option>
          <option value="cover">Fill (crop to screen)</option>
          <option value="stretch">Stretch (fill, distort)</option>
        </select>

        <label for="threshold">Black/white threshold <span class="value" id="thresholdValue">128</span></label>
        <input id="threshold" type="range" min="1" max="254" value="128">

        <div class="check"><input id="invert" type="checkbox"><label for="invert" style="margin:0">Invert colours</label></div>

        <div class="actions">
          <button id="send" disabled>Show on E-Paper</button>
          <button id="black" class="secondary">Black screen</button>
          <button id="clear" class="secondary">Clear screen</button>
          <button id="test" class="secondary">Test pattern</button>
        </div>
        <div class="status" id="status">Waiting for an image...</div>
        <div class="hint">Images are converted to 1-bit in your browser. Raw 1-bit <code>.bin</code> and PBM/PGM files can also be posted to <code>/upload</code>.</div>
      </div>

      <div class="preview-box">
        <label>Preview</label><br>
        <canvas id="preview" width="152" height="296"></canvas>
      </div>
    </div>
  </div>
</main>

<script>
(function () {
  const W = 152, H = 296, ROW_BYTES = 19;
  const fileInput = document.getElementById('file');
  const fitSelect = document.getElementById('fit');
  const thresholdInput = document.getElementById('threshold');
  const thresholdValue = document.getElementById('thresholdValue');
  const invertInput = document.getElementById('invert');
  const sendBtn = document.getElementById('send');
  const statusEl = document.getElementById('status');
  const preview = document.getElementById('preview');
  const pctx = preview.getContext('2d');

  const work = document.createElement('canvas');
  work.width = W; work.height = H;
  const ctx = work.getContext('2d', { willReadFrequently: true });

  let currentImage = null;
  let currentName = '';

  function setStatus(text, isError) {
    statusEl.textContent = text;
    statusEl.className = isError ? 'status error' : 'status';
  }

  async function loadImage(file) {
    if ('createImageBitmap' in window) {
      try { return await createImageBitmap(file); } catch (e) { /* fallback below */ }
    }
    return await new Promise(function (resolve, reject) {
      const img = new Image();
      img.onload = function () { resolve(img); URL.revokeObjectURL(img.src); };
      img.onerror = function () { reject(new Error('Unsupported image format')); };
      img.src = URL.createObjectURL(file);
    });
  }

  function drawFitted(img) {
    const iw = img.width || img.naturalWidth;
    const ih = img.height || img.naturalHeight;
    ctx.fillStyle = '#fff';
    ctx.fillRect(0, 0, W, H);
    if (fitSelect.value === 'stretch') {
      ctx.drawImage(img, 0, 0, W, H);
      return;
    }
    const scale = fitSelect.value === 'cover'
      ? Math.max(W / iw, H / ih)
      : Math.min(W / iw, H / ih);
    const dw = iw * scale, dh = ih * scale;
    ctx.drawImage(img, (W - dw) / 2, (H - dh) / 2, dw, dh);
  }

  // Threshold, pack bits MSB-first and draw a black/white preview.
  function convert() {
    const data = ctx.getImageData(0, 0, W, H).data;
    const threshold = Number(thresholdInput.value);
    const invert = invertInput.checked;
    const bits = new Uint8Array(ROW_BYTES * H);
    const previewImage = pctx.createImageData(W, H);

    for (let y = 0; y < H; y++) {
      for (let x = 0; x < W; x++) {
        const src = (y * W + x) * 4;
        const lum = 0.299 * data[src] + 0.587 * data[src + 1] + 0.114 * data[src + 2];
        let black = lum < threshold;
        if (invert) black = !black;
        if (black) bits[y * ROW_BYTES + (x >> 3)] |= 0x80 >> (x & 7);

        const dst = (y * W + x) * 4;
        const v = black ? 0 : 255;
        previewImage.data[dst] = v;
        previewImage.data[dst + 1] = v;
        previewImage.data[dst + 2] = v;
        previewImage.data[dst + 3] = 255;
      }
    }
    pctx.putImageData(previewImage, 0, 0);
    return bits;
  }

  function refreshPreview() {
    if (!currentImage) return;
    drawFitted(currentImage);
    convert();
  }

  fileInput.addEventListener('change', async function (e) {
    const file = e.target.files[0];
    if (!file) return;
    setStatus('Decoding ' + file.name + '...');
    try {
      currentImage = await loadImage(file);
      currentName = file.name;
      refreshPreview();
      sendBtn.disabled = false;
      setStatus('Preview ready. Click "Show on E-Paper".');
    } catch (err) {
      setStatus('Could not open image: ' + err.message, true);
    }
  });

  fitSelect.addEventListener('change', function () { refreshPreview(); });
  thresholdInput.addEventListener('input', function () {
    thresholdValue.textContent = thresholdInput.value;
    refreshPreview();
  });
  invertInput.addEventListener('change', function () { refreshPreview(); });

  async function simpleGet(path, label) {
    setStatus(label + '...');
    try {
      const r = await fetch(path);
      const text = await r.text();
      if (!r.ok) throw new Error(text);
      setStatus(label + ' done.');
    } catch (err) {
      setStatus(label + ' failed: ' + err.message, true);
    }
  }

  document.getElementById('black').addEventListener('click', function () {
    simpleGet('/black', 'Black screen');
  });
  document.getElementById('clear').addEventListener('click', function () {
    simpleGet('/clear', 'Clear');
  });
  document.getElementById('test').addEventListener('click', function () {
    simpleGet('/test', 'Test pattern');
  });

  sendBtn.addEventListener('click', async function () {
    if (!currentImage) return;
    const bits = convert();
    sendBtn.disabled = true;
    setStatus('Uploading ' + bits.length + ' bytes...');
    try {
      const r = await fetch('/upload', {
        method: 'POST',
        headers: { 'Content-Type': 'application/octet-stream' },
        body: bits
      });
      const text = await r.text();
      if (!r.ok) throw new Error(text);
      setStatus('Displayed ' + (currentName || 'image') + ' on the e-paper.');
    } catch (err) {
      setStatus('Upload failed: ' + err.message, true);
    } finally {
      sendBtn.disabled = false;
    }
  });
})();
</script>
</body>
</html>
)rawliteral";

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

WiFiServer server(HTTP_PORT);
static uint8_t bodyBuffer[MAX_BODY];
static uint8_t frameBuffer[FRAME_BYTES];
uint32_t uploadCount = 0;
unsigned long lastReconnect = 0;

// ---------------------------------------------------------------------------
// Display helpers
// ---------------------------------------------------------------------------

static void drawCenteredText(const String &text, int y, uint8_t size)
{
    int16_t w = text.length() * 6 * size;
    display.setCursor((IMAGE_W - w) / 2, y);
    display.print(text);
}

String currentIP()
{
    if (WiFi.getMode() == WIFI_AP)
        return WiFi.softAPIP().toString();
    return WiFi.localIP().toString();
}

static void beginRefresh(const char *what);
static void endRefresh(const char *what, unsigned long started);

void showBootScreen()
{
    unsigned long t = millis();
    beginRefresh("boot screen");
    String ip = currentIP();
    String mode = (WiFi.getMode() == WIFI_AP) ? "AP" : "STA";
    String ssid = (WiFi.getMode() == WIFI_AP) ? String(AP_SSID) : String(WIFI_SSID);
    if (ssid.length() > 16)
        ssid = ssid.substring(0, 15) + "~";

    display.setRotation(0);
    display.setTextColor(GxEPD_BLACK);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_WHITE);

        display.setTextSize(2);
        drawCenteredText("E-Paper", 8, 2);
        drawCenteredText("Upload", 28, 2);

        display.setTextSize(1);
        display.drawLine(6, 46, IMAGE_W - 6, 46, GxEPD_BLACK);
        display.setCursor(6, 54);
        display.print("IP: " + ip);
        display.setCursor(6, 68);
        display.print("Mode: " + mode);
        display.setCursor(6, 82);
        display.print("SSID: " + ssid);
        display.setCursor(6, 100);
        display.print("Open this address:");
        drawCenteredText(ip, 112, 1);
        display.setCursor(6, 128);
        display.print("Choose an image,");
        display.setCursor(6, 140);
        display.print("then press Upload.");
        display.drawLine(6, 152, IMAGE_W - 6, 152, GxEPD_BLACK);
        display.setCursor(6, 162);
        display.print("Panel: " PANEL_NAME);
        display.setCursor(6, 176);
        display.print("Size: 152 x 296 px");
        drawCenteredText("Ready", IMAGE_H - 20, 1);
    } while (display.nextPage());
    endRefresh("boot screen", t);
    display.powerOff();
}

// Log each full refresh so a silent/no-op refresh is easy to spot.
static void beginRefresh(const char *what)
{
    Serial.printf("[EPD] %s: start\n", what);
}

static void endRefresh(const char *what, unsigned long started)
{
    Serial.printf("[EPD] %s: done in %lu ms\n", what, millis() - started);
}

void clearDisplay()
{
    unsigned long t = millis();
    beginRefresh("clear");
    display.setRotation(0);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_WHITE);
    } while (display.nextPage());
    endRefresh("clear", t);
}

void fillBlack()
{
    unsigned long t = millis();
    beginRefresh("black");
    display.setRotation(0);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_BLACK);
    } while (display.nextPage());
    endRefresh("black", t);
}

void showTestPattern()
{
    unsigned long t = millis();
    beginRefresh("test pattern");
    display.setRotation(0);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_WHITE);
        for (int y = 0; y < IMAGE_H; y += 16)
        {
            display.fillRect(0, y, IMAGE_W, 8, GxEPD_BLACK);
        }
        display.drawRect(0, 0, IMAGE_W, IMAGE_H, GxEPD_BLACK);
    } while (display.nextPage());
    endRefresh("test pattern", t);
}

void renderFrame(const uint8_t *bits, bool invert)
{
    unsigned long t = millis();
    beginRefresh("image");
    display.setRotation(0);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_WHITE);
        if (invert)
        {
            display.drawInvertedBitmap(0, 0, bits, IMAGE_W, IMAGE_H, GxEPD_BLACK);
        }
        else
        {
            display.drawBitmap(0, 0, bits, IMAGE_W, IMAGE_H, GxEPD_BLACK);
        }
    } while (display.nextPage());
    endRefresh("image", t);
}

// ---------------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------------

void connectWiFi()
{
    if (String(WIFI_SSID) != "YOUR_WIFI_SSID" && WIFI_SSID[0] != '\0')
    {
        WiFi.mode(WIFI_STA);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        Serial.printf("Connecting to WiFi '%s'", WIFI_SSID);
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT_MS)
        {
            delay(250);
            Serial.print('.');
        }
        Serial.println();
        if (WiFi.status() == WL_CONNECTED)
        {
            Serial.print("Connected. IP address: ");
            Serial.println(WiFi.localIP());
            return;
        }
        Serial.println("Connection failed - starting access point.");
    }

    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASSWORD);
    Serial.print("Access point '");
    Serial.print(AP_SSID);
    Serial.print("' started. IP address: ");
    Serial.println(WiFi.softAPIP());
}

// ---------------------------------------------------------------------------
// Tiny HTTP server
// ---------------------------------------------------------------------------

void sendResponse(WiFiClient &client, int code, const char *reason,
                  const char *type, const String &body)
{
    client.print(F("HTTP/1.1 "));
    client.print(code);
    client.print(' ');
    client.println(reason);
    client.print(F("Content-Type: "));
    client.println(type);
    client.print(F("Content-Length: "));
    client.println(body.length());
    client.println(F("Connection: close"));
    client.println(F("Cache-Control: no-store"));
    client.println();
    client.print(body);
}

void sendResponse(WiFiClient &client, int code, const char *reason,
                  const char *type, const char *body)
{
    client.print(F("HTTP/1.1 "));
    client.print(code);
    client.print(' ');
    client.println(reason);
    client.print(F("Content-Type: "));
    client.println(type);
    client.print(F("Content-Length: "));
    client.println(strlen(body));
    client.println(F("Connection: close"));
    client.println(F("Cache-Control: no-store"));
    client.println();
    client.print(body);
}

void sendPage(WiFiClient &client)
{
    String html(INDEX_HTML);
    html.replace("%IP%", currentIP());
    html.replace("%PANEL%", PANEL_NAME);
    sendResponse(client, 200, "OK", "text/html; charset=utf-8", html);
}

void sendStatus(WiFiClient &client)
{
    String json = F("{\"ip\":\"");
    json += currentIP();
    json += F("\",\"mode\":\"");
    json += (WiFi.getMode() == WIFI_AP) ? "ap" : "sta";
    json += F("\",\"panel\":\"");
    json += PANEL_NAME;
    json += F("\",\"width\":");
    json += IMAGE_W;
    json += F(",\"height\":");
    json += IMAGE_H;
    json += F(",\"wiring\":\"");
    json += PANEL_WIRING_NAME;
    json += F("\",\"uploads\":");
    json += uploadCount;
    json += F(",\"freeHeap\":");
    json += ESP.getFreeHeap();
    json += F(",\"uptimeSec\":");
    json += millis() / 1000;
    json += "}";
    sendResponse(client, 200, "OK", "application/json", json);
}

static bool isWs(uint8_t c)
{
    return c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

// Parse the next decimal integer from a Netpbm header, skipping whitespace
// and comments. pos is advanced past the number.
bool readHeaderInt(const uint8_t *buf, size_t len, size_t &pos, int &value)
{
    while (pos < len)
    {
        if (buf[pos] == '#')
        {
            while (pos < len && buf[pos] != '\n')
                pos++;
        }
        else if (isWs(buf[pos]))
        {
            pos++;
        }
        else
        {
            break;
        }
    }
    if (pos >= len || buf[pos] < '0' || buf[pos] > '9')
        return false;
    value = 0;
    while (pos < len && buf[pos] >= '0' && buf[pos] <= '9')
    {
        value = value * 10 + (buf[pos] - '0');
        pos++;
    }
    return true;
}

int queryInt(const String &query, const char *key, int defaultValue)
{
    String prefix = String(key) + "=";
    int i = query.indexOf(prefix);
    if (i < 0)
        return defaultValue;
    i += prefix.length();
    int start = i;
    while (i < query.length() && query[i] >= '0' && query[i] <= '9')
        i++;
    if (i == start)
        return defaultValue;
    return query.substring(start, i).toInt();
}

void handleUpload(WiFiClient &client, size_t contentLength, const String &query)
{
    if (contentLength == 0)
    {
        sendResponse(client, 400, "Bad Request", "text/plain", "No image data received.");
        return;
    }
    if (contentLength > MAX_BODY)
    {
        sendResponse(client, 413, "Payload Too Large", "text/plain", "Image data is too large.");
        return;
    }

    size_t got = client.readBytes(bodyBuffer, contentLength);
    if (got != contentLength)
    {
        sendResponse(client, 400, "Bad Request", "text/plain", "Incomplete image data.");
        return;
    }

    const uint8_t *pixels = nullptr;
    bool invert = query.indexOf("invert=1") >= 0;
    bool isP4 = (got >= 2 && bodyBuffer[0] == 'P' && bodyBuffer[1] == '4');
    bool isP5 = (got >= 2 && bodyBuffer[0] == 'P' && bodyBuffer[1] == '5');

    if (isP4 || isP5)
    {
        // Netpbm: P4 = 1-bit PBM, P5 = 8-bit grayscale PGM.
        // A raw frame can legitimately start with the bytes "P4"/"P5", so
        // only treat the body as Netpbm if the header really parses.
        size_t pos = 2;
        int w = 0, h = 0, maxval = 255;
        if (readHeaderInt(bodyBuffer, got, pos, w) &&
            readHeaderInt(bodyBuffer, got, pos, h) &&
            (!isP5 || readHeaderInt(bodyBuffer, got, pos, maxval)) &&
            w == IMAGE_W && h == IMAGE_H)
        {

            if (pos < got && isWs(bodyBuffer[pos]))
                pos++; // one whitespace after header

            if (isP4 && got - pos >= FRAME_BYTES)
            {
                pixels = bodyBuffer + pos;
            }
            else if (isP5 && maxval == 255 && got - pos >= (size_t)(IMAGE_W * IMAGE_H))
            {
                int threshold = queryInt(query, "threshold", 128);
                memset(frameBuffer, 0, sizeof(frameBuffer));
                for (int y = 0; y < IMAGE_H; y++)
                {
                    for (int x = 0; x < IMAGE_W; x++)
                    {
                        uint8_t lum = bodyBuffer[pos + y * IMAGE_W + x];
                        if (lum < threshold)
                        {
                            frameBuffer[y * ROW_BYTES + (x >> 3)] |= 0x80 >> (x & 7);
                        }
                    }
                }
                pixels = frameBuffer;
            }
        }
    }

    if (pixels == nullptr)
    {
        // Raw 1-bit frame: 5624 bytes, 19 bytes/row, MSB first, 1 = black.
        if (contentLength != FRAME_BYTES)
        {
            sendResponse(client, 400, "Bad Request", "text/plain",
                         "Expected 5624 raw bytes, a 152x296 PBM (P4) or PGM (P5).");
            return;
        }
        pixels = bodyBuffer;
    }

    renderFrame(pixels, invert);
    uploadCount++;
    String reply = F("Displayed image #");
    reply += uploadCount;
    reply += " (";
    reply += FRAME_BYTES;
    reply += " bytes).";
    sendResponse(client, 200, "OK", "text/plain", reply);
    Serial.printf("Displayed uploaded image #%u\n", uploadCount);
}

void handleClient(WiFiClient &client)
{
    client.setTimeout(10000);

    String requestLine = client.readStringUntil('\n');
    requestLine.trim();
    if (requestLine.length() == 0)
        return;

    int sp1 = requestLine.indexOf(' ');
    int sp2 = requestLine.indexOf(' ', sp1 + 1);
    if (sp1 < 0 || sp2 < 0)
    {
        sendResponse(client, 400, "Bad Request", "text/plain", "Malformed request.");
        return;
    }

    String method = requestLine.substring(0, sp1);
    String target = requestLine.substring(sp1 + 1, sp2);
    int q = target.indexOf('?');
    String path = (q >= 0) ? target.substring(0, q) : target;
    String query = (q >= 0) ? target.substring(q + 1) : "";

    size_t contentLength = 0;
    while (true)
    {
        String line = client.readStringUntil('\n');
        line.trim();
        if (line.length() == 0)
            break;
        if (line.startsWith("Content-Length:") || line.startsWith("content-length:"))
        {
            contentLength = strtoul(line.c_str() + 15, nullptr, 10);
        }
    }

    if (method == "GET")
    {
        if (path == "/" || path == "/index.html")
        {
            sendPage(client);
        }
        else if (path == "/status")
        {
            sendStatus(client);
        }
        else if (path == "/black")
        {
            fillBlack();
            sendResponse(client, 200, "OK", "text/plain", "Display filled black.");
        }
        else if (path == "/clear")
        {
            clearDisplay();
            sendResponse(client, 200, "OK", "text/plain", "Display cleared.");
        }
        else if (path == "/test")
        {
            showTestPattern();
            sendResponse(client, 200, "OK", "text/plain", "Test pattern drawn.");
        }
        else
        {
            sendResponse(client, 404, "Not Found", "text/plain", "Unknown path.");
        }
    }
    else if (method == "POST" && path == "/upload")
    {
        handleUpload(client, contentLength, query);
    }
    else
    {
        sendResponse(client, 405, "Method Not Allowed", "text/plain", "Unsupported request.");
    }
}

// ---------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------

void setup()
{
    Serial.begin(115200);
    Serial.println();

    // Power on the EPD (only boards that expose this control pin)
    pinMode(EPD_PWR_EN, OUTPUT);
    digitalWrite(EPD_PWR_EN, HIGH);

    Serial.printf("Panel: %s, %dx%d, wiring: %s\n",
                  PANEL_NAME, IMAGE_W, IMAGE_H, PANEL_WIRING_NAME);

    // MISO is not used by the e-paper. Leave it disconnected so it cannot
    // conflict with DC on GPIO19 on the TTGO T5 2.66 wiring.
    SPI.begin(/*SCK=*/18, /*MISO=*/-1, /*MOSI=*/23, /*SS=*/5);
    display.init(115200, true, 2, false);
    display.setRotation(0);
    display.setTextColor(GxEPD_BLACK);

    connectWiFi();
    showBootScreen();

    server.begin();
    Serial.print("Web server ready: http://");
    Serial.println(currentIP());
}

void loop()
{
    // Best-effort reconnect if the STA connection drops.
    if (WiFi.getMode() == WIFI_STA && WiFi.status() != WL_CONNECTED &&
        millis() - lastReconnect > 30000)
    {
        lastReconnect = millis();
        WiFi.reconnect();
    }

    WiFiClient client = server.available();
    if (client)
    {
        handleClient(client);
        client.stop();
    }
}
