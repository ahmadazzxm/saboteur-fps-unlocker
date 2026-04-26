# The Saboteur — FPS Unlocker

Removes the 60fps cap on the Steam version of **The Saboteur (2009)** and lets you run it at 120, 144, 180, 200, or 240fps. Includes a small GUI configurator so no manual INI editing is needed.

---

## Features

- Removes the hardcoded 60fps cap
- Removes the VSync lock
- Enforces your chosen FPS via a high-resolution frame limiter
- GUI configurator with FPS picker and FusionFix options
- Works on a clean Steam install — no EXE patching, no admin rights required

**Supported FPS targets:** 60 / 120 / 144 / 180 / 200 / 240

---

## Installation

1. Download the latest release (zip) from the [Releases](../../releases/latest) page
2. Extract all files into the game folder — the same folder as `Saboteur.exe`
   ```
   The Saboteur\
   ├── Saboteur.exe
   ├── XINPUT1_3.dll        ← add this
   ├── SaboteurConfig.exe   ← add this
   └── saboteur_config.ini  ← add this
   ```
3. Run **SaboteurConfig.exe**, pick your FPS, click **Save & Launch**
4. In the in-game options, make sure **VSync is OFF**

To uninstall: delete `XINPUT1_3.dll` and `SaboteurConfig.exe`.

---

## Configurator

![configurator screenshot](https://i.imgur.com/placeholder.png)

| Setting | Description |
|---|---|
| FPS Limit | Target framerate: 60 / 120 / 144 / 180 / 200 / 240 |
| Borderless Window | Requires [FusionFix](#fusionfix) |
| FOV Fix | Requires [FusionFix](#fusionfix) |

---

## FusionFix

**FusionFix** is a separate community mod that fixes the resolution breaking when you change refresh rate. The unlocker works without it, but it's recommended. The Borderless Window and FOV Fix checkboxes in the configurator only apply if FusionFix is installed.

Search for **"The Saboteur FusionFix"** to find it.

---

## How It Works

The game loads `XINPUT1_3.dll` from its own folder (not a Windows system DLL). This proxy DLL:

1. Reads your chosen FPS from `saboteur_config.ini`
2. Patches the game's internal `1/60` frame-time constant in memory at startup
3. Hooks `IDirect3DDevice9::Present` to enforce the frame cap with a high-resolution spin-wait
4. Forces `INTERVAL_IMMEDIATE` on device creation and reset to keep VSync off

All patching is done in memory — `Saboteur.exe` on disk is never modified. Controller input is forwarded normally to the real system `XINPUT1_3.dll`.

---

## Building from Source

Requires [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) (MSVCRT variant).

```bash
# XINPUT1_3.dll (32-bit)
i686-w64-mingw32-clang++ -O2 -shared -o XINPUT1_3.dll src/xinput.cpp src/xinput.def -ld3d9 -Wl,--kill-at

# SaboteurConfig.exe (64-bit)
x86_64-w64-mingw32-clang++ -O2 -mwindows -o SaboteurConfig.exe src/configurator.cpp -lcomctl32 -lshell32
```

---

## Tested On

- Steam version (SecuROM DRM)

---

## License

MIT
