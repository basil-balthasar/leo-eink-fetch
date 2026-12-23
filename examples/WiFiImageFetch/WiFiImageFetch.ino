/**
 * @file      WiFiImageFetch.ino
 * @brief     Download /eink/current.bin over HTTPS + HTTP Basic Auth and show
 *            it on the LilyGo T5 2.66" e-paper (152x296, DEPG0266BN).
 *
 * The raw frame is handed to renderFrame() unchanged: 5624 bytes,
 * 19 bytes/row, MSB first, bit 1 = black.
 *
 * @license   MIT
 */

#include <SPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <GxEPD2_BW.h>

#include "secrets.h" // copy secrets.h.example -> secrets.h and fill it in

// ---------------------------------------------------------------------------
// secrets.h checks
// ---------------------------------------------------------------------------

// Backward compat: support legacy single-network secrets.h files.
#if !defined(WIFI_NETWORK_COUNT)
#if defined(WIFI_SSID) && defined(WIFI_PASSWORD)
static const struct
{
    const char *ssid;
    const char *password;
} WIFI_NETWORKS[] = {
    {WIFI_SSID, WIFI_PASSWORD},
};
#define WIFI_NETWORK_COUNT (sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]))
#else
#error "Define WIFI_NETWORKS in secrets.h (see secrets.h.example), or legacy WIFI_SSID/WIFI_PASSWORD"
#endif
#endif

#if !defined(EINK_IMAGE_URL) || !defined(EINK_USER) || !defined(EINK_PASS)
#error "Define EINK_IMAGE_URL, EINK_USER and EINK_PASS in secrets.h"
#endif

#if defined(EINK_CA_CERT) && defined(EINK_ALLOW_INSECURE_TESTING)
#error "Use either EINK_CA_CERT or EINK_ALLOW_INSECURE_TESTING, not both"
#endif

#if !defined(EINK_CA_CERT) && !defined(EINK_ALLOW_INSECURE_TESTING)
#error "Define EINK_CA_CERT (preferred) or EINK_ALLOW_INSECURE_TESTING 1 for initial testing"
#endif

// ---------------------------------------------------------------------------
// Hardware / display configuration
// ---------------------------------------------------------------------------

#define EPD_PWR_EN (12) // Display power control on some T5 boards
#define PANEL_NAME "DEPG0266BN"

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
// Image / fetch configuration
// ---------------------------------------------------------------------------

#define IMAGE_W (152)
#define IMAGE_H (296)
#define ROW_BYTES ((IMAGE_W + 7) / 8)     // 19 bytes per row
#define FRAME_BYTES (ROW_BYTES * IMAGE_H) // 5624 bytes

#define WIFI_TIMEOUT_MS 15000
#define FETCH_CONNECT_TIMEOUT_MS 10000
#define FETCH_READ_TIMEOUT_MS 5000
#define FETCH_STALL_TIMEOUT_MS 10000
#define FETCH_TOTAL_TIMEOUT_MS 30000

static uint8_t frameBuffer[FRAME_BYTES];

// ---------------------------------------------------------------------------
// Display helpers
// ---------------------------------------------------------------------------

static void drawCenteredText(const String &text, int y, uint8_t size)
{
    int16_t w = text.length() * 6 * size;
    display.setCursor((IMAGE_W - w) / 2, y);
    display.print(text);
}

static void beginRefresh(const char *what)
{
    Serial.printf("[EPD] %s: start\n", what);
}

static void endRefresh(const char *what, unsigned long started)
{
    Serial.printf("[EPD] %s: done in %lu ms\n", what, millis() - started);
}

void showStatusScreen(const String &title, const String &line1,
                      const String &line2, const String &line3)
{
    unsigned long t = millis();
    beginRefresh("status screen");
    display.setRotation(0);
    display.setTextColor(GxEPD_BLACK);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_WHITE);
        display.setTextSize(2);
        drawCenteredText(title, 10, 2);

        display.setTextSize(1);
        display.drawLine(6, 42, IMAGE_W - 6, 42, GxEPD_BLACK);

        int y = 52;
        if (line1.length())
        {
            display.setCursor(6, y);
            display.print(line1);
            y += 14;
        }
        if (line2.length())
        {
            display.setCursor(6, y);
            display.print(line2);
            y += 14;
        }
        if (line3.length())
        {
            display.setCursor(6, y);
            display.print(line3);
        }

        display.setCursor(6, IMAGE_H - 34);
        display.print("Panel: " PANEL_NAME);
        display.setCursor(6, IMAGE_H - 20);
        display.print("IP: ");
        display.print(WiFi.localIP().toString());
    } while (display.nextPage());
    endRefresh("status screen", t);
    display.powerOff();
}

void showStatusScreen(const String &title, const String &line1)
{
    showStatusScreen(title, line1, "", "");
}

