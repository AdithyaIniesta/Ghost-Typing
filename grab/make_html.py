"""Packs grab/ui into one file, ghost_grab.html, that needs no installation.

Run after changing anything in grab/ui:  python grab/make_html.py
"""
import base64
import pathlib
import re

root = pathlib.Path(__file__).resolve().parent.parent
grab, common = root / "grab/ui", root / "common/ui"


def read(name):
    return next(folder / name for folder in (grab, common) if (folder / name).exists()).read_text(encoding="utf-8")


def font(match):
    data = base64.b64encode((common / match[1].lstrip("/")).read_bytes()).decode()
    return f"url(data:font/woff2;base64,{data})"


page = read("grab.html")
page = re.sub(r'<link rel="stylesheet" href="/(.+?)">',
              lambda m: "<style>\n" + re.sub(r"url\((/fonts/.+?)\)", font, read(m[1])) + "</style>", page)
page = re.sub(r'<script src="/(.+?)"></script>', lambda m: "<script>\n" + read(m[1]) + "</script>", page)
(root / "ghost_grab.html").write_text(page, encoding="utf-8", newline="\n")
print("ghost_grab.html", len(page) // 1024, "KB")
