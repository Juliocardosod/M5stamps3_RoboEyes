# RoboEyes — Julio Cardoso's fork

This is my fork of [RoboEyes by FluxGarage](https://github.com/FluxGarage/RoboEyes), an Arduino library for drawing and animating eyes on Adafruit GFX compatible displays. I have kept the original library and organized this repository around my adaptation: it contains one example, for the **M5StampS3 with the ST7789 display from the original M5Cardputer**.

The firmware combines RoboEyes animations with Wi-Fi and BLE activity, NTP time, weather from Open-Meteo, and the M5StampS3's built-in RGB LED.

[Repository: Juliocardosod/RoboEyes](https://github.com/Juliocardosod/RoboEyes)

## M5Cardputer adaptation

The example is in [`examples/ESP32S3_Cardputer_RoboEyes`](examples/ESP32S3_Cardputer_RoboEyes/).

- Renders the eyes to a 240 × 135 RGB framebuffer and transfers complete frames to the ST7789 display.
- Uses the original Cardputer v1.0 FPC/FLaT connection to the M5StampS3.
- Chooses expressions based on local time, weather, nearby Wi-Fi networks, and BLE devices.
- Shows the time, temperature, rain probability, Wi-Fi/BLE counts, and current mood along the bottom of the display.
- Uses the StampS3's RGB LED to indicate Wi-Fi connection and mood.
- Keeps animating and changing expressions without internet access; NTP and weather need Wi-Fi.

The [example README](examples/ESP32S3_Cardputer_RoboEyes/README.md) has the reference pinout and setup instructions.

| Display signal | StampS3 GPIO |
| --- | ---: |
| SCLK | 36 |
| MOSI | 35 |
| CS | 37 |
| DC | 34 |
| RST | 33 |
| Backlight | 38 |
| RGB LED | 21 |

## Build the example

Install [PlatformIO](https://platformio.org/install), clone this repository, and run the following commands from the clone's root directory. You can also open `examples/ESP32S3_Cardputer_RoboEyes` in VS Code with the PlatformIO extension.

1. Enter the example directory and create the local network configuration:

   ```sh
   cd examples/ESP32S3_Cardputer_RoboEyes
   cp src/secrets.h.example src/secrets.h
   ```

2. Edit `src/secrets.h` and fill in the `WIFI_NETWORKS` array. This file is ignored by Git so credentials are not committed. The default location is São Paulo, Brazil; you can also change the latitude, longitude, and UTC offset in this file.
3. Build, upload to the board, and open the serial monitor:

   ```sh
   pio run
   pio run --target upload
   pio device monitor
   ```

The PlatformIO environment and dependencies are declared in `platformio.ini`. The sketch uses HTTPS to fetch data from Open-Meteo, but currently does not validate the server's TLS certificate.

## RoboEyes demo

The video below demonstrates the original RoboEyes project. This repository describes the M5StampS3 and Cardputer adaptation.

[![RoboEyes library demo](https://img.youtube.com/vi/ibSaDEkfUOI/0.jpg)](https://www.youtube.com/watch?v=ibSaDEkfUOI)

## Credits and license

The original RoboEyes library was created by Dennis Hoelscher / FluxGarage. This fork retains the original credits and license file. See [LICENSE.txt](LICENSE.txt), which contains the **GNU General Public License v3.0 (GPL-3.0)**.

Because the inherited library code is licensed under GPL-3.0, this repository does not identify that code as MIT licensed. The Cardputer example is distributed as part of this project under the license in `LICENSE.txt`. Third-party libraries used to build the example retain their own licenses.
