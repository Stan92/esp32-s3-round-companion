🇫🇷 [Français](README.md) · 🇬🇧 **English**

# Rond: a desk companion on a round screen

A small connected desk clock on an **ESP32-S3** board with a round touchscreen: six watch faces, weather, internet radio, three alarms, and a game you play by tilting the board. You control it by touch or from a phone, with no app to install.

<p align="center"><img src="images/carte.jpg" width="420" alt="The board running the Chronographe watch face"></p>

The board in about a minute (the screens were captured on the board; the music was composed for the video):

<div align="center">

https://github.com/user-attachments/assets/876078c0-c841-4408-9e44-c7a42589e5c9

</div>

The firmware is written in C++ with ESP-IDF and LVGL. The code comments and the on-screen texts are in French.

<table>
<tr>
<td align="center"><img src="images/cadran-aurore.png" width="200" alt="Aurore watch face"><br>Aurore</td>
<td align="center"><img src="images/cadran-orbites.png" width="200" alt="Orbites watch face"><br>Orbites</td>
<td align="center"><img src="images/cadran-atelier.png" width="200" alt="Atelier watch face"><br>Atelier</td>
</tr>
<tr>
<td align="center"><img src="images/cadran-chronographe.png" width="200" alt="Chronographe watch face"><br>Chronographe</td>
<td align="center"><img src="images/cadran-lune.png" width="200" alt="Lune watch face"><br>Lune</td>
<td align="center"><img src="images/cadran-lume.png" width="200" alt="Lume watch face"><br>Lume</td>
</tr>
</table>

## What it does

| Menu | What happens |
|---|---|
| Montre (watch) | Six faces; swipe to move from one to the next. The chosen face is remembered. A bell shows that an alarm is set |
| Météo (weather) | Current conditions in an animated scene (sun, clouds, rain, snow, storm, fog, day or night), plus the next two days |
| Réveil (alarm) | Three alarms, set by turning your finger around the edge of the screen. When one goes off, a sun rises while the sound gently gets louder: the radio, or the opening of Debussy's *Clair de lune* |
| Radio | Up to twelve stations and two looks (Anneau and Onde néon) whose bars follow the sound |
| Réglages (settings) | Web page, brightness, screen sleep, Wi-Fi |
| Jeu (game) | A five-level marble maze: tilt the board to roll the marble to the center |

<table>
<tr>
<td align="center"><img src="images/menu.png" width="200" alt="The menu"><br>The menu</td>
<td align="center"><img src="images/meteo.png" width="200" alt="Weather"><br>Weather</td>
<td align="center"><img src="images/jeu.png" width="200" alt="The marble maze"><br>The marble maze</td>
</tr>
<tr>
<td align="center"><img src="images/radio-anneau.png" width="200" alt="Radio, Anneau look"><br>Radio, Anneau</td>
<td align="center"><img src="images/radio-onde.png" width="200" alt="Radio, Onde néon look"><br>Radio, Onde néon</td>
<td align="center"><img src="images/reveil.png" width="200" alt="An alarm"><br>An alarm</td>
</tr>
<tr>
<td align="center"><img src="images/reveil-couronne.png" width="200" alt="Turn to set the time"><br>Turn to set the time</td>
<td align="center"><img src="images/reveil-aube.png" width="200" alt="The alarm going off"><br>The alarm going off</td>
<td align="center"><img src="images/wifi-qr.png" width="200" alt="First start"><br>First start</td>
</tr>
</table>

These screens were captured on the board, with a time and weather chosen for the occasion.

### Gestures

- **Swipe left or right**: next watch face, menu entry, alarm, setting or radio look.
- **Double tap**: open the menu from a watch face, or go back to it from another screen.
- **Tap the large medallion in the menu**: open that entry.
- **Hold the BOOT button for three seconds**: forget the Wi-Fi network.
- **On battery, hold the PWR button**: until "Démarrage" shows up to turn the board on, two seconds to turn it off. The battery level is the first screen of Settings. Alarms do not ring while it is off. With the USB cable plugged in, turning it off works too: the screen goes black, the battery keeps charging, and pressing PWR turns the board back on. Plugging the cable into a board that is off turns it on. To flash a program, the board must be on: its serial port disappears while it is off.

### Screen sleep

The screen turns off after five minutes without activity (adjustable from 1 to 30 minutes, or never). It wakes up when you touch it, pick up the board, or when an alarm goes off. The radio and the alarms keep running in the meantime.

## From a phone

The board serves a web page to any device on the same network. Réglages → Page web shows a QR code that opens it. The board also answers to its name, `http://rond-xxxx.local/`, which you can change.

<table>
<tr>
<td align="center"><img src="images/page-telecommande.png" width="240" alt="Remote control"><br>Remote control</td>
<td align="center"><img src="images/page-wifi.png" width="240" alt="Choosing the Wi-Fi network on first start"><br>Choosing the Wi-Fi network on first start</td>
</tr>
</table>

- **Remote control**: choose what the board shows, the station, the volume and the radio look.
- **Alarms**: time to the minute, days and sound.
- **Stations**: search for stations by name or genre, add them, reorder them.
- **Settings**: brightness, sleep delay, board name, network, restart.

The page has no password: any device on the network can control the board.

## Hardware

