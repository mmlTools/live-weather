# 🌤️ OBS Weather Plugin

> **Bring live weather updates directly into your stream — powered by [OpenWeatherMap](https://openweathermap.org/) and your creativity.**

The **OBS Weather Plugin** adds a fully customizable **weather overlay** to OBS Studio or Streamlabs Desktop, letting you show **real-time temperature, conditions, and icons** right on your broadcast.  
It’s designed for **streamers**, **content creators**, and **digital signage** users who want a professional, dynamic weather display — with **zero coding required.**

---

## ✨ Key Features

| 🌎 Feature                 | Description                                                      |
| -------------------------- | ---------------------------------------------------------------- |
| **Live Weather Data**      | Fetches current weather from OpenWeatherMap API.                 |
| **Custom Themes**          | Choose or create your own display style (fonts, layout, colors). |
| **Auto-Location**          | Automatically detects your city (Windows GPS or IP lookup).      |
| **Multi-Platform Support** | Works seamlessly on Windows, macOS, and Ubuntu.                  |
| **Browser Source Sync**    | Instantly applies updates to your selected Browser Source.       |
| **Open Source**            | 100% free and community-driven — no paywalls, no telemetry.      |

---

## 🧠 How It Works

Once installed, the plugin adds a new **“Weather” dock** in OBS Studio.  
You simply:

1. Enter your **OpenWeatherMap API key** (free to create).
2. Choose your **location** (manual or auto-detect).
3. Select your **theme**.
4. Pick the **Browser Source** you want to use.

The plugin will generate and update a `weather/output.json` and `output.js` file periodically — your overlay page reads from these in real-time. 🌈

---

## 🖼️ Example Overlay

> _(screenshot suggestion)_ Add a simple preview image later such as `docs/screenshot-overlay.webp`.

![OBS Weather Plugin Example Overlay](docs/screenshot-overlay.webp)

---

## ⚙️ Build Environments

| Platform     | Compiler / IDE              | Notes                                        |
| ------------ | --------------------------- | -------------------------------------------- |
| Windows      | Visual Studio 17 2022       | Uses MSBuild                                 |
| macOS        | Xcode 16.0                  | Supports macOS 12+                           |
| Ubuntu 24.04 | GCC 13 + Ninja + pkg-config | Requires `build-essential` and `qtbase6-dev` |
| CMake        | 3.28+ recommended           | Used for all platforms                       |

---

## 🚀 Quick Build Instructions

### Windows

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
  -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON -DCMAKE_COMPILE_WARNING_AS_ERROR=OFF

cmake --build build --config Release
cmake --install build --config Release --prefix "C:/Program Files/obs-studio"
```

### macOS

```bash
cmake -S . -B build -G Xcode \
  -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build --config Release
```

### Ubuntu

```bash
sudo apt install cmake ninja-build pkg-config build-essential qtbase6-dev curl
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON
cmake --build build --config Release
```

---

## 🧩 OBS Integration

After building, copy the plugin output folder into your OBS `obs-plugins` directory:

- **Windows:** `C:\Program Files\obs-studio\obs-plugins\64bit`
- **macOS:** `/Library/Application Support/obs-studio/plugins`
- **Linux:** `/usr/lib/obs-plugins`

Then restart OBS and look for **Weather** under _View → Docks → Weather_.

---

## ☁️ Configuration

- **API Key:** Create one at [OpenWeatherMap.org](https://obsweather.com/how-to-obtain-a-free-openweather-api-key)
- **Themes:** Located in `/themes/` — you can edit or add new `.json` theme layouts.
- **Auto Location:** Uses Windows precise location (if enabled) or IP-based detection on other systems.
- **Polling Interval:** Adjustable between 5 and 3600 seconds.

---

## 🧱 Developer Notes

- Built using **Qt 6**, **libcurl**, and **OBS Frontend API**.
- Uses `output.json` for weather data and `output.js` for browser display.
- All UI is fully dynamic, responsive, and themed.
- Uses `CMake` for cross-platform builds.

---

## 🧪 Continuous Integration

GitHub Actions automatically builds this plugin on all 3 platforms:

- Windows (Visual Studio)
- macOS (Xcode)
- Ubuntu (Ninja)

Successful builds will generate downloadable `.zip` artifacts:

```
obs-weather-plugin-windows.zip
obs-weather-plugin-macos.zip
obs-weather-plugin-ubuntu.zip
```

Each archive contains the `/data/` folder, `/bin/`, and all required `.so/.dylib/.dll` files.

---

## 🔖 Releases

To trigger a release, simply push a **version tag**:

```bash
git tag -a v1.0.0 -m "Initial release"
git push origin v1.0.0
```

GitHub Actions will:

1. Build the plugin on all supported OSes.
2. Package the artifacts.
3. Create a **draft GitHub Release** with the built archives attached.

---

## 🧰 License

MIT License © 2025  
Developed with ❤️ by [Marco Maxim](https://obscountdown.com)

> Powered by [OBSCountdown.com](https://obscountdown.com)

---

## 💡 Support & Contributions

- 🌐 Website: [obsweather.com](https://obsweather.com)
- 🧵 Threads: [@obsweather](https://threads.net/@obsweather)
- ☕ Support development: [Buy me a coffee on Ko-fi](https://ko-fi.com/mmltech)
