# Ghost Type, Ghost Code, Ghost Novel and Ghost Grab

Three separate Windows programs for building muscle memory. Each shows text in grey, and you type over it. Only what you typed is saved, in a new place. The originals are never changed.

| Program | You open | You get |
| --- | --- | --- |
| **Ghost Type** | a Jupyter notebook | a new notebook with what you typed |
| **Ghost Code** | a folder of code, such as ORB-SLAM3 | a second folder with the same files, empty at first |
| **Ghost Novel** | a novel as a PDF | a LaTeX document, and a finished book when you press **Render** |

**Ghost Grab** is a separate helper: it gets code out of Google's AI Mode with the right indentation. See [below](#ghost-grab).

They are written in C++17. Their windows are HTML pages that the programs serve only to your own PC.

## Install (Windows 10 or 11)

1. On GitHub, choose **Code**, then **Download ZIP**.
2. Right-click the zip and choose **Extract All**.
3. Double-click **`install.bat`** in the extracted folder.

It builds all four, adds them to your `PATH`, and makes desktop and Start menu shortcuts. No administrator rights are needed. To update, close the programs and do the same again. Your settings and progress are kept.

It uses Visual Studio C++ tools or MinGW with CMake if you have them. If not, it downloads a portable compiler (264 MB, about 1 GB unpacked) into `%LOCALAPPDATA%\ghost_type\toolchain`. You can delete that folder after installing. It also downloads the LaTeX engine for Ghost Novel (20 MB).

The downloads run without SSL certificate checks, because office networks often break them. The SHA-256 check still rejects any file that isn't the exact original.

Windows may show a SmartScreen warning because the file came from the internet. Choose **More info**, then **Run anyway**.

To remove everything, run `uninstall.bat`. What you typed stays.

## Ghost Grab

1. Write what you need and press **Ask AI Mode**. It opens in its own Edge window, and rules for numbering the lines are added to your question.
2. When the answer is finished, press **Grab code**. For long code, press **Next part**, press `Enter` in AI Mode, and grab again.
3. If lines are missing or an indentation is wrong, it says which. **Write the repair request** asks AI Mode for just those lines.
4. **Save file**.

If your office blocks the connection to Edge, switch on **Take whatever I copy**: press `Ctrl+A` and `Ctrl+C` in your normal browser, without pasting.

**Without installing anything:** open `ghost_grab.html` in a browser. It does the same with copy and paste, works offline, and is one file.

Every line is asked for as `line number | indentation level | code`, so a level is always 4 spaces. Ghost Grab never sends anything to Google by itself except the question you press **Ask AI Mode** for.

## Keys, in the three typing programs

| Key | What it does |
| --- | --- |
| `Tab` | Four spaces, where the code has spaces |
| `Backspace` | Fixes a typo. You can't go on until it's fixed. |
| `Ctrl+Backspace` | Goes back one word |
| `Ctrl+S` | Saves, and shows the file name and folder |
| `Ctrl+K` | Skips the cell or part and leaves it out of your copy |
| `Ctrl+Q` | Saves and quits |
| `F2` | Ghost Novel: switches between the original page and the LaTeX |

At the end of a line it goes to the next one by itself. **Settings** has a light theme, text size, syntax colours, and how wrong keys and line ends behave.

## Your progress, wherever your files are

Ghost Type keeps your progress inside the notebook you typed. Ghost Novel keeps it in the folder of your book, in `ghost_novel_progress`. So you can delete this repository, install a new version, move your files or take them to another PC:

- Open the original again. If the typed file is in the same folder, the program finds it.
- Or click **Continue earlier work** and choose your typed notebook, or your book's folder. If the original has moved too, the program asks where it is.

Notebooks typed with an older version work as well: finished cells are recognised by comparing them with the original. A book from an older version needs the progress in `%LOCALAPPDATA%\ghost_type`, so open it once with this version.

Keep your originals and typed files outside the folder you extracted this repository to, or move them out before you delete it.

## Ghost Type: notebooks

Start **Ghost Type** from the desktop and choose a notebook, or use a terminal:

```
ghost_type                                 open the start screen
ghost_type slam.ipynb                      asks where to save your typing
ghost_type slam.ipynb practice\day1.ipynb  creates or continues that file
```

You can also drop an `.ipynb` file on the desktop shortcut.

Before you type, Ghost Type asks you to create a file for your typing. It suggests a free name such as `slam_typed.ipynb` beside the original. **Choose a place** opens the Windows save dialog. If you have an unfinished file for that notebook, you can continue it instead.

You type the words and the spaces between them. At the end of a line it goes to the next line or paragraph by itself. Pressing `Enter` there out of habit does no harm.

The bar at the bottom shows the cell, live WPM and accuracy. Click a cell in the map on the left to jump to it. In **Settings**, choose markdown and code, code only, or markdown only.

### Equations

LaTeX equations in markdown are copied for you, exactly as they are in the original, so you type only the words and the code. They look fainter until the cursor jumps past them. In **Settings**, under **Equations in markdown**, choose to copy all of them, only those on their own lines, or none. You can change it at any time. Copied equations don't count towards your speed.

It knows `$...$`, `$$...$$`, `\(...\)`, `\[...\]` and `\begin{...}...\end{...}`. Dollar signs in code, and prices such as $5, are left alone.

### See it live in Jupyter

Ghost Type saves by itself when you pause for a second, and every few seconds while you go on typing. JupyterLab can follow along:

1. Double-click `live_jupyter.bat` once. It adds the free, official add-on Jupyter Collaboration to your JupyterLab.
2. Start JupyterLab again and open your **typed** notebook, the one that ends in `_typed`.
3. Type in Ghost Type. The notebook changes about a second later, with headings and equations drawn.

