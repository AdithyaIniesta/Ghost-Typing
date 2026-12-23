# Ghost Type

Type over the code in a Jupyter notebook, cell by cell, to build muscle memory. The code shows as grey ghost text, turns green as you type it, and is saved to a second notebook. The original is never changed.

The program is C++17. Its window is an HTML page that the program serves only to your own PC.

## Install (Windows 10 or 11)

1. On GitHub, choose **Code**, then **Download ZIP**.
2. Right-click the zip and choose **Extract All**.
3. Double-click **`install.bat`** in the extracted folder.

It builds the program, adds it to your `PATH`, makes desktop and Start menu shortcuts, and opens Ghost Type. No administrator rights are needed.

If you have Visual Studio C++ tools or MinGW with CMake, it uses them. If not, it downloads a portable compiler (264 MB, about 1 GB unpacked, checked by SHA-256) into `%LOCALAPPDATA%\ghost_type\toolchain`. You can delete that folder after installing.

Windows may show a SmartScreen warning because the file came from the internet. Choose **More info**, then **Run anyway**.

To remove everything, run `uninstall.bat`. Your notebooks stay.

## Use

Start **Ghost Type** from the desktop and choose a notebook, or use a terminal:

```
ghost_type                                 open the start screen
ghost_type slam.ipynb                      saves to slam_typed.ipynb
ghost_type slam.ipynb practice\day1.ipynb  saves where you say
```

You can also drop an `.ipynb` file on the desktop shortcut.

| Key | What it does |
| --- | --- |
| `Enter` | Next line. The indentation is filled in for you. |
| `Tab` | Four spaces, where the code has spaces |
| `Backspace` | Fixes a typo. You can't go on until it's fixed. |
| `Ctrl+Backspace` | Goes back one word |
| `Ctrl+S` | Skips the cell and keeps its original code |
| `Ctrl+Q` | Saves and quits |

The bar at the bottom shows the cell, live WPM and accuracy. Click a cell in the map on the left to jump to it. **Settings** has a light theme, syntax colours, code size, and a mode that ignores wrong keys instead of waiting for `Backspace`.

## What gets saved

- The output is saved after every finished cell. Typed cells get their code as a list of lines, empty `outputs`, and `execution_count: null`.
- Text cells, metadata, kernel details, and skipped or untyped cells stay as they were.
- If you stop in the middle of a cell, the output keeps that cell's original code. Your place is remembered, and opening the notebook again offers to continue.
- Letters a normal keyboard can't type, such as `é` or emoji, are filled in for you.
- WPM counts five characters as a word. Pauses count for five seconds at most.

Settings and progress are in `%LOCALAPPDATA%\ghost_type\data`.

## Build it yourself

```
cmake -S . -B build
cmake --build build --config Release
```

The build uses [nlohmann/json](https://github.com/nlohmann/json) and [cpp-httplib](https://github.com/yhirose/cpp-httplib), both MIT licensed and pinned by checksum. Copies are in `third_party/`, so it works offline. If you delete them, CMake downloads them.

```
install.bat, uninstall.bat   one-click install and removal
CMakeLists.txt               build
cmake/embed.cmake            puts ui/ inside the .exe
src/main.cpp                 command line
src/notebook.*               reads and writes .ipynb files
src/session.*                progress, skipping, resuming, saved settings
src/server.*                 connects the window to the session
src/platform.*               Windows parts: file dialog, window, folders
third_party/                 the two libraries, as released
ui/                          the window: HTML, CSS, JavaScript, fonts
examples/sample.ipynb        a short notebook to try
cpp-typing-trainer.html      the earlier browser trainer for C++ files
```

The fonts in `ui/fonts` (Barlow, JetBrains Mono) are under the SIL Open Font License.
