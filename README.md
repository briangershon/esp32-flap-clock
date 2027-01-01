# M5Stack CoreS3 Split-Flap Clock

<img src="split-flap-clock.jpg" alt="Split-flap clock showing 7:44 PM and THU DEC 31" width="400">

The CoreS3 SE shows the time on four large split flaps, with the date on smaller flaps below. The clock uses the 12-hour format. When the time changes, the flaps fold over and click as they land. Digits turn forward like the real mechanism, so 12:59 to 1:00 spins through several numbers.

Hold the display for about a second to run a station-board show: every flap turns to blank, then spins through its whole reel to the last character, such as 9 or Z. The flaps then turn to blank again and start spinning, and each one stops when it reaches its part of the current time and date. The show also runs at the top of every hour and when the time first appears after a restart or sleep, except during quiet hours. Those shows skip the first spin through the whole reel. Muting silences it but does not stop it.

Tap the display to mute or unmute all sounds. The change happens when you lift your finger. The setting is remembered after a restart, and the footer shows **Muted**.

## Quiet hours

From 10 PM to 7 AM, the display dims, all sounds stop and the hourly show does not run. Holding the display still runs the show, silently. To change the hours or turn them off, edit `quietStartHour` and `quietEndHour` in `src/main.cpp`. Setting them to 24 and 0 turns quiet hours off.

## Messages

While the clock is awake and connected to Wi-Fi, on USB or battery power, other devices on your home network can show a message on the small flaps:

```sh
curl -4 -d text=LAUNDRY -d seconds=20 http://flapclock.local/message
```

A message can have up to 10 characters: letters A-Z, digits, spaces and hyphens. It shows for 60 seconds unless `seconds` sets another time, up to 3600. A new message replaces the current one. To remove a message early:

```sh
curl -4 -X DELETE http://flapclock.local/message
```

The `-4` option avoids a five-second wait on macOS while `curl` looks for an IPv6 address, which the clock does not have.

There is no password, so anyone on your network can send messages.

To send messages from Home Assistant, add this to `configuration.yaml`, then call `rest_command.flap_message` with `text` and, optionally, `seconds`. If Home Assistant cannot find `flapclock.local`, use the clock's IP address, which it prints to the serial port when it connects.

```yaml
rest_command:
  flap_message:
    url: http://flapclock.local/message
    method: post
    content_type: application/x-www-form-urlencoded
    payload: "text={{ text | urlencode }}&seconds={{ seconds | default(60) }}"
```

## Weather

For 10 seconds of every minute, the small flaps show the local conditions and the temperature in Fahrenheit, such as `RAIN 54F`. To turn this on, create `src/weather_config.local.h` with your location, which Git ignores:

```cpp
#pragma once

constexpr double weatherLatitude = 40.7128;
constexpr double weatherLongitude = -74.0060;
```

On USB power, the clock gets the weather from [Open-Meteo](https://open-meteo.com/) about once an hour, which sends it this location. The request is encrypted, but the clock does not check the server's certificate. Weather older than three hours is not shown.

## Setting the time

The clock gets the time over Wi-Fi and saves it to its built-in real-time clock. It does this at first start and then about once a day. Wi-Fi stays on while the clock is awake so that it can receive messages. After a restart or sleep, the saved time appears without waiting for Wi-Fi. Until the time has been set, the flaps stay blank and the footer shows the reason.

## Battery power

On battery power, the display dims to half its normal brightness and the footer shows the battery percentage, updated every five seconds. Normal brightness returns with USB power. Wi-Fi stays on for messages, which uses more battery. A CoreS3 SE without a battery shows **No battery**.

After 10 continuous minutes on battery, the clock plays a short descending chime, unless muted, and enters deep sleep. Messages cannot arrive during deep sleep. Tap the screen or press Reset to wake it. The touch that wakes the clock does not change the mute setting or start the show.

## Home Wi-Fi configuration

Create `src/wifi_config.local.h` with the name and password of your home network. The CoreS3 SE connects over 2.4 GHz.

```cpp
#pragma once

constexpr char wifiSsid[] = "Your Wi-Fi name";
constexpr char wifiPassword[] = "Your Wi-Fi password";
```

Git ignores this file. Keep the configured firmware image private because it contains the credentials. A build without the file shows **Wi-Fi not configured** and blank flaps unless the clock was set earlier.

## Time zone

The clock uses US Pacific time and adjusts for daylight saving automatically. To change it, edit `timeZone` in `src/time_sync.cpp`. The value is a POSIX time zone string, such as `EST5EDT,M3.2.0,M11.1.0` for US Eastern time.

## Build

Start Docker on your Mac and run this from the project directory.

```sh
make build
```

PlatformIO and the compiler run inside Docker. The first build downloads the toolchain and libraries. Later builds reuse the Docker cache and PlatformIO packages. The flash image is written to `dist/cores3-hello-world.bin`.

## Upload

Install [uv](https://docs.astral.sh/uv/getting-started/installation/) on macOS if needed. Connect the CoreS3 with a USB-C data cable and run:

```sh
make upload
```

The command runs Espressif's `esptool` locally on macOS. It flashes the merged image starting at `0x0`, replacing the current firmware and potentially overwriting settings within the image's address range.

If the port is missing or the automatic reset fails, hold the side Reset button until the green LED lights. Release the button and rerun `make upload`.

When multiple USB modem ports are present, use the port reported by macOS for the CoreS3:

```sh
ls /dev/cu.usbmodem*
make upload PORT=/dev/cu.usbmodem1234
```

If the board stays in download mode, briefly press Reset after the upload completes.
