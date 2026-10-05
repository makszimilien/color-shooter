# 🔴🟢🔵 Color Shooter: A 1D LED Arcade Experience

Welcome to **Color Shooter**! An action-packed, fast-paced 1D arcade game running on an ESP32.

---

## 🕹️ Game Mechanics

- **The Objective:** Defend your base (LED at index `0`) from incoming color targets.
- **Match the Colors:** Red, Green, and Blue targets travel down the strip. Press the corresponding **Red**, **Green**, or **Blue** button to fire a bullet of that exact color.
  - 🎯 **Direct Hit (Matching Color):** Targets vanish, and your score ticks up!
  - ❌ **Mismatch:** Your bullet dissolves harmlessly, and the target mutates into a new random color.
- **Speed Ramps Up:** The longer you survive, the faster the invaders charge toward your base.
- **Health System:** Miss a target? You lose 1 HP (out of 5). Hit 0 HP, and it’s Game Over.
- **☢️ NUKE FROM ORBIT:** Panic moment? Hold down **Red + Blue** simultaneously for 0.5 seconds to unleash a tactical orbital nuke. It wipes out all active enemies on screen, flashbangs your room in pure white light, and scores points for every target destroyed!
- **High Scores:** Tracks your high score persistently across reboots.

---

## 📐 Hardware Schematics & Enclosure

Everything you need to build your own cabinet or handheld console is included right here in this repository!

- 📑 **Schematic:** Check out the [`/KiCAD/Color-Shooter`](./KiCAD/Color-Shooter) directory for detailed wiring diagrams connecting the ESP32, SK6812 LED strip, SH1106 OLED screen, MAX98357A I2S amplifier, and arcade buttons.
- 🧊 **3D CAD Model:** The physical enclosure is fully designed in OnShape. You can view, fork, or export the 3D-printable model here:  
  👉 **[OnShape Project Link](https://cad.onshape.com/documents/b28d28850c01f57831b2124e/w/2f103199f28e2ccf8db79831/e/c926d5b579c22c8955f4e370?renderMode=0&uiState=6ac3f2b0aaf30ec1b9145a6f)**

---

## 💡 Tips for the Build

* 🧪 **LED Strip Mounting:** Use silicone glue (silicone sealant) to securely fasten the LED strip to the mounting base.

---

## 🛒 Bill of Materials (BOM)

Here is everything you need to source to build the setup:

| Item Description | Quantity | Link |
| :--- | :---: | :--- |
| **ESP32 Development Board** (NodeMCU-32S or equivalent) | 1 | [Link Placeholder](https://example.com) |
| **SK6812 RGBW LED Strip** (60/144 LEDs/m, 71 LEDs used) | 1 | [Link Placeholder](https://example.com) |
| **SH1106 / SSD1306 0.96" OLED Display** (I2C) | 1 | [Link Placeholder](https://example.com) |
| **MAX98357A I2S Audio Amplifier Module** | 1 | [Link Placeholder](https://example.com) |
| **3W 8-Ohm Mini Speaker** | 1 | [Link Placeholder](https://example.com) |
| **Arcade Push Buttons** (Red, Green, Blue) | 3 | [Link Placeholder](https://example.com) |
| **5V Power Supply / USB-C Breakout** | 1 | [Link Placeholder](https://example.com) |

---

## 🛠️ Software Setup

1. Open this repository in **VS Code** with **PlatformIO**.
2. Upload the filesystem image to flash the high-score storage (`data.json`) via PlatformIO:  
   `PlatformIO: Build Filesystem Image` ➔ `PlatformIO: Upload Filesystem Image`
3. Upload the firmware to your ESP32.
4. Game on! 🕹️