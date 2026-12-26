#!/usr/bin/env python3
"""Writes brand/marks.html: every candidate for the mark at 16, 32, 64 and 200 px and beside the
name, in both themes. marks.png is a picture of it.

  python3 brand/sheet.py
"""

from pathlib import Path

HERE = Path(__file__).resolve().parent
THEMES = [("#ffffff", "#141917", "#0c5f55"), ("#131716", "#f4f6f5", "#7fd1c4")]


def main() -> int:
    marks = sorted(HERE.glob("[a-z]-*.svg"))
    out = ['<!doctype html><meta charset="utf-8"><title>Marks</title><style>'
           "body{margin:0;display:grid;grid-template-columns:1fr 1fr;font:500 14px system-ui}"
           "section{padding:24px}div{display:flex;align-items:center;gap:26px;height:216px}small{width:64px}"
           "b{display:flex;align-items:center;gap:9px;font-size:26px;letter-spacing:-.03em}</style>"]
    for ground, ink, accent in THEMES:
        out.append(f'<section style="background:{ground};color:{ink}">')
        for path in marks:
            svg = path.read_text(encoding="utf-8").strip()

            def at(size: int, colour: str) -> str:
                return svg.replace("<svg ", f'<svg width="{size}" height="{size}" style="color:{colour}" ', 1)

            out.append(f"<div><small>{path.stem}</small>{at(16, ink)}{at(32, ink)}{at(64, ink)}{at(200, accent)}<b>{at(30, accent)}mudskipper</b></div>")
        out.append("</section>")
    (HERE / "marks.html").write_text("\n".join(out) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
