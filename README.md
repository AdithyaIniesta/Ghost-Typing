# Ghost Type

Type over the markdown and code in a Jupyter notebook, cell by cell, to build muscle memory. The text shows as grey ghost text, turns green as you type it, and is saved to a second notebook. The original is never changed.

The program is C++17. Its window is an HTML page that the program serves only to your own PC.

## Install (Windows 10 or 11)

1. On GitHub, choose **Code**, then **Download ZIP**.
2. Right-click the zip and choose **Extract All**.
3. Double-click **`install.bat`** in the extracted folder.

It builds the program, adds it to your `PATH`, makes desktop and Start menu shortcuts, and opens Ghost Type. No administrator rights are needed.

If you have Visual Studio C++ tools or MinGW with CMake, it uses them. If not, it downloads a portable compiler (264 MB, about 1 GB unpacked, checked by SHA-256) into `%LOCALAPPDATA%\ghost_type\toolchain`. You can delete that folder after installing.

The download runs without SSL certificate checks, because office networks often break them. The SHA-256 check still rejects any file that isn't the exact original.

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
| `Ctrl+S` | Skips the cell and keeps its original text |
| `Ctrl+Q` | Saves and quits |

**Save** writes what you have typed so far and shows the file name and folder.

The bar at the bottom shows the cell, live WPM and accuracy. Click a cell in the map on the left to jump to it. In **Settings**, choose markdown and code, code only, or markdown only. It also has a light theme, syntax colours, text size, and a mode that ignores wrong keys instead of waiting for `Backspace`.

## What gets saved

- The output is saved after every finished cell. Typed cells are stored as a list of lines. Code cells also get empty `outputs` and `execution_count: null`.
- Metadata, kernel details, and cells you skipped or haven't started stay as they were.
- If you save or quit in the middle of a cell, the output holds the part you typed. Opening the notebook again offers to continue from there.
- Letters a normal keyboard can't type, such as `é` or emoji, are filled in for you. So is the data of pictures pasted into markdown.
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
