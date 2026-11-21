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

Everything you need to build your own handheld console is included right here in this repository!

- 📑 **Schematic:** Check out the [`/KiCAD/Color-Shooter`](./KiCAD/Color-Shooter) directory for detailed wiring diagrams. PDF is in the export folder.
- 🧊 **3D CAD Model:** The physical enclosure is designed in OnShape. You can view, fork, or export the 3D-printable model here:  
  👉 **[OnShape Project Link](https://cad.onshape.com/documents/b28d28850c01f57831b2124e/w/2f103199f28e2ccf8db79831/e/c926d5b579c22c8955f4e370?renderMode=0&uiState=6ac3f2b0aaf30ec1b9145a6f)**
- 📸 **Build Photos:** Browse the [`/docs/images`](./docs/images) directory for high-resolution reference photos of the wiring, hardware assembly, and finished build.

---

## 💡 Tips for the Build

- **3D Print Tolerances:** The dovetail joints might need slight sanding or scaling adjustments depending on your 3D printer's dimensional accuracy.
- **LED Strip Mounting:** Use silicone glue (silicone sealant) to securely fasten the LED strip to the mounting base.
- **Component Sourcing:** Some items in the Bill of Materials are linked to a local Hungarian webshop, but all components are standard and can easily be sourced globally from Amazon, AliExpress, or your electronic supplier of choice.

---

## 🛒 Bill of Materials (BOM)

Here is everything you need to source to build the setup:

| Item Description | Quantity | Link |
| :--- | :---: | :--- |
| **ESP32-WROOM Development Board** (38-pin version) | 1pc | [Link](https://www.aliexpress.com/item/1005004685935016.html) |
| **SK6812 LED Strip** (144 LEDs/m, IP67, RGBNW, 71 LEDs used) | 1m | [Link](https://www.aliexpress.com/item/32865540773.html) |
| **SH1106 1.3" OLED Display** (I2C, 128X64p) | 1pc | [Link](https://www.aliexpress.com/item/1005008401282007.html) |
| **MAX98357A I2S Audio Amplifier Module** | 1pc | [Link](https://www.aliexpress.com/item/1005011822741798.html) |
| **Mini Speaker** (8Ohm, 2W, 20x35mm) | 1pc | [Link](https://www.aliexpress.com/item/1005006358049156.html) |
| **Push Buttons** (16mm, SPST-NO, Red) | 1pc | [Link](https://www.hestore.hu/prod_10028248.html) |
| **Push Buttons** (16mm, SPST-NO, Green) | 1pc | [Link](https://www.hestore.hu/prod_10047871.html) |
| **Push Buttons** (16mm, SPST-NO, Blue) | 1pc | [Link](https://www.hestore.hu/prod_10047873.html) |
| **Prototype PCB** (83x54mm)| 1pc | [Link](https://www.hestore.hu/prod_10043091.html) |
| **Pin Header** (Female, 20p, 2.54mm)| 2pc | [Link](https://www.aliexpress.com/item/1005003610378386.html) |
| **Self Tapping Screws** (M2, Cross Flat Head)| 1 pack | [Link](https://www.aliexpress.com/item/1005001870799002.html) |
| **Battery Holder** (1x18650, With Wire Lead)| 1pc | [Link](https://www.aliexpress.com/item/1005013018876338.html) |
| **INR18650-30Q Battery** (3000mAh)| 1pc |[Link](https://thebatteryshop.eu/Samsung-INR18650-30Q-Li-Ion-battery-cell)|
| **In-line Fuse Holder** (5x20mm)| 1pc | [Link](https://www.aliexpress.com/item/1005013229969616.html) |
| **Fuse** (5x20mm, F500mA)| 1pc |[Link](https://www.aliexpress.com/item/1005005215746694.html)|
| **TP4056 Charger Module** (Type-C)| 1pc | [Link](https://www.aliexpress.com/item/1005007791701714.html) |
| **Rocker Switch** (SPST, 21x15mm)| 1pc | [Link](https://www.aliexpress.com/item/32933150164.html) |
| **MT3608 DC/DC Converter** (!Set to 5V)| 1pc | [Link](https://www.aliexpress.com/item/1005007626816920.html) |
| **LS-BIDI-4 Level Shifter** (4-Channel)| 1pc | [Link](https://www.aliexpress.com/item/1005012491089335.html) |
| **Wires and Various Passive Components** (See Schematics) || |
| **Filament of Choice** (~300g) || |
| **Silicone Glue** (Clear) || |
| **Heat Shrink Tube** (Various Sizes) || |
| **Dupont Connector** (Female, 4p) *(Optional)*|| |
---

## 🛠️ Software Setup

1. Open this repository in **VS Code** with **PlatformIO**.
2. Upload the filesystem image to flash the high-score storage (`data.json`) via PlatformIO:  
   `PlatformIO: Build Filesystem Image` ➔ `PlatformIO: Upload Filesystem Image`
3. Upload the firmware to your ESP32.
4. Game on! 🕹️