**Waveshare ESP32-S3-Touch-LCD-1.85** ([Amazon France](https://www.amazon.fr/dp/B0DK9FZ72X)).

| | |
|---|---|
| Processor | ESP32-S3R8, two LX7 cores at 240 MHz, 2.4 GHz Wi-Fi, Bluetooth LE |
| Memory | 16 MB flash, 8 MB PSRAM |
| Screen | round, 1.85 inches (4.7 cm), 360 × 360 pixels, ST77916 |
| Touch | CST816 |
| Sound | PCM5101 converter, speaker on the SPK connector |
| Motion | QMI8658, used by the game and to wake the screen |
| Clock | PCF85063, which keeps the time |
| Not used | microphone, microSD slot, Bluetooth |

<p align="center"><img src="images/carte-waveshare.jpg" width="420" alt="The Waveshare board: dimensions, connectors and buttons"><br>Dimensions in millimeters, connectors and buttons (manufacturer's illustration, Waveshare)</p>

No soldering or wiring: a USB-C cable is enough. Waveshare has fitted two different panels depending on the batch; the firmware detects which one it has at startup.

## Build and flash

1. Install [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) (the project was developed with version 6.1.1).
2. Plug the board in over USB-C and find its port (`COM7`, `/dev/ttyACM0`…).
3. From the root of the repository:

```
idf.py build
idf.py -p <PORT> flash monitor
```

**Program version**: `PROJECT_VER` in the project's `CMakeLists.txt` (`1.2.0`). It is shown at startup (`App version`) and, if the board is connected to Kiwibi, on its page along with the kiwibi component's version. Raise it with each release: the last number for a fix, the middle one for a new feature.

**Kiwibi**: If the board cannot reach Kiwibi, its page says why under « Code enregistré, liaison en cours… » (network not found, Wi-Fi password refused, key refused…), and Kiwibi learns it at the next connection.

External components are downloaded during the first build, which takes a few minutes. `Ctrl+]` exits the monitor.

After changing `sdkconfig.defaults`, delete `sdkconfig` before building again.

### First start

With no known network, the board creates its own Wi-Fi and shows a QR code. A phone that scans it joins that network and opens a page where you pick your home Wi-Fi and type its password. The board connects, closes its own network, and remembers your choice.

### Without Wi-Fi

The watch, the alarms (with the melody) and the game work without a network; the weather, the radio and the web page wait for it to come back.

- **The known network does not answer** (router off, board taken elsewhere): the board shows the time and tries again every minute.
- **No network to give it**: on the phone page, choose "Utiliser la carte sans Wi-Fi" (use the board without Wi-Fi). The phone gives it the time. If it already knows the time, double-tapping the QR code is enough.
- **Giving it a network later**: Réglages → Autre réseau.

### If the firmware no longer fits

The watch faces and the menu are images stored inside the firmware: it takes about 4.5 MB, in an 8 MB partition. At the end of each build, `idf.py` prints the space left:

```
rond.bin binary size 0x... bytes. Smallest app partition is 0x800000 bytes. 0x... bytes (..%) free.
```

If the build fails with "app partition is too small", increase the size on the `factory` line of `partitions.csv`:

```
factory,    app,  factory,  0x10000,  12M
```

The flash holds 16 MB and `factory` starts at 64 KB, so the partition can grow to almost 16 MB. Build and flash again, and you are done: the Wi-Fi network and the settings live in another partition and are kept.

## Repository layout

| Folder | Contents |
|---|---|
| `main` | the main program: startup and navigation between screens |
| `components/board` | display, touch, motion sensor, wiring |
| `components/ui` | the screens: watch faces, menu, weather, radio, alarm, game |
| `components/audio` | speaker, radio, alarm melody |
| `components/alarm` | the three alarms |
| `components/timekeeping` | time, from the internet and from the clock chip |
| `components/weather` | location and weather |
| `components/wifi`, `components/web` | connection, web server and web pages |

## Tests

The logic that does not touch the hardware is tested on a PC, without the board: alarm rules, long button press, station list, weather response parsing, clock chip format, web page text handling, Wi-Fi portal answers. All you need is `g++` (Linux, macOS, or WSL on Windows):

```
bash host_test/run.sh
```

Each component concerned has a `host_test` folder. These folders are not part of the firmware. The display, sound and Wi-Fi are tested on the board.

## Limitations

- Wi-Fi works on 2.4 GHz only.
- When unplugged, the board forgets the time unless a battery is fitted to its RTC connector. If it then restarts without Wi-Fi, it asks the phone for the time through its QR code.
- The weather relies on the location derived from your internet address, which may point to a nearby town.
- The ESP32-S3's Bluetooth cannot carry music, so wireless headphones and speakers are not supported.

## Services used

The board asks [ipwho.is](https://ipwho.is/) for its approximate location (or [geojs.io](https://www.geojs.io/) as a fallback), then [Open-Meteo](https://open-meteo.com/) for the weather. Station search runs on the phone and uses [Radio Browser](https://www.radio-browser.info/).

## License

The code in this repository is under the MIT license (`LICENSE` file). The Inter fonts embedded in the firmware keep their own license, the SIL Open Font License 1.1.

## Acknowledgments

- The [Inter](https://rsms.me/inter/) typeface by Rasmus Andersson (SIL Open Font License 1.1).
- [LVGL](https://lvgl.io/) for the display, and Espressif's components.
- [Waveshare's example](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.85) for the wiring and panel settings.
- *Clair de lune* by Claude Debussy, from the public-domain score on [Mutopia](https://www.mutopiaproject.org/).

## 🍹 Buy me a Caipi

This project is free and open, but Caipirinhas are not!

If you like my work or find this project useful, feel free to buy me a Caipi to support its development.

[![Buy me a Caipi](https://img.shields.io/badge/🍹_Buy_me_a_Caipi-A3E635?style=for-the-badge)](https://ko-fi.com/stan92200)

Thank you for your support, and cheers! 💚
