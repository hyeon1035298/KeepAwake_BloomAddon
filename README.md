# Coffee (Bloom add-on)

[한국어](README.ko.md)

An add-on for the [Bloom](https://github.com/hyeon1035298/Bloom) launcher that keeps the PC awake from the Windows 11 taskbar. Right-click the coffee cup to keep it awake, and right-click again to let it sleep. While on, the cup fills with the accent color picked in Bloom.

- Right-click the cup to turn it on or off at once
- Click it for a small window: until turned off, 30 minutes, 1 hour, 2 hours, or a number of minutes
- Keep the screen on too, or keep only the system awake and let the screen turn off as usual
- The time left and the time it ends show in the window, and the time left shows in the cup's tooltip
- Restarting File Explorer does not end a running session

On [PillTaskbar](https://github.com/hyeon1035298/PillTaskbar_BloomAddon)'s standalone taskbar, the icon sits next to the clock. On the Windows taskbar and in PillTaskbar compatibility mode, the icon appears in the notification area beside the clock on its own. If you move it into hidden icons, it stays hidden even after an update. PillTaskbar does not need to be on. With the Monitor Brightness and Memory Clean add-ons enabled too, the icons sit side by side next to the clock on the standalone taskbar, and only one window opens at a time. While the screen stays on, Monitor Brightness does not dim it when idle.

## How it works

The add-on runs as its own program and adds no code to File Explorer. Bloom launches a small host program from PillTaskbar, which starts the add-on and keeps it running.

The program runs a dedicated thread that calls `SetThreadExecutionState` (`ES_CONTINUOUS | ES_SYSTEM_REQUIRED`, plus `ES_DISPLAY_REQUIRED` when keeping the screen on). Windows honors the request only while that thread is alive, so turning off the add-on or closing Bloom lets the PC sleep again. The session is saved to `%LOCALAPPDATA%\Bloom\addons\keep-awake\awake.json`, so if the program closes unexpectedly and restarts, it resumes with the remaining time.

## Requirements

- Windows 11, 64-bit
- Bloom 2.0.0 or later

## Install

1. Download `KeepAwake_BloomAddon-<version>.zip` from [Releases](https://github.com/hyeon1035298/KeepAwake_BloomAddon/releases).
2. Unzip it into `%LOCALAPPDATA%\Bloom\user-addons\keep-awake\`. The folder name must be `keep-awake`.
3. Restart Bloom, open Settings › Add-ons and turn on "Coffee".

Bloom checks every file against the SHA-256 hashes in `addon.json` before it starts the add-on. To remove the add-on, turn it off and delete the folder.

## Settings

In Bloom, Settings › Add-ons › Coffee:

- **Keep awake**: the screen too (the default), or the system only. A change applies at once to a running session.
- **Default time**: how long a right-click keeps it on: until turned off (the default), 30 minutes, 1 hour, 2 hours or custom.
- **Custom time**: the minutes for a custom default time (45 to start with), and where the window's custom field starts.

The window's picks apply to the session they start, and the next right-click starts from these settings again. The light or dark look follows Bloom's, the shape of the window follows Bloom's theme (Default or Glass), the window's glass follows Bloom's glass effect, and the colour of the cup and the switches follows Bloom's accent (read from Bloom's settings, or the Windows accent without Bloom).

## Build from source

You need a clang that targets `x86_64-w64-mingw32` (llvm-mingw, or the compiler that ships with Windhawk), Python 3, and a bash shell such as Git Bash. The build uses PillTaskbar's add-on tools, so clone both repositories side by side:

```
git clone https://github.com/hyeon1035298/KeepAwake_BloomAddon
git clone https://github.com/hyeon1035298/PillTaskbar_BloomAddon
cd KeepAwake_BloomAddon
export CXX=/path/to/llvm-mingw/bin/clang++.exe   # optional, defaults to Windhawk's compiler
bash build.sh
```

`PILL_ROOT` points `build.sh` at a PillTaskbar_BloomAddon checkout elsewhere. llvm-mingw has no C++/WinRT headers; set `CPPWINRT_INCLUDE` to a folder that the Windows SDK's `cppwinrt.exe` wrote, as the workflow does. The result lands in `build/addon`.

The workflow in `.github/workflows/build.yml` builds every push against the PillTaskbar_BloomAddon commit pinned in `PILL_REF`. A `v*` tag publishes a release with the zip, its SHA-256, and a `SOURCE.txt` that names the commits of both repositories.

## License

The add-on is free software under the GNU General Public License, version 3 only. See `LICENSE`.

The runtime and host bundle MinHook (BSD-2-Clause) and Zydis (MIT). Credits and license texts are in `THIRD_PARTY.md` and, in the release zip, `THIRD_PARTY_NOTICES.txt`.

This program comes with no warranty, so use it at your own risk. Windows is a trademark of Microsoft, and this project is not affiliated with Microsoft, Raycast, or the authors of other keep-awake tools.
