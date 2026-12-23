# Ghost Type

Type over the markdown and code in a Jupyter notebook, cell by cell, to build muscle memory. The text shows as grey ghost text, turns green as you type it, and only what you typed is saved in a new notebook. The original is never changed.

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
ghost_type slam.ipynb                      asks where to save your typing
ghost_type slam.ipynb practice\day1.ipynb  creates or continues that file
```

You can also drop an `.ipynb` file on the desktop shortcut.

Before you type, Ghost Type asks you to create a file for your typing. It suggests a free name such as `slam_typed.ipynb` beside the original. **Choose a place** opens the Windows save dialog. If you have an unfinished file for that notebook, you can continue it instead.

You type the words and the spaces between them. At the end of a line it goes to the next line or paragraph by itself. Pressing `Enter` there out of habit does no harm.

| Key | What it does |
| --- | --- |
| `Tab` | Four spaces, where the code has spaces |
| `Backspace` | Fixes a typo. You can't go on until it's fixed. |
| `Ctrl+Backspace` | Goes back one word |
| `Ctrl+S` | Saves, and shows the file name and folder |
| `Ctrl+K` | Skips the cell and leaves it out of your file |
| `Ctrl+Q` | Saves and quits |

The bar at the bottom shows the cell, live WPM and accuracy. Click a cell in the map on the left to jump to it. In **Settings**, choose markdown and code, code only, or markdown only. It also has a light theme, syntax colours, text size, a mode that waits for `Enter` at the end of a line, and a mode that ignores wrong keys instead of waiting for `Backspace`.

## When you change the original notebook

Ghost Type compares the original with what you typed each time you open it, and when you press **Check for changes**. It lists new, edited, deleted and moved cells first. Then you type only what's new: new cells, and the changed lines of edited cells. In Settings you can choose to type the whole cell again.

Deleted cells are removed from your file if you agree, after a backup is saved beside it. Outputs from running the notebook don't count as changes.

## What gets saved

- Your file holds only what you have typed: finished cells and the typed part of unfinished ones. Cells you skipped or haven't started aren't in it. A setting can show "Cell 3: not typed yet" in their place, so the others keep their position.
- It is saved after every finished cell. Typed cells are stored as a list of lines. Code cells also get empty `outputs` and `execution_count: null`.
- Notebook metadata and kernel details are copied, so the file opens in Jupyter.
- If you quit in the middle of a cell, opening the original notebook again offers to continue from there.
- Indentation, line breaks and empty lines are filled in for you.
- Letters a normal keyboard can't type, such as `é` or emoji, are filled in for you. So is the data of pictures pasted into markdown.
- WPM counts five characters as a word. Pauses count for five seconds at most.

Settings and progress are in `%LOCALAPPDATA%\ghost_type\data`.

An open Jupyter tab doesn't notice that your file changed. Choose **File**, then **Reload Notebook from Disk**.

## Build it yourself

```
cmake -S . -B build
cmake --build build --config Release
```

The build uses [nlohmann/json](https://github.com/nlohmann/json) and [cpp-httplib](https://github.com/yhirose/cpp-httplib), both MIT licensed and pinned by checksum. Copies are in `third_party/`, so it works offline. If you delete them, CMake downloads them.

```
install.bat, uninstall.bat   one-click install and removal
CMakeLists.txt               build
cmake/embed.cmake            puts the interface inside the .exe
common/                      the typing screen, saving and Windows parts
notebook/                    Ghost Type: reads and writes .ipynb files, finds changes
third_party/                 the two libraries, as released
examples/sample.ipynb        a short notebook to try
cpp-typing-trainer.html      the earlier browser trainer for C++ files
```

The fonts in `common/ui/fonts` (Barlow, JetBrains Mono) are under the SIL Open Font License.
