# ESP32 MP3 Audio Player

A lightweight **Embedded C System** built on the **ESP32** using **ESP-IDF**. It reads audio files from an SD card, decodes MP3 frames in real-time, and streams PCM audio to an external speaker via an I2S amplifier—all controlled through an interactive, non-blocking serial CLI menu.

### Photos

| Breadboard Setup | Serial Terminal Interface |
| :---: | :---: |
| <img src="images/hardware_setup.jpg" width="600" alt="Hardware Setup" /> | <img src="images/terminal_menu.png" width="200" alt="Terminal Interface 1" /><br><br><img src="images/terminal_menu2.png" width="200" alt="Terminal Interface 2" /> |

### Personal Impression
As the main thing I can say that as it is about hardware you have to test a lot of different things. It is like going up the stairs: first I tested sd card writing a test file into it, then the speaker with a single 440hz tone, then tried playing a single track. In that way it is much easier to understand where the problem is. On the software side I really like the feature that automatically finds the tracks.

### Hardware Stack
* **Microcontroller:** ESP32 Development Board
* **Storage:** SD Card Module
* **Audio:** I2S amplifier(MAX98357A) + 4Ω Speaker

### Key Technical Challenges

1. **Real-Time Data Processing:** Built frame-by-frame MP3 decoding and dynamic ID3 metadata filtering for uninterrupted, low-latency audio streaming.
2. **Dynamic Clock Reconfiguration:** Implemented on-the-fly sample rate detection to instantly update I2S clocks without audio glitches.
3. **Non-Blocking User Interface:** Configured asynchronous UART input for zero-lag volume control and track switching during active playback.
4. **Memory Allocation:** Managing double-buffered PCM streams and dynamic track list arrays efficiently within restricted micro-controller SRAM limits.

### Tech Stack & Protocols

* **Core Framework:** ESP-IDF (C, FreeRTOS Task Management & Watchdogs)
* **Audio & Decoding:** I2S Protocol, `minimp3` Library
* **File System & Hardware:** FAT File System over SDMMC, Non-blocking UART

---

### Pinout Mapping

**SD Card Module**
* **CLK** ➔ `GPIO 39`
* **CMD** ➔ `GPIO 38`
* **D0** ➔ `GPIO 40`
* **VCC / GND** ➔ `3.3V / GND`

**I2S Amplifier (MAX98357A)**
* **BCLK** *(Bit Clock)* ➔ `GPIO 5`
* **LRC** *(Word Select)* ➔ `GPIO 4`
* **DIN** *(Data In)* ➔ `GPIO 6`
* **SD** *(Enable)* ➔ `3.3V`
* **VIN / GND** ➔ `5V / GND`
