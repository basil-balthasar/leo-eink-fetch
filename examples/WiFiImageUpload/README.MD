# WiFi Image Upload

Upload an image to the LilyGo T5 **2.66"** e-paper (152×296, `DEPG0266BN`) over
WiFi and show it on the screen. No extra libraries are needed: the web page
converts any browser-supported image (PNG, JPG, GIF, ...) to the panel's 1-bit
format **in the browser** and posts only 5624 bytes to the ESP32. This keeps RAM
usage low (the board has no PSRAM).

## What you get

- `GET /` — upload page with file picker, live preview, fit mode, threshold and invert controls.
- `POST /upload` — accepts a raw 1-bit frame (5624 bytes), a 152×296 PBM (`P4`) or a 152×296 grayscale PGM (`P5`).
- `GET /black` — fills the display black (useful to check that the panel responds).
- `GET /clear` — clears the display to white.
- `GET /test` — draws a test pattern.
- `GET /status` — small JSON status response (IP, mode, panel, wiring, upload count, free heap, uptime).

The IP address is printed to the Serial Monitor **and** drawn on the e-paper at
boot.

## Configuration

At the top of `WiFiImageUpload.ino` set:

```cpp
const char *WIFI_SSID     = "YOUR_WIFI_SSID";
const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
```

If the credentials are left unset, or the connection fails within 15 seconds,
the board starts an access point instead:

- SSID: `LilyGo-T5-Upload`
- Password: `12345678`
- Address: `http://192.168.4.1/`

### Panel wiring

The 2.66" T5 uses a different control-pin map than the 2.13" examples in this
repository. The sketch defaults to the known 2.66" wiring:

```cpp
#define PANEL_WIRING PANEL_WIRING_TTGO_266  // CS=5, DC=19, RST=4, BUSY=34
```

If the boot screen, `/black`, `/clear` and `/test` all do nothing, change it to
the alternate LilyGo pin map and reflash:

```cpp
#define PANEL_WIRING PANEL_WIRING_LILYGO_REPO  // CS=5, DC=17, RST=16, BUSY=4
```

The active wiring is printed to Serial at startup and returned by `/status`.

## Build / flash

### PlatformIO

In `platformio.ini`, comment out the current `src_dir` and enable this one:

```ini
[platformio]
; src_dir = examples/Factory
src_dir = examples/WiFiImageUpload
```

Then build and upload as usual.

### Arduino IDE

Copy the folders in `lib/` into your Arduino `libraries` folder, open
`WiFiImageUpload.ino` and use the board settings from the main `README.MD`
(ESP32 Dev Module, 4MB flash, Huge APP partition scheme, PSRAM disabled).
Remove the SD card before uploading if one is inserted (GPIO2 conflict).

## Usage

1. Power the board and note the IP address on the display or in Serial Monitor.
2. Open `http://<ip>/` on a device on the same network.
3. Try **Black screen**, **Clear screen** and **Test pattern** to confirm the panel responds.
4. Choose an image, adjust *Fit*, *Black/white threshold* and *Invert* while
   watching the preview, then click **Show on E-Paper**.
5. A full e-paper refresh takes a few seconds; the web page reports success
   when the refresh is finished.

## Command line upload

The included helper converts any Pillow-readable image to the exact raw frame
format the sketch expects:

```sh
python3 -m pip install pillow
python3 tools/image_to_raw.py photo.jpg -o frame.bin --fit contain --threshold 140
curl --data-binary @frame.bin http://<ip>/upload
```

Use `--invert` if you want white-on-black. `--fit` accepts `contain`, `cover`
and `stretch`.

With ImageMagick you can also produce a PBM directly:

```sh
magick photo.jpg -resize 152x296! -colorspace Gray -threshold 50% -compress none frame.pbm
curl --data-binary @frame.pbm http://<ip>/upload
```

Or upload grayscale PGM and let the ESP32 do the thresholding:

```sh
magick photo.jpg -resize 152x296! -colorspace Gray -depth 8 frame.pgm
curl --data-binary @frame.pgm 'http://<ip>/upload?threshold=140&invert=0'
```

## Raw frame format

- 152 × 296 pixels, 1 bit per pixel.
- 19 bytes per row (152 pixels padded to 152 bits), 296 rows = 5624 bytes.
- Bit order is MSB first; `1` = black, `0` = white.
- Pixel 0 is the top-left corner.

This matches `display.drawBitmap(0, 0, frame, 152, 296, GxEPD_BLACK)` from
GxEPD2/Adafruit_GFX.
