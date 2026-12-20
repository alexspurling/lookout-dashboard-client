# Lookout Dashboard Client

ESP32-S3 firmware for the Seeed Studio reTerminal E1001 7.5" ePaper display. 
It connects to Wi-Fi, downloads a rendered dashboard image from the [Lookout Dashboard Server](https://github.com/alexspurling/lookout-dashboard), 
displays it, and then goes into deep sleep. It has two modes: weather and
transport mode. Weather is the default mode which updates every hour. To enter
transport mode, the user presses the green button on the top of the device
where it will display information about nearby transport options refreshing
every minute for 10 minutes before reverting back to showing the weather.

I'm not yet sure about how long the battery lasts. I may update this README
when I can report more.

![Lookout Dashboard client showing local weather information on the reTerminal E1001](dashboard_photo.jpg)

## Requirements

- Seeed Studio reTerminal E1001 (800x480 UC8179 e-paper display)
- Arduino CLI with the `esp32:esp32` core installed
- Arduino libraries:
  - `WiFiManager`
  - `Adafruit GFX Library`
- A running Lookout dashboard server

## Configuration

Edit the constants at the top of `dashboardclient.ino`:

- `DASHBOARD_SERVER` — base URL of the dashboard server, e.g.
  `http://<server-host>:8010`
- `LOCATIONS` — list of location keys supported by the server
- Button pins are configured for the reTerminal E1001 (green/refresh on GPIO3,
  right on GPIO4, left on GPIO5)

Wi-Fi credentials are configured through the WiFiManager captive portal on
first boot. The portal SSID is `DashboardClient`; connect to it and open the
portal page to enter network details.

## Build and flash

The `flash.sh` script compiles only when the sketch sources are newer than the
existing build, uploads the firmware, and opens the serial monitor:

```bash
./flash.sh
```

Override defaults with environment variables if needed:

```bash
PORT=/dev/ttyUSB0 BAUD=115200 ./flash.sh
```

Manual compile/upload:

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3 --board-options CDCOnBoot=cdc
arduino-cli upload -p /dev/ttyUSB0 --fqbn esp32:esp32:XIAO_ESP32S3 --board-options CDCOnBoot=cdc
arduino-cli monitor -p /dev/ttyUSB0 --config baudrate=115200
```

The `CDCOnBoot=cdc` board option makes `Serial` use UART0 so logs appear on the
USB-UART bridge.

## Behaviour

- **Default view:** on first boot and during normal operation the display shows
  the weather dashboard and refreshes once an hour.
- **Transport view:** pressing the green button switches to the transport
  dashboard. It refreshes every minute for 10 minutes, then returns to the
  weather dashboard.
- **Changing location:** pressing the left or right button cycles to the
  previous or next configured location. The display immediately refreshes for
  the current view, and the chosen location is remembered across restarts.
- **Wi-Fi setup:** if no Wi-Fi network is configured, the display shows the
  captive portal instructions and the device hosts the `DashboardClient`
  network for setup.
