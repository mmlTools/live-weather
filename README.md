# 🌤️ OBS Weather Plugin

> **Real‑time weather widgets for OBS Studio — powered by OpenWeather and rendered with fully configurable, theme‑driven overlays.**

The **OBS Weather Plugin** provides live weather data (temperature, conditions, icons, forecasts) and renders them using **HTML/CSS/JS themes** directly in OBS via Browser Sources.  
Themes are now **dynamically configurable** through a JSON‑driven settings system, allowing creators to customize colors, layout, behavior, and logic without touching code.

---

## ✨ Key Features

| Feature | Description |
|--------|-------------|
| 🌎 Live Weather Data | Real‑time conditions from OpenWeather API. |
| 🎨 Theme Engine | Fully customizable HTML/CSS/JS overlay themes. |
| ⚙️ Theme Settings UI | Automatic settings dialog generated from `theme-settings.json`. |
| 🔁 Live Reload | Changes instantly reflected in Browser Source (local file mode). |
| 📍 Auto Location | City via GPS (Windows) or IP fallback. |
| 🖥️ Cross‑Platform | Windows, macOS, Linux (Qt 6 + CMake). |
| 🧩 OBS Native | Integrated dock + browser source binding. |
| 🧠 No Coding Required | End‑users configure visuals via UI sliders, pickers, and toggles. |

---

## 🧠 How It Works

1. The plugin fetches weather data from **OpenWeather**.
2. Data is injected into **local HTML themes** loaded by OBS Browser Source.
3. Each theme may define a `theme-settings.json` file.
4. If present, a ⚙️ **Theme Settings** button appears.
5. A dynamic dialog is generated from the JSON schema.
6. Values are saved back and applied live using:
   - HTML `data-*` attributes
   - JavaScript runtime bindings
   - CSS variables

No local webserver is used. All rendering is done via OBS **local file browser source mode**.

---

## ⚙️ Theme Settings System

Themes can expose editable parameters using `theme-settings.json`:

```json
{
  "bgcolor": {
    "type": "color",
    "label": "Background Color",
    "default": "#00000000",
    "value": null
  },
  "clock": {
    "type": "bool",
    "label": "Show Clock",
    "default": true,
    "value": null
  }
}
```

Supported types:

- `color` – color picker
- `range` – slider
- `number` – numeric input
- `string` / `text` – text input
- `bool` – checkbox
- `select` – dropdown with options

Value resolution:
```
effective = value ?? default
```

---

## 🖼️ Example Overlay

![OBS Weather Widget](docs/screenshot-overlay.webp)

---

## 🧩 OBS Integration

After installation:

- A **Weather Dock** appears under: `View → Docks → Weather`
- Themes are loaded from: `/data/themes/`
- Browser Source uses **local file mode** (no web server required)
- Config and theme values are passed via HTML `data-param` attributes

---

## 🚀 Build Instructions

### Windows

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
  -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON -DCMAKE_COMPILE_WARNING_AS_ERROR=OFF

cmake --build build --config Release
cmake --install build --config Release --prefix "C:/Program Files/obs-studio"
```

### macOS

```bash
cmake -S . -B build -G Xcode   -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON   -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build --config Release
```

### Ubuntu

```bash
sudo apt install cmake ninja-build pkg-config build-essential qtbase6-dev curl
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_FRONTEND_API=ON -DENABLE_QT=ON
cmake --build build --config Release
```

---

## 🧪 Continuous Integration

GitHub Actions builds:

- Windows (MSVC)
- macOS (Clang/Xcode)
- Linux (GCC/Ninja)

Artifacts:
```
obs-weather-windows.zip
obs-weather-macos.zip
obs-weather-linux.zip
```

---

## 🧰 Architecture

- C++ / Qt 6 UI
- OBS Frontend API
- OpenWeather REST API
- JSON schema‑driven theme system
- Dynamic UI generation (`theme_settings.cpp`)
- Local file Browser Source rendering (no embedded server)

---

## 🧾 License

MIT License © 2026  
Developed by **Marco Maxim**  
🌐 https://streamrsc.com  
☕ https://ko-fi.com/mmltech

> Powered by StreamRSC • OBSCountdown Ecosystem