**In VS Code** no add-on is needed, but Auto Save has to be on: in the menu choose **File**, then **Auto Save**. Without it, VS Code stops following the file as soon as a cell has run, with or without an error, because it holds the result unsaved. If VS Code says that the file is newer, choose **Overwrite**: your result stays, and Ghost Type puts your typed text back a few seconds later. That needs Ghost Type to be open with this notebook.

You can run finished cells in Jupyter or VS Code while you type. Results, changes to finished cells and cells you add there are kept. Only the cell you are typing belongs to Ghost Type, so don't edit that one in Jupyter.

While a cell is running, the notebook waits and catches up when the results are saved. To know this, Ghost Type asks the Jupyter on your own PC whether it is busy, using the note Jupyter leaves for local programs. Nothing leaves your PC.

If you don't want this, choose **No** under **Save while you type** in Settings.

### When you change the original notebook

Ghost Type compares the original with what you typed each time you open it, and when you press **Check for changes**. It lists new, edited, deleted and moved cells first. Then you type only what's new: new cells, and the changed lines of edited cells. In Settings you can choose to type the whole cell again.

Deleted cells are removed from your file if you agree, after a backup is saved beside it. Outputs from running the notebook don't count as changes.

### What gets saved

- Your file holds only what you have typed, and what you add to it in Jupyter: finished cells and the typed part of unfinished ones. Cells you skipped or haven't started aren't in it. A setting can show "Cell 3: not typed yet" in their place, so the others keep their position.
- It is saved after every finished cell. Typed cells are stored as a list of lines. Code cells also get empty `outputs` and `execution_count: null`.
- Notebook metadata and kernel details are copied, so the file opens in Jupyter.
- If you quit in the middle of a cell, opening the original notebook again offers to continue from there.
- Indentation, line breaks and empty lines are filled in for you.
- Letters a normal keyboard can't type, such as `é` or emoji, are filled in for you. So is the data of pictures pasted into markdown.
- WPM counts five characters as a word. Pauses count for five seconds at most.

Settings and progress are in `%LOCALAPPDATA%\ghost_type\data`.

An open Jupyter tab doesn't notice that your file changed. Choose **File**, then **Reload Notebook from Disk**.

## Ghost Code: folders

```
ghost_code                               open the start screen
ghost_code C:\code\ORB_SLAM3             asks where to put the new folder
ghost_code C:\code\ORB_SLAM3 D:\typed    creates or continues that folder
```

It creates a second folder with every file and subfolder, all empty. Pick a file on the left and type it. Long files are cut into parts of about a screen, and each part is saved when you finish it. A finished file is identical to the original, byte for byte.

- Yellow files are started and green ones are finished. **Type it again** empties a finished file for another round.
- Pictures, other binary files and files over 1 MB are created empty but can't be typed. `.git` is left out.
- A file keeps the version it had when you started typing it, even if the original changes.

## Ghost Novel: PDF to LaTeX

```
ghost_novel                              open the start screen
ghost_novel my_novel.pdf                 asks where to put the new folder
```

It reads the PDF, finds the chapters, and lets you check the title and author. In **Settings** you can type the LaTeX code itself instead of the words.

Click any word, in the text or on the original page, to see what it means. The dictionary is part of the program and works without internet. Typing on closes it, and so does `Esc`.

Some PDFs glue two words together, such as `stationBaida`. Press **Space twice** at that place to add the missing space. `Backspace` takes it back. Letters of the original are never removed.

Beside your typing is the original page. A yellow highlighter covers each word you finish, the current word is orange, and pages turn by themselves. The arrows let you look at other pages, and **My place** brings you back. The **LaTeX** tab, or `F2`, shows the LaTeX being written.

**Render** makes the book and shows it: A5 pages in EB Garamond, with a title page, contents, drop caps and running titles. It works offline.

The new folder holds the `.tex` file, its fonts and the PDF. The `.tex` file also compiles in Overleaf or TeX Live with XeLaTeX. Ghost Novel writes it again as you type, so make your own changes in a copy.

- The PDF needs real text. If you can't select the words in a PDF viewer, it holds pictures of pages and can't be read.
- In a PDF with damaged text, a word may stay without highlight. The typing isn't affected.
- Working out paragraphs from a PDF isn't perfect. Expect a wrongly joined paragraph or hyphen now and then.
- Letters that aren't on an English keyboard are filled in for you.

## Build it yourself

```
cmake -S . -B build
cmake --build build --config Release
```

To use Render, copy `novel/latex` to a folder named `latex` beside `ghost_novel.exe` and put [Tectonic](https://github.com/tectonic-typesetting/tectonic) in it. Without it, an installed `xelatex` is used.

```
install.bat, uninstall.bat   one-click install and removal
common/                      shared: the typing screen, saving, Windows parts
notebook/                    Ghost Type
code/                        Ghost Code
novel/                       Ghost Novel, with the LaTeX files and fonts it uses
examples/                    a notebook, a small C++ project and a short story to try
third_party/                 two C++ libraries, as released
cpp-typing-trainer.html      the earlier browser trainer for C++ files
```

## Other people's work in here

- [nlohmann/json](https://github.com/nlohmann/json) and [cpp-httplib](https://github.com/yhirose/cpp-httplib), MIT
- [PDF.js](https://github.com/mozilla/pdf.js), Apache 2.0
- Barlow, JetBrains Mono and EB Garamond fonts, SIL Open Font License
- Dictionary: [WordNet](https://wordnet.princeton.edu) 3.1, WordNet licence in `novel/dictionary`; words it lacks are from Webster's dictionary of 1913, public domain
- `novel/latex/latex-files.zip`: LaTeX and packages from TeX Live 2023, mostly under the LaTeX Project Public License. The licence of each is in the file itself.
