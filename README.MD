# WiFi Image Fetch

Downloads `current.bin` from your HTTPS webserver using HTTP Basic Auth and
displays it on the LilyGo T5 **2.66"** e-paper (152×296, `DEPG0266BN`).

The image is a raw 1-bit frame:

- Exactly **5624 bytes**
- 152 × 296 pixels, 1 bit per pixel
- 19 bytes per row, 296 rows
- MSB first; pixel 0 = top-left = bit 7 of byte 0
- `1` = black, `0` = white

The optional `current.png` preview is not used by the ESP32.

## Setup

Copy the example secrets file into `src/` and fill in your values:

```sh
cp src/secrets.h.example src/secrets.h
```

`secrets.h` is gitignored. Never commit real WiFi or HTTP Basic Auth credentials.

```cpp
static const struct
{
    const char *ssid;
    const char *password;
} WIFI_NETWORKS[] = {
    {"HOME_WIFI_SSID", "HOME_WIFI_PASSWORD"},
    {"WORK_WIFI_SSID", "WORK_WIFI_PASSWORD"},
};
#define WIFI_NETWORK_COUNT (sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]))

#define EINK_IMAGE_URL "https://www.your-domain.ch/eink/current.bin"
#define EINK_USER "YOUR_HTTP_BASIC_USER"
#define EINK_PASS "YOUR_HTTP_BASIC_PASSWORD"
```

Replace `your-domain.ch` and, if different, the `/eink/` subfolder.

### TLS certificate

Preferred: paste the root CA certificate for the Hostpoint HTTPS certificate
into `secrets.h` as `EINK_CA_CERT`.

For initial testing only, you can instead enable:

```cpp
#define EINK_ALLOW_INSECURE_TESTING 1
```

`WiFiClientSecure::setInsecure()` is used only in that mode. Do not enable both
options at once.

## Build / flash

The sketch lives in `src/` (PlatformIO's default source directory), and the
required libraries are in `lib/`. Build and upload as usual, e.g.:

```sh
pio run -t upload
```

## Fetch behavior

The sketch:

1. Scans for WiFi networks and connects to the first configured network found in range (falls back to trying all configured networks directly, which also covers hidden SSIDs).
2. Creates `WiFiClientSecure` and `HTTPClient`.
3. Calls `http.setAuthorization(EINK_USER, EINK_PASS)`.
4. Performs an HTTPS `GET`.
5. Accepts only HTTP 200.
6. Requires `Content-Length: 5624`.
7. Streams the body into `static uint8_t frameBuffer[5624]` and fails on a short read.
8. Prints the CRC32 (polynomial `0xEDB88320`) of the received bytes.
9. Calls `renderFrame(frameBuffer)` unchanged — no inversion.

Serial errors are explicit for 401, 404, wrong size, missing Content-Length,
connection timeout, and short reads.

## Panel wiring

The default uses the known TTGO T5 2.66 pin map:

```cpp
#define PANEL_WIRING PANEL_WIRING_TTGO_266  // CS=5, DC=19, RST=4, BUSY=34
```

If the display stays blank, change it to:

```cpp
#define PANEL_WIRING PANEL_WIRING_LILYGO_REPO  // CS=5, DC=17, RST=16, BUSY=4
```

## CRC32

After a successful fetch, Serial prints:

```text
[fetch] OK: 5624 bytes, CRC32: 0x1234ABCD
```

Compare this value with the CRC32 shown by your web tool.