void showStatusScreen(const String &title, const String &line1, const String &line2)
{
    showStatusScreen(title, line1, line2, "");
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

void renderFrame(const uint8_t *bits)
{
    unsigned long t = millis();
    beginRefresh("downloaded image");
    display.setRotation(0);
    display.setFullWindow();
    display.firstPage();
    do
    {
        display.fillScreen(GxEPD_WHITE);
        // Buffer is already in the panel's native format: no inversion.
        display.drawBitmap(0, 0, bits, IMAGE_W, IMAGE_H, GxEPD_BLACK);
    } while (display.nextPage());
    endRefresh("downloaded image", t);
}

// ---------------------------------------------------------------------------
// CRC32 (IEEE 802.3, reflected polynomial 0xEDB88320)
// ---------------------------------------------------------------------------

static uint32_t crc32Ieee(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; i++)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
        {
            uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

// ---------------------------------------------------------------------------
// WiFi / HTTPS fetch
// ---------------------------------------------------------------------------

static bool tryConnectToNetwork(const char *ssid, const char *password)
{
    WiFi.disconnect();
    delay(100);
    WiFi.begin(ssid, password);
    Serial.printf("[wifi] Trying '%s'", ssid);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT_MS)
    {
        delay(250);
        Serial.print('.');
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED)
    {
        Serial.printf("[wifi] Connected to '%s'. IP address: ", ssid);
        Serial.println(WiFi.localIP());
        return true;
    }

    Serial.printf("[wifi] Failed to connect to '%s'.\n", ssid);
    return false;
}

static bool isConfiguredNetworkVisible(const char *ssid, int foundCount)
{
    for (int i = 0; i < foundCount; i++)
    {
        if (WiFi.SSID(i) == ssid)
            return true;
    }
    return false;
}

bool connectWiFi(String &error)
{
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);

    const size_t networkCount = (size_t)WIFI_NETWORK_COUNT;
    Serial.printf("[wifi] %u configured network(s).\n", (unsigned)networkCount);

    // Scan first so we can pick a known network that is actually in range.
    // This is faster and more reliable than trying each network blindly.
    int foundCount = WiFi.scanNetworks(/*async=*/false, /*hidden=*/true);
    if (foundCount >= 0)
    {
        Serial.printf("[wifi] Scan found %d network(s).\n", foundCount);
        for (size_t i = 0; i < networkCount; i++)
        {
            if (!isConfiguredNetworkVisible(WIFI_NETWORKS[i].ssid, foundCount))
                continue;
            Serial.printf("[wifi] '%s' is in range.\n", WIFI_NETWORKS[i].ssid);
            if (tryConnectToNetwork(WIFI_NETWORKS[i].ssid, WIFI_NETWORKS[i].password))
            {
                WiFi.scanDelete();
                return true;
            }
        }

        // Try configured networks that were not visible (hidden SSIDs).
        for (size_t i = 0; i < networkCount; i++)
        {
            if (isConfiguredNetworkVisible(WIFI_NETWORKS[i].ssid, foundCount))
                continue;
            if (tryConnectToNetwork(WIFI_NETWORKS[i].ssid, WIFI_NETWORKS[i].password))
            {
                WiFi.scanDelete();
                return true;
            }
        }
        WiFi.scanDelete();
    }
    else
    {
        Serial.println("[wifi] Scan failed, falling back to direct attempts.");
        // Fallback: try all configured networks in order.
        for (size_t i = 0; i < networkCount; i++)
        {
            if (tryConnectToNetwork(WIFI_NETWORKS[i].ssid, WIFI_NETWORKS[i].password))
                return true;
        }
    }

    error = "WiFi connect failed";
    Serial.println("[wifi] No configured network could be reached.");
    return false;
}

void configureTls(WiFiClientSecure &client)
{
    client.setTimeout(FETCH_READ_TIMEOUT_MS);
#ifdef EINK_CA_CERT
    client.setCACert(EINK_CA_CERT);
    Serial.println("[tls] Using configured CA certificate.");
#else
    client.setInsecure();
    Serial.println("[tls] WARNING: certificate validation disabled (initial testing only).");
#endif
}

bool fetchCurrentImage(uint8_t *out, size_t outSize, String &error)
{
    if (outSize != FRAME_BYTES)
    {
        error = "Local buffer size mismatch";
        Serial.printf("[fetch] ERROR: expected local buffer %u bytes, got %u\n",
                      (unsigned)FRAME_BYTES, (unsigned)outSize);
        return false;
    }

    WiFiClientSecure client;
    configureTls(client);

    HTTPClient http;
    http.setConnectTimeout(FETCH_CONNECT_TIMEOUT_MS);
    http.setTimeout(FETCH_READ_TIMEOUT_MS);
    http.begin(client, EINK_IMAGE_URL);
    http.setUserAgent("LilyGo-T5-EPaper-ImageFetch/1.0");
    http.addHeader("Accept", "application/octet-stream");
    http.addHeader("Cache-Control", "no-cache");
    http.setAuthorization(EINK_USER, EINK_PASS);

    Serial.print("[fetch] GET ");
    Serial.println(EINK_IMAGE_URL);

    int status = http.GET();
    if (status != 200)
    {
        if (status == 401)
        {
            error = "HTTP 401: check Basic Auth user/pass";
            Serial.println("[fetch] ERROR: 401 Unauthorized - check EINK_USER/EINK_PASS in secrets.h");
        }
        else if (status == 404)
        {
            error = "HTTP 404: check image URL";
            Serial.println("[fetch] ERROR: 404 Not Found - check EINK_IMAGE_URL in secrets.h");
        }
        else if (status < 0)
        {
            String detail = http.errorToString(status);
            error = "GET failed: " + detail;
            Serial.printf("[fetch] ERROR: request failed (%d): %s\n", status, detail.c_str());
        }
        else
        {
            error = "HTTP " + String(status);
            Serial.printf("[fetch] ERROR: unexpected HTTP status %d\n", status);
        }
        http.end();
        return false;
    }

    int contentLength = http.getSize();
    if (contentLength != (int)FRAME_BYTES)
    {
        if (contentLength < 0)
        {
            error = "Missing Content-Length";
            Serial.println("[fetch] ERROR: server did not send a Content-Length header.");
        }
        else
        {
            error = "Wrong size: " + String(contentLength) + " bytes";
            Serial.printf("[fetch] ERROR: Content-Length is %d bytes, expected %d\n",
                          contentLength, (int)FRAME_BYTES);
        }
        http.end();
        return false;
    }

    WiFiClient *stream = http.getStreamPtr();
    if (stream == nullptr)
    {
        error = "No response stream";
        Serial.println("[fetch] ERROR: HTTPClient returned no stream.");
        http.end();
        return false;
    }
    stream->setTimeout(FETCH_READ_TIMEOUT_MS);

    size_t total = 0;
    unsigned long started = millis();
    unsigned long lastProgress = started;

    while (total < outSize)
    {
        if (millis() - started > FETCH_TOTAL_TIMEOUT_MS)
        {
            error = "Timeout while reading body";
            break;
        }

        size_t got = stream->readBytes(out + total, outSize - total);
        if (got > 0)
        {
            total += got;
            lastProgress = millis();
            continue;
        }

        if (!stream->connected())
        {
            error = "Connection closed early";
            break;
        }

        if (millis() - lastProgress > FETCH_STALL_TIMEOUT_MS)
        {
            error = "Timeout while reading body";
            break;
        }

        delay(10);
    }

    http.end();

    if (total != outSize)
    {
        if (error.length() == 0)
            error = "Short read: " + String(total) + " bytes";
        Serial.printf("[fetch] ERROR: short read, got %u of %u bytes. %s\n",
                      (unsigned)total, (unsigned)outSize, error.c_str());
        return false;
    }

    uint32_t crc = crc32Ieee(out, outSize);
    Serial.printf("[fetch] OK: %u bytes, CRC32: 0x%08X\n", (unsigned)total, crc);
    return true;
}

// ---------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------

void setup()
{
    Serial.begin(115200);
    Serial.println();

    pinMode(EPD_PWR_EN, OUTPUT);
    digitalWrite(EPD_PWR_EN, HIGH);

    Serial.printf("Panel: %s, %dx%d, wiring: %s\n",
                  PANEL_NAME, IMAGE_W, IMAGE_H, PANEL_WIRING_NAME);

    // MISO is unused. Keep it disconnected so GPIO19 can be DC on T5 2.66.
    SPI.begin(/*SCK=*/18, /*MISO=*/-1, /*MOSI=*/23, /*SS=*/5);
    display.init(115200, true, 2, false);
    display.setRotation(0);
    display.setTextColor(GxEPD_BLACK);

    String error;
    if (!connectWiFi(error))
    {
        showStatusScreen("WiFi failed", error, "Check secrets.h");
        return;
    }

    showStatusScreen("Fetching", "HTTPS GET current.bin", "Basic Auth", WiFi.localIP().toString());

    if (!fetchCurrentImage(frameBuffer, sizeof(frameBuffer), error))
    {
        Serial.printf("[fetch] FAILED: %s\n", error.c_str());
        showStatusScreen("Fetch failed", error, "See Serial Monitor");
        return;
    }

    // Hand the received buffer to the display code unchanged.
    renderFrame(frameBuffer);
}

void loop()
{
    // One fetch per boot. Add scheduling/deep sleep here if desired.
    delay(1000);
}
