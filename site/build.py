#!/usr/bin/env python3
"""Static documentation site generator for mudskipper (mud).

Uses only the Python 3.11+ standard library. Builds plain HTML and CSS from
docs/ and registry/, generates the library catalog, client-side search index,
llms.txt, llms-full.txt, and sibling Markdown sources, and checks internal
links and `mud` session code blocks.
"""

from __future__ import annotations

import argparse
import functools
import html
from html.parser import HTMLParser
import http.server
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import socketserver
import sys
import tomllib
from typing import Any
from urllib.parse import urlparse

REPO_ROOT = Path(__file__).resolve().parent.parent
DOCS_DIR = REPO_ROOT / "docs"
REGISTRY_DIR = REPO_ROOT / "registry"
RECIPE_SIZE_NOTE = DOCS_DIR / "notes" / "recipe-size.md"
CLI_SOURCE = REPO_ROOT / "src" / "cli" / "cli.cpp"
GITHUB_REPO = "https://github.com/flicksell/mudskipper"

# Ordered user documentation pages: (slug, nav_title, short_description, nav_group)
USER_PAGES: list[tuple[str, str, str, str]] = [
    ("index", "Overview", "What mud is, quick examples for existing CMake and new projects, and guide map", "Guides"),
    ("getting-started", "Getting started", "Install or build mud, create projects, layout conventions, build.cmake, editor setup, completions", "Guides"),
    ("examples", "Examples", "Small complete projects to read and run: tools, servers, windows, tests, code generation, existing CMake", "Guides"),
    ("adopting", "Existing CMake projects", "Build an existing CMake project unchanged, move libraries with mud add, isolate with mud init, FetchContent, and wrapped errors", "Guides"),
    ("dependencies", "Dependencies", "Index names, mud index update, git, archive, and path dependencies, per-system tables, trimming, overrides, mud.lock, mud update", "Guides"),
    ("adding-libraries", "Adding libraries", "Using CMake libraries, options/targets/deps, sources and commands recipes, and mud-package.toml", "Guides"),
    ("contributing-to-index", "Contributing to the index", "Writing and testing library entries in registry/", "Guides"),
    ("manifest", "Manifest (mud.toml)", "Every mud.toml table and key with one-line examples", "Reference"),
    ("commands", "Command reference", "All commands, flags, status lines, exit codes, and environment variables", "Reference"),
    ("platforms", "Platform notes", "macOS, Linux, and Windows behaviour, tool rules, Windows recipes, and current limits", "Reference"),
    ("compilers", "Compilers and platforms", "Which compilers, in which versions, build projects with mud, tested weekly", "Reference"),
    ("troubleshooting", "Troubleshooting", "Real error messages, warnings, and how to fix them", "Reference"),
    ("how-it-works", "How it works", "The per-user store, build isolation, trimming, and leak checks", "Internals"),
    ("for-contributors", "For contributors", "Contracts, measurement notes, tests, and site generator", "Internals"),
]


# ---------------------------------------------------------------------------
# Base URL helper (one variable controls every generated URL)
# ---------------------------------------------------------------------------

class BaseUrl:
    def __init__(self, raw: str) -> None:
        cleaned = raw.strip().rstrip("/")
        self.raw = cleaned
        if not cleaned:
            self.origin = ""
            self.prefix = ""
        elif cleaned.startswith(("http://", "https://")):
            parsed = urlparse(cleaned)
            self.origin = f"{parsed.scheme}://{parsed.netloc}"
            self.prefix = parsed.path.rstrip("/")
        else:
            self.origin = ""
            self.prefix = "/" + cleaned.strip("/") if cleaned.strip("/") else ""

    def href(self, rel_path: str) -> str:
        rel = rel_path.lstrip("/")
        if not rel:
            return f"{self.prefix}/" if self.prefix else "/"
        return f"{self.prefix}/{rel}"

    def absolute(self, rel_path: str) -> str:
        path = self.href(rel_path)
        return f"{self.origin}{path}" if self.origin else path


# ---------------------------------------------------------------------------
# Markdown -> HTML renderer (CommonMark/GFM subset, pure stdlib)
# ---------------------------------------------------------------------------

def slugify(text: str, seen: dict[str, int]) -> str:
    plain = re.sub(r"`([^`]*)`", r"\1", text)
    plain = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", plain)
    plain = re.sub(r"[*_~]", "", plain).strip().lower()
    slug = re.sub(r"[^a-z0-9\s-]", "", plain)
    slug = re.sub(r"[\s-]+", "-", slug).strip("-")
    if not slug:
        slug = "section"
    if slug in seen:
        seen[slug] += 1
        return f"{slug}-{seen[slug]}"
    seen[slug] = 0
    return slug


def strip_markdown(text: str) -> str:
    text = re.sub(r"```.*?```", " ", text, flags=re.S)
    text = re.sub(r"`([^`]*)`", r"\1", text)
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    text = re.sub(r"[#*_~>|]", " ", text)
    return re.sub(r"\s+", " ", text).strip()


class LinkRewriter:
    def __init__(self, base: BaseUrl, source_rel_to_repo: Path, rendered_docs: set[str]) -> None:
        self.base = base
        self.source_dir = source_rel_to_repo.parent
        self.rendered_docs = rendered_docs

    def rewrite_html(self, target: str) -> str:
        target = target.strip()
        if not target or target.startswith(("#", "http://", "https://", "mailto:")):
            return target
        path_part, _, frag = target.partition("#")
        frag_suffix = f"#{frag}" if frag else ""
        resolved = Path(os.path.normpath(str(self.source_dir / path_part)))
        norm = resolved.as_posix()
        while norm.startswith("./"):
            norm = norm[2:]
        norm = norm.lstrip("/")
        if norm in ("registry", "registry/"):
            return self.base.href("libraries.html") + frag_suffix
        if norm.startswith("docs/"):
            inner = norm[len("docs/"):]
            if inner in self.rendered_docs:
                html_path = inner[:-3] + ".html" if inner.endswith(".md") else inner
                return self.base.href(html_path) + frag_suffix
        # Link to a file/dir outside docs/ in the repository
        full = REPO_ROOT / norm
        if full.is_dir():
            return f"{GITHUB_REPO}/tree/main/{norm}{frag_suffix}"
        if full.exists():
            return f"{GITHUB_REPO}/blob/main/{norm}{frag_suffix}"
        return target

    def rewrite_markdown(self, target: str) -> str:
        target = target.strip()
        if not target or target.startswith(("#", "http://", "https://", "mailto:")):
            return target
        path_part, _, frag = target.partition("#")
        frag_suffix = f"#{frag}" if frag else ""
        resolved = Path(os.path.normpath(str(self.source_dir / path_part)))
        norm = resolved.as_posix()
        while norm.startswith("./"):
            norm = norm[2:]
        norm = norm.lstrip("/")
        if norm in ("registry", "registry/"):
            # Compute relative path from current doc inside docs/ to libraries.md
            depth = len(self.source_dir.parts) - 1  # docs/ is depth 0
            prefix = "../" * max(depth, 0)
            return f"{prefix}libraries.md{frag_suffix}"
        if norm.startswith("docs/"):
            return target
        full = REPO_ROOT / norm
        if full.is_dir():
            return f"{GITHUB_REPO}/tree/main/{norm}{frag_suffix}"
        if full.exists():
            return f"{GITHUB_REPO}/blob/main/{norm}{frag_suffix}"
        return target


def parse_inline(text: str, rewriter: LinkRewriter | None = None) -> str:
    out: list[str] = []
    i = 0
    n = len(text)

    while i < n:
        ch = text[i]

        # Backslash escape
        if ch == "\\" and i + 1 < n and text[i + 1] in r"\`*_{}[]()#+-.!|<>~":
            out.append(html.escape(text[i + 1]))
            i += 2
            continue

        # Inline code span (supports multi-backtick spans per CommonMark)
        if ch == "`":
            j = i
            while j < n and text[j] == "`":
                j += 1
            ticks = j - i
            close_pat = "`" * ticks
            pos = j
            found = -1
            while pos < n:
                idx = text.find(close_pat, pos)
                if idx == -1:
                    break
                before_ok = idx == 0 or text[idx - 1] != "`"
                after_ok = idx + ticks == n or text[idx + ticks] != "`"
                if before_ok and after_ok:
                    found = idx
                    break
                pos = idx + 1
            if found != -1:
                content = text[j:found]
                if len(content) >= 2 and content[0] == " " and content[-1] == " " and content.strip():
                    content = content[1:-1]
                out.append(f"<code>{html.escape(content)}</code>")
                i = found + ticks
                continue
            out.append("`" * ticks)
            i = j
            continue

        # Autolink <https://...>
        if ch == "<":
            m = re.match(r"<(https?://[^\s>]+)>", text[i:])
            if m:
                url = m.group(1)
                esc_url = html.escape(url, quote=True)
                out.append(f'<a href="{esc_url}">{html.escape(url)}</a>')
                i += m.end()
                continue

        # Link [label](url "title")
        if ch == "[":
            parsed = _try_parse_link(text, i)
            if parsed is not None:
                label, target, title, end_idx = parsed
                href = rewriter.rewrite_html(target) if rewriter else target
                title_attr = f' title="{html.escape(title, quote=True)}"' if title else ""
                out.append(
                    f'<a href="{html.escape(href, quote=True)}"{title_attr}>'
                    f"{parse_inline(label, rewriter)}</a>"
                )
                i = end_idx
                continue

        # Strong **text**
        if text.startswith("**", i):
            end = _find_delim(text, "**", i + 2)
            if end != -1:
                out.append(f"<strong>{parse_inline(text[i + 2:end], rewriter)}</strong>")
                i = end + 2
                continue

        # Strikethrough ~~text~~
        if text.startswith("~~", i):
            end = _find_delim(text, "~~", i + 2)
            if end != -1:
                out.append(f"<del>{parse_inline(text[i + 2:end], rewriter)}</del>")
                i = end + 2
                continue

        # Emphasis *text*
        if ch == "*" and (i + 1 < n and text[i + 1] != " "):
            end = _find_single_delim(text, "*", i + 1)
            if end != -1:
                out.append(f"<em>{parse_inline(text[i + 1:end], rewriter)}</em>")
                i = end + 1
                continue

        # Emphasis _text_ (only at non-identifier boundaries so CMAKE_CXX_STANDARD stays untouched)
        if ch == "_" and (i == 0 or not text[i - 1].isalnum()) and (i + 1 < n and text[i + 1] != " "):
            end = _find_single_delim(text, "_", i + 1, word_boundary=True)
            if end != -1:
                out.append(f"<em>{parse_inline(text[i + 1:end], rewriter)}</em>")
                i = end + 1
                continue

        out.append(html.escape(ch))
        i += 1

    return "".join(out)


def _find_delim(text: str, delim: str, start: int) -> int:
    i = start
    n = len(text)
    dlen = len(delim)
    while i < n:
        if text[i] == "\\":
            i += 2
            continue
        if text[i] == "`":
            j = i
            while j < n and text[j] == "`":
                j += 1
            ticks = j - i
            idx = text.find("`" * ticks, j)
            i = idx + ticks if idx != -1 else j
            continue
        if text.startswith(delim, i) and i > start and text[i - 1] != " ":
            return i
        i += 1
    return -1


def _find_single_delim(text: str, ch: str, start: int, word_boundary: bool = False) -> int:
    i = start
    n = len(text)
    while i < n:
        if text[i] == "\\":
            i += 2
            continue
        if text[i] == "`":
            j = i
            while j < n and text[j] == "`":
                j += 1
            ticks = j - i
            idx = text.find("`" * ticks, j)
            i = idx + ticks if idx != -1 else j
            continue
        if text[i] == ch and (i + 1 == n or text[i + 1] != ch) and (i == 0 or text[i - 1] != ch):
            if i > start and text[i - 1] != " ":
                if not word_boundary or (i + 1 == n or not text[i + 1].isalnum()):
                    return i
        i += 1
    return -1


def _try_parse_link(text: str, start: int) -> tuple[str, str, str, int] | None:
    n = len(text)
    i = start + 1
    depth = 1
    while i < n and depth > 0:
        if text[i] == "\\":
            i += 2
            continue
        if text[i] == "`":
            j = i
            while j < n and text[j] == "`":
                j += 1
            ticks = j - i
            idx = text.find("`" * ticks, j)
            i = idx + ticks if idx != -1 else j
            continue
        if text[i] == "[":
            depth += 1
        elif text[i] == "]":
            depth -= 1
            if depth == 0:
                break
        i += 1
    if depth != 0 or i + 1 >= n or text[i + 1] != "(":
        return None
    label = text[start + 1:i]
    j = i + 2
    pdepth = 1
    while j < n and pdepth > 0:
        if text[j] == "\\":
            j += 2
            continue
        if text[j] == "(":
            pdepth += 1
        elif text[j] == ")":
            pdepth -= 1
            if pdepth == 0:
                break
        j += 1
    if pdepth != 0:
        return None
    inner = text[i + 2:j].strip()
    title = ""
    tm = re.match(r'^(\S+)\s+"([^"]*)"$', inner)
    if tm:
        target, title = tm.group(1), tm.group(2)
    else:
        target = inner
    if target.startswith("<") and target.endswith(">"):
        target = target[1:-1]
    return label, target, title, j + 1


def split_table_row(line: str) -> list[str]:
    s = line.strip()
    if s.startswith("|"):
        s = s[1:]
    if s.endswith("|") and not s.endswith(r"\|"):
        s = s[:-1]
    cells: list[str] = []
    buf: list[str] = []
    i = 0
    n = len(s)
    while i < n:
        if s[i] == "\\" and i + 1 < n and s[i + 1] == "|":
            buf.append("|")
            i += 2
            continue
        if s[i] == "`":
            j = i
            while j < n and s[j] == "`":
                j += 1
            ticks = j - i
            close_pat = "`" * ticks
            pos = j
            found = -1
            while pos < n:
                idx = s.find(close_pat, pos)
                if idx == -1:
                    break
                if (idx == 0 or s[idx - 1] != "`") and (idx + ticks == n or s[idx + ticks] != "`"):
                    found = idx
                    break
                pos = idx + 1
            if found != -1:
                buf.append(s[i:found + ticks])
                i = found + ticks
                continue
        if s[i] == "|":
            cells.append("".join(buf).strip())
            buf = []
            i += 1
            continue
        buf.append(s[i])
        i += 1
    cells.append("".join(buf).strip())
    return cells


def is_table_sep(line: str) -> list[str] | None:
    if "|" not in line:
        return None
    cells = split_table_row(line)
    if not cells:
        return None
    aligns: list[str] = []
    for c in cells:
        c = c.strip()
        if not re.match(r"^:?-+:?$", c):
            return None
        if c.startswith(":") and c.endswith(":"):
            aligns.append("center")
        elif c.endswith(":"):
            aligns.append("right")
        else:
            aligns.append("left")
    return aligns


def render_code_block(code: str, lang: str) -> str:
    lang_clean = lang.strip().split()[0].lower() if lang.strip() else ""
    cls = f' class="lang-{html.escape(lang_clean)}"' if lang_clean else ""
    label = f'<div class="code-label">{html.escape(lang_clean)}</div>' if lang_clean else ""
    if lang_clean == "mud":
        rendered_lines: list[str] = []
        for raw_line in code.splitlines():
            if raw_line.startswith("$ "):
                rendered_lines.append(
                    f'<span class="mud-prompt">$ </span><span class="mud-cmd">{html.escape(raw_line[2:])}</span>'
                )
            else:
                rendered_lines.append(f'<span class="mud-out">{html.escape(raw_line)}</span>')
        body = "\n".join(rendered_lines)
        return f'<div class="code-block code-mud">{label}<pre><code{cls}>{body}</code></pre></div>'
    return f'<div class="code-block">{label}<pre><code{cls}>{html.escape(code)}</code></pre></div>'


def render_markdown(
    md_text: str,
    rewriter: LinkRewriter | None = None,
) -> tuple[str, list[tuple[int, str, str]], str]:
    """Render Markdown to HTML.

    Returns (html_body, headings [(level, plain_text, slug)], first_h1_title).
    """
    lines = md_text.replace("\r\n", "\n").split("\n")
    headings: list[tuple[int, str, str]] = []
    seen_slugs: dict[str, int] = {}
    body_html = _render_blocks(lines, rewriter, headings, seen_slugs)
    title = next((text for lvl, text, _ in headings if lvl == 1), "mud documentation")
    return body_html, headings, title


def _render_blocks(
    lines: list[str],
    rewriter: LinkRewriter | None,
    headings: list[tuple[int, str, str]],
    seen_slugs: dict[str, int],
) -> str:
    out: list[str] = []
    i = 0
    n = len(lines)

    def is_block_start(idx: int) -> bool:
        line = lines[idx]
        s = line.lstrip(" ")
        if not s:
            return True
        if re.match(r"^(`{3,}|~{3,})", s):
            return True
        if re.match(r"^#{1,6}(\s|$)", s):
            return True
        if re.match(r"^(---+|___+|\*\*\*+)\s*$", s):
            return True
        if s.startswith(">"):
            return True
        if re.match(r"^[-*+]\s+", s) or re.match(r"^\d+\.\s+", s):
            return True
        if idx + 1 < n and "|" in line and is_table_sep(lines[idx + 1]) is not None:
            return True
        return False

    while i < n:
        line = lines[i]
        stripped = line.lstrip(" ")

        # Blank line
        if not stripped:
            i += 1
            continue

        # Fenced code block
        fm = re.match(r"^(`{3,}|~{3,})(.*)$", stripped)
        if fm:
            fence_char = fm.group(1)[0]
            fence_len = len(fm.group(1))
            lang = fm.group(2).strip()
            code_lines: list[str] = []
            i += 1
            while i < n:
                if re.match(rf"^\s*{re.escape(fence_char)}{{{fence_len},}}\s*$", lines[i]):
                    i += 1
                    break
                code_lines.append(lines[i])
                i += 1
            out.append(render_code_block("\n".join(code_lines), lang))
            continue

        # ATX heading
        hm = re.match(r"^(#{1,6})\s+(.*?)(?:\s+#+)?\s*$", stripped)
        if hm:
            level = len(hm.group(1))
            raw_heading = hm.group(2).strip()
            slug = slugify(raw_heading, seen_slugs)
            plain = strip_markdown(raw_heading)
            headings.append((level, plain, slug))
            anchor = (
                f' <a class="heading-anchor" href="#{slug}" aria-label="Link to section">#</a>'
                if level >= 2
                else ""
            )
            out.append(f'<h{level} id="{slug}">{parse_inline(raw_heading, rewriter)}{anchor}</h{level}>')
            i += 1
            continue

        # Horizontal rule
        if re.match(r"^(---+|___+|\*\*\*+)\s*$", stripped):
            out.append("<hr>")
            i += 1
            continue

        # Table
        if i + 1 < n and "|" in line:
            aligns = is_table_sep(lines[i + 1])
            if aligns is not None:
                headers = split_table_row(line)
                i += 2
                rows: list[list[str]] = []
                while i < n and lines[i].strip() and "|" in lines[i]:
                    rows.append(split_table_row(lines[i]))
                    i += 1
                tbl = ['<div class="table-wrap"><table><thead><tr>']
                for idx_c, cell in enumerate(headers):
                    align = aligns[idx_c] if idx_c < len(aligns) else "left"
                    style = f' style="text-align:{align}"' if align != "left" else ""
                    tbl.append(f"<th{style}>{parse_inline(cell, rewriter)}</th>")
                tbl.append("</tr></thead><tbody>")
                for row in rows:
                    tbl.append("<tr>")
                    for idx_c in range(len(headers)):
                        cell = row[idx_c] if idx_c < len(row) else ""
                        align = aligns[idx_c] if idx_c < len(aligns) else "left"
                        style = f' style="text-align:{align}"' if align != "left" else ""
                        tbl.append(f"<td{style}>{parse_inline(cell, rewriter)}</td>")
                    tbl.append("</tr>")
                tbl.append("</tbody></table></div>")
                out.append("".join(tbl))
                continue

        # Blockquote
        if stripped.startswith(">"):
            bq_lines: list[str] = []
            while i < n and lines[i].lstrip(" ").startswith(">"):
                s = lines[i].lstrip(" ")[1:]
                if s.startswith(" "):
                    s = s[1:]
                bq_lines.append(s)
                i += 1
            inner = _render_blocks(bq_lines, rewriter, headings, seen_slugs)
            out.append(f"<blockquote>{inner}</blockquote>")
            continue

        # Lists (unordered or ordered)
        lm = re.match(r"^(\s*)([-*+]|\d+\.)\s+(.*)$", line)
        if lm:
            base_indent = len(lm.group(1))
            ordered = lm.group(2).endswith(".")
            tag = "ol" if ordered else "ul"
            start_attr = ""
            if ordered:
                start_num = int(lm.group(2)[:-1])
                if start_num != 1:
                    start_attr = f' start="{start_num}"'
            items: list[list[str]] = []
            while i < n:
                m_item = re.match(r"^(\s*)([-*+]|\d+\.)\s+(.*)$", lines[i])
                if not m_item:
                    break
                ind = len(m_item.group(1))
                is_ord = m_item.group(2).endswith(".")
                if ind != base_indent or is_ord != ordered:
                    break
                content_indent = ind + len(m_item.group(2)) + 1
                item_lines = [m_item.group(3)]
                i += 1
                in_fence = False
                fence_end_re = None
                while i < n:
                    cur = lines[i]
                    if in_fence:
                        de = cur[min(content_indent, len(cur) - len(cur.lstrip(" "))):]
                        item_lines.append(de)
                        if fence_end_re and fence_end_re.match(cur):
                            in_fence = False
                        i += 1
                        continue
                    if not cur.strip():
                        # Look ahead: does the list item continue indented?
                        j = i + 1
                        while j < n and not lines[j].strip():
                            j += 1
                        if j < n:
                            next_indent = len(lines[j]) - len(lines[j].lstrip(" "))
                            next_is_sibling = re.match(r"^(\s*)([-*+]|\d+\.)\s+", lines[j])
                            if next_indent > base_indent and not (
                                next_is_sibling and next_indent == base_indent
                            ):
                                item_lines.append("")
                                i += 1
                                continue
                        i += 1
                        break
                    cur_indent = len(cur) - len(cur.lstrip(" "))
                    if cur_indent > base_indent:
                        de = cur[min(content_indent, cur_indent):]
                        item_lines.append(de)
                        fm_in = re.match(r"^(`{3,}|~{3,})", de.lstrip(" "))
                        if fm_in:
                            in_fence = True
                            fc = fm_in.group(1)[0]
                            fl = len(fm_in.group(1))
                            fence_end_re = re.compile(rf"^\s*{re.escape(fc)}{{{fl},}}\s*$")
                        i += 1
                        continue
                    # Plain wrapped continuation line for same item
                    if not is_block_start(i):
                        item_lines.append(cur.strip())
                        i += 1
                        continue
                    break
                items.append(item_lines)
            li_html: list[str] = []
            for item_lines in items:
                has_block = any(
                    not l.strip()
                    or re.match(r"^\s*([-*+]|\d+\.)\s+", l)
                    or re.match(r"^\s*(`{3,}|~{3,}|>|\|)", l)
                    for l in item_lines[1:]
                )
                if has_block:
                    rendered = _render_blocks(item_lines, rewriter, headings, seen_slugs)
                else:
                    rendered = parse_inline(" ".join(l.strip() for l in item_lines), rewriter)
                li_html.append(f"<li>{rendered}</li>")
            out.append(f"<{tag}{start_attr}>{''.join(li_html)}</{tag}>")
            continue

        # Paragraph
        para_lines = [line.strip()]
        i += 1
        while i < n and not is_block_start(i):
            para_lines.append(lines[i].strip())
            i += 1
        out.append(f"<p>{parse_inline(' '.join(para_lines), rewriter)}</p>")

    return "\n".join(out)


def rewrite_markdown_links(md_text: str, rewriter: LinkRewriter) -> str:
    """Rewrite links inside emitted .md files while keeping code blocks untouched."""
    out_lines: list[str] = []
    in_fence = False
    fence_re: re.Pattern[str] | None = None
    for line in md_text.replace("\r\n", "\n").split("\n"):
        if not in_fence:
            fm = re.match(r"^\s*(`{3,}|~{3,})", line)
            if fm:
                in_fence = True
                fc = fm.group(1)[0]
                fl = len(fm.group(1))
                fence_re = re.compile(rf"^\s*{re.escape(fc)}{{{fl},}}\s*$")
                out_lines.append(line)
                continue
            out_lines.append(_rewrite_md_line(line, rewriter))
        else:
            out_lines.append(line)
            if fence_re and fence_re.match(line):
                in_fence = False
    return "\n".join(out_lines)


def _rewrite_md_line(line: str, rewriter: LinkRewriter) -> str:
    out: list[str] = []
    i = 0
    n = len(line)
    while i < n:
        if line[i] == "`":
            j = i
            while j < n and line[j] == "`":
                j += 1
            ticks = j - i
            idx = line.find("`" * ticks, j)
            if idx != -1:
                out.append(line[i:idx + ticks])
                i = idx + ticks
                continue
        if line[i] == "[":
            parsed = _try_parse_link(line, i)
            if parsed is not None:
                label, target, title, end_idx = parsed
                new_target = rewriter.rewrite_markdown(target)
                title_part = f' "{title}"' if title else ""
                out.append(f"[{label}]({new_target}{title_part})")
                i = end_idx
                continue
        out.append(line[i])
        i += 1
    return "".join(out)


# ---------------------------------------------------------------------------
# Registry + recipe-size.md parser
# ---------------------------------------------------------------------------

def parse_recipe_size_status() -> dict[str, dict[str, dict[str, str]]]:
    """Parse docs/notes/recipe-size.md section (a) table for Windows/Linux/macOS status."""
    text = RECIPE_SIZE_NOTE.read_text(encoding="utf-8")
    marker = "## (a) Table: with the index entry, per library"
    idx = text.find(marker)
    if idx == -1:
        raise RuntimeError(f"Could not find section (a) table in {RECIPE_SIZE_NOTE}")
    section = text[idx:]
    results: dict[str, dict[str, dict[str, str]]] = {}

    def classify(cell: str) -> dict[str, str]:
        c = cell.strip()
        if c.startswith("pass"):
            return {"state": "pass", "label": "pass", "detail": c}
        if "not on Windows" in c:
            return {"state": "na", "label": "n/a", "detail": c}
        return {"state": "fail", "label": "fail", "detail": c}

    for line in section.splitlines():
        if not line.startswith("|"):
            continue
        cols = split_table_row(line)
        if len(cols) < 6 or not cols[0].isdigit():
            continue
        name = cols[1]
        results[name] = {
            "windows": classify(cols[3]),
            "linux": classify(cols[4]),
            "macos": classify(cols[5]),
        }
    return results


def load_registry_entries() -> list[dict[str, Any]]:
    status_map = parse_recipe_size_status()
    entries: list[dict[str, Any]] = []
    for path in sorted(REGISTRY_DIR.glob("*.toml")):
        raw = path.read_text(encoding="utf-8")
        data = tomllib.loads(raw)
        name = data["name"]
        source_url = data.get("git") or data.get("url") or ""
        source_kind = "git" if "git" in data else "url"
        build_kind = data.get("build", "cmake")
        find_names = data.get("find", [])
        systems = status_map.get(
            name,
            {
                "macos": {"state": "na", "label": "—", "detail": "not measured"},
                "linux": {"state": "na", "label": "—", "detail": "not measured"},
                "windows": {"state": "na", "label": "—", "detail": "not measured"},
            },
        )
        entries.append(
            {
                "name": name,
                "version": str(data.get("version", "")),
                "source_url": source_url,
                "source_kind": source_kind,
                "tag": str(data.get("tag", "")),
                "build": build_kind,
                "find": find_names,
                "raw": raw.rstrip("\n"),
                "systems": systems,
            }
        )
    return entries


def shorten_url(url: str) -> str:
    s = re.sub(r"^https?://", "", url)
    s = s.removesuffix(".git")
    if len(s) > 48:
        return s[:45] + "..."
    return s


def build_libraries_html(entries: list[dict[str, Any]], base: BaseUrl) -> str:
    total = len(entries)
    by_build = {
        k: sum(1 for e in entries if e["build"] == k) for k in ("cmake", "sources", "commands")
    }
    measured = sum(1 for e in entries if e["systems"]["macos"]["label"] != "—")
    mac_pass = sum(1 for e in entries if e["systems"]["macos"]["state"] == "pass")
    lin_pass = sum(1 for e in entries if e["systems"]["linux"]["state"] == "pass")
    win_pass = sum(1 for e in entries if e["systems"]["windows"]["state"] == "pass")
    all_pass = sum(
        1
        for e in entries
        if all(e["systems"][s]["state"] == "pass" for s in ("macos", "linux", "windows"))
    )

    parts = [
        '<h1 id="library-index">Library index</h1>',
        (
            f"<p>Every library in <code>registry/</code>: "
            f"<strong>{total}</strong> entries ({by_build['cmake']} CMake, "
            f"{by_build['sources']} <code>sources</code>, {by_build['commands']} <code>commands</code>). "
            f"Per-entry badges below come from the {measured}-entry table in "
            f'<a href="{html.escape(base.href("notes/recipe-size.html"))}">docs/notes/recipe-size.md</a> '
            f"({mac_pass}/{measured} macOS, {lin_pass}/{measured} minimal Linux x86-64, "
            f"{win_pass}/{measured} Windows MSVC, {all_pass}/{measured} all three; entries added later show &mdash;). "
            f"A later 193-entry sweep in "
            f'<a href="{html.escape(base.href("notes/m2-windows.html"))}">docs/notes/m2-windows.md</a> '
            f"(with Windows <code>commands</code> recipes) passed 191/193 on Linux, 188/193 on macOS, and 171/193 on Windows.</p>"
        ),
        """
<div class="lib-controls" role="search" aria-label="Filter libraries">
  <input id="lib-filter" type="search" placeholder="Filter by name, find name, URL, or TOML..." autocomplete="off">
  <select id="lib-build" aria-label="Filter by build kind">
    <option value="">All build kinds</option>
    <option value="cmake">cmake</option>
    <option value="sources">sources</option>
    <option value="commands">commands</option>
  </select>
  <select id="lib-system" aria-label="Filter by system status">
    <option value="">All systems</option>
    <option value="all3">Passes on all 3</option>
    <option value="macos">Passes on macOS</option>
    <option value="linux">Passes on Linux</option>
    <option value="windows">Passes on Windows</option>
  </select>
  <span id="lib-count" class="lib-count">Showing {total} of {total}</span>
</div>
""".format(total=total),
        '<div id="lib-list" class="lib-list">',
    ]

    for e in entries:
        name = e["name"]
        esc_name = html.escape(name)
        ver = html.escape(e["version"])
        build = e["build"]
        url = e["source_url"]
        find_text = (
            f' <span class="lib-find">find: {html.escape(", ".join(e["find"]))}</span>'
            if e["find"]
            else ""
        )
        mac = e["systems"]["macos"]
        lin = e["systems"]["linux"]
        win = e["systems"]["windows"]
        search_blob = re.sub(
            r"\s+",
            " ",
            " ".join([name, e["version"], build, " ".join(e["find"]), url, e["raw"]]),
        ).strip().lower()

        def badge(sys_label: str, info: dict[str, str]) -> str:
            st = info["state"]
            tip = html.escape(info["detail"], quote=True)
            return f'<span class="badge badge-{st}" title="{tip}">{sys_label}: {html.escape(info["label"])}</span>'

        parts.append(
            f'<article class="lib-card" id="lib-{esc_name}" '
            f'data-build="{html.escape(build)}" '
            f'data-macos="{mac["state"]}" data-linux="{lin["state"]}" data-windows="{win["state"]}" '
            f'data-search="{html.escape(search_blob, quote=True)}">'
            f'<div class="lib-head">'
            f'<div class="lib-title">'
            f'<strong>{esc_name}</strong> <span class="lib-ver">{ver}</span>'
            f' <span class="badge badge-build">{html.escape(build)}</span>'
            f"{find_text}"
            f"</div>"
            f'<div class="lib-systems">'
            f"{badge('macOS', mac)} {badge('Linux', lin)} {badge('Windows', win)}"
            f"</div>"
            f"</div>"
            f'<div class="lib-meta">'
            f'<code>mud add {esc_name}</code>'
            f' &middot; <a href="{html.escape(url, quote=True)}">{html.escape(shorten_url(url))}</a>'
            f"</div>"
            f'<details class="lib-toml"><summary>Entry TOML (<code>registry/{esc_name}.toml</code>)</summary>'
            f'<pre><code class="lang-toml">{html.escape(e["raw"])}</code></pre>'
            f"</details>"
            f"</article>"
        )

    parts.append("</div>")
    return "\n".join(parts)


def build_libraries_markdown(entries: list[dict[str, Any]]) -> str:
    total = len(entries)
    measured = sum(1 for e in entries if e["systems"]["macos"]["label"] != "—")
    lines = [
        "# Library index",
        "",
        (
            f"All {total} entries in `registry/`. Per-entry status columns come from the "
            f"{measured}-entry table in `docs/notes/recipe-size.md` (later entries show `—`); "
            f"a later 193-entry sweep in `docs/notes/m2-windows.md` passed 191/193 on Linux, "
            f"188/193 on macOS, and 171/193 on Windows."
        ),
        "",
        "| Name | Version | Build | macOS | Linux | Windows | Source |",
        "|---|---|---|---|---|---|---|",
    ]
    for e in entries:
        mac = e["systems"]["macos"]["label"]
        lin = e["systems"]["linux"]["label"]
        win = e["systems"]["windows"]["label"]
        url = e["source_url"]
        lines.append(
            f"| `{e['name']}` | {e['version']} | `{e['build']}` | {mac} | {lin} | {win} | [{shorten_url(url)}]({url}) |"
        )
    lines.append("")
    lines.append("## Entries")
    lines.append("")
    for e in entries:
        lines.append(f"### `{e['name']}` ({e['version']})")
        lines.append("")
        lines.append("```toml")
        lines.append(e["raw"])
        lines.append("```")
        lines.append("")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# Search index builder
# ---------------------------------------------------------------------------

def extract_search_sections(md_text: str, page_title: str, page_url: str) -> list[dict[str, str]]:
    records: list[dict[str, str]] = []
    seen_slugs: dict[str, int] = {}
    current_heading = page_title
    current_slug = ""
    buf: list[str] = []
    in_fence = False

    def flush() -> None:
        text = strip_markdown("\n".join(buf))
        if not text and current_heading == page_title:
            return
        url = f"{page_url}#{current_slug}" if current_slug else page_url
        records.append(
            {
                "title": page_title,
                "section": current_heading,
                "url": url,
                "text": text[:600],
            }
        )

    for line in md_text.replace("\r\n", "\n").split("\n"):
        if re.match(r"^\s*(`{3,}|~{3,})", line):
            in_fence = not in_fence
            continue
        if not in_fence:
            hm = re.match(r"^(#{1,3})\s+(.*?)(?:\s+#+)?\s*$", line.lstrip(" "))
            if hm:
                level = len(hm.group(1))
                raw_h = hm.group(2).strip()
                slug = slugify(raw_h, seen_slugs)
                if level == 1:
                    current_heading = strip_markdown(raw_h)
                    current_slug = ""
                else:
                    flush()
                    buf = []
                    current_heading = strip_markdown(raw_h)
                    current_slug = slug
                continue
        buf.append(line)
    flush()
    return records


# ---------------------------------------------------------------------------
# HTML layout, CSS, and client-side JS
# ---------------------------------------------------------------------------

SITE_CSS = """\
:root {
  --bg: #ffffff;
  --bg-subtle: #f6f7f9;
  --bg-code: #f3f4f6;
  --fg: #181a1f;
  --fg-muted: #525866;
  --border: #dfe3e8;
  --accent: #0b5cab;
  --accent-bg: #edf4fc;
  --ok-fg: #116329;
  --ok-bg: #e6f6ea;
  --fail-fg: #a40e26;
  --fail-bg: #fdecef;
  --na-fg: #57606a;
  --na-bg: #eef1f4;
  --font-sans: system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
  --font-mono: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, "Liberation Mono", monospace;
}

@media (prefers-color-scheme: dark) {
  :root {
    --bg: #111317;
    --bg-subtle: #181b21;
    --bg-code: #1b1f27;
    --fg: #e6e8ec;
    --fg-muted: #9aa2b1;
    --border: #2a2f3a;
    --accent: #6cb4ff;
    --accent-bg: #182638;
    --ok-fg: #7ee787;
    --ok-bg: #12291a;
    --fail-fg: #ff8b94;
    --fail-bg: #32161b;
    --na-fg: #9aa2b1;
    --na-bg: #222630;
  }
}

* { box-sizing: border-box; }

html {
  font-family: var(--font-sans);
  font-size: 16px;
  line-height: 1.6;
  color: var(--fg);
  background: var(--bg);
  -webkit-text-size-adjust: 100%;
}

body {
  margin: 0;
  min-height: 100vh;
}

a {
  color: var(--accent);
  text-decoration: none;
}

a:hover {
  text-decoration: underline;
}

.layout {
  display: grid;
  grid-template-columns: 260px minmax(0, 1fr);
  max-width: 1220px;
  margin: 0 auto;
  min-height: 100vh;
}

.sidebar {
  border-right: 1px solid var(--border);
  background: var(--bg-subtle);
  padding: 1.25rem 1rem 2rem;
  position: sticky;
  top: 0;
  height: 100vh;
  overflow-y: auto;
}

.brand {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: 0.5rem;
  margin-bottom: 0.9rem;
}

.brand a {
  font-family: var(--font-mono);
  font-size: 1.1rem;
  font-weight: 700;
  color: var(--fg);
}

.brand-sub {
  font-size: 0.8rem;
  color: var(--fg-muted);
}

.search-wrap {
  position: relative;
  margin-bottom: 1rem;
}

.search-wrap input {
  width: 100%;
  padding: 0.45rem 0.6rem;
  font: inherit;
  font-size: 0.88rem;
  color: var(--fg);
  background: var(--bg);
  border: 1px solid var(--border);
  border-radius: 5px;
}

.search-wrap input:focus {
  outline: 2px solid var(--accent);
  outline-offset: -1px;
}

.search-results {
  position: absolute;
  left: 0;
  right: 0;
  top: calc(100% + 4px);
  background: var(--bg);
  border: 1px solid var(--border);
  border-radius: 6px;
  box-shadow: 0 8px 24px rgba(0, 0, 0, 0.16);
  max-height: 60vh;
  overflow-y: auto;
  z-index: 50;
  display: none;
}

.search-results.open { display: block; }

.search-item {
  display: block;
  padding: 0.5rem 0.65rem;
  border-bottom: 1px solid var(--border);
  color: var(--fg);
}

.search-item:last-child { border-bottom: 0; }
.search-item:hover { background: var(--accent-bg); text-decoration: none; }

.search-item-title {
  font-size: 0.85rem;
  font-weight: 600;
}

.search-item-section {
  font-size: 0.78rem;
  color: var(--accent);
}

.search-item-snippet {
  font-size: 0.78rem;
  color: var(--fg-muted);
  margin-top: 0.15rem;
}

.search-empty {
  padding: 0.65rem;
  font-size: 0.85rem;
  color: var(--fg-muted);
}

.nav-group {
  margin: 0.9rem 0 0.35rem;
  font-size: 0.74rem;
  font-weight: 700;
  text-transform: uppercase;
  letter-spacing: 0.05em;
  color: var(--fg-muted);
}

.nav-list {
  list-style: none;
  margin: 0;
  padding: 0;
}

.nav-list li { margin: 0.1rem 0; }

.nav-list a {
  display: block;
  padding: 0.28rem 0.5rem;
  border-radius: 4px;
  font-size: 0.9rem;
  color: var(--fg);
}

.nav-list a:hover {
  background: var(--border);
  text-decoration: none;
}

.nav-list a.active {
  background: var(--accent-bg);
  color: var(--accent);
  font-weight: 600;
}

.mobile-nav {
  display: none;
  border-bottom: 1px solid var(--border);
  background: var(--bg-subtle);
  padding: 0.75rem 1rem;
}

.mobile-nav summary {
  cursor: pointer;
  font-weight: 600;
  font-size: 0.95rem;
}

.content {
  padding: 2rem 2.5rem 4rem;
  max-width: 860px;
  width: 100%;
}

.page-bar {
  display: flex;
  justify-content: space-between;
  align-items: center;
  flex-wrap: wrap;
  gap: 0.5rem;
  font-size: 0.82rem;
  color: var(--fg-muted);
  border-bottom: 1px solid var(--border);
  padding-bottom: 0.5rem;
  margin-bottom: 1.25rem;
}

.page-bar a { color: var(--fg-muted); }
.page-bar a:hover { color: var(--accent); }

.toc {
  background: var(--bg-subtle);
  border: 1px solid var(--border);
  border-radius: 6px;
  padding: 0.75rem 1rem;
  margin: 1rem 0 1.5rem;
  font-size: 0.88rem;
}

.toc-title {
  font-weight: 600;
  font-size: 0.8rem;
  text-transform: uppercase;
  letter-spacing: 0.04em;
  color: var(--fg-muted);
  margin-bottom: 0.35rem;
}

.toc ul {
  margin: 0;
  padding-left: 1.1rem;
}

.toc li { margin: 0.15rem 0; }

h1, h2, h3, h4 {
  line-height: 1.25;
  margin-top: 1.75rem;
  margin-bottom: 0.65rem;
  font-weight: 650;
}

h1 { font-size: 1.9rem; margin-top: 0; }
h2 { font-size: 1.35rem; padding-bottom: 0.25rem; border-bottom: 1px solid var(--border); }
h3 { font-size: 1.08rem; }

.heading-anchor {
  opacity: 0;
  font-weight: 400;
  margin-left: 0.2rem;
  color: var(--fg-muted);
}

h2:hover .heading-anchor,
h3:hover .heading-anchor,
h4:hover .heading-anchor,
.heading-anchor:focus {
  opacity: 1;
}

p, ul, ol, blockquote, .code-block, .table-wrap {
  margin: 0 0 1rem;
}

ul, ol { padding-left: 1.5rem; }
li { margin: 0.25rem 0; }

hr {
  border: 0;
  border-top: 1px solid var(--border);
  margin: 1.75rem 0;
}

blockquote {
  border-left: 3px solid var(--accent);
  background: var(--bg-subtle);
  padding: 0.6rem 1rem;
  color: var(--fg-muted);
}

blockquote > :last-child { margin-bottom: 0; }

code {
  font-family: var(--font-mono);
  font-size: 0.87em;
  background: var(--bg-code);
  padding: 0.12em 0.35em;
  border-radius: 4px;
}

.code-block {
  background: var(--bg-code);
  border: 1px solid var(--border);
  border-radius: 6px;
  overflow: hidden;
}

.code-label {
  font-family: var(--font-mono);
  font-size: 0.72rem;
  color: var(--fg-muted);
  padding: 0.22rem 0.75rem;
  border-bottom: 1px solid var(--border);
  background: var(--bg-subtle);
}

pre {
  margin: 0;
  padding: 0.8rem 0.95rem;
  overflow-x: auto;
  font-family: var(--font-mono);
  font-size: 0.84rem;
  line-height: 1.5;
}

pre code {
  background: transparent;
  padding: 0;
  border-radius: 0;
  font-size: inherit;
}

.mud-prompt { color: var(--fg-muted); user-select: none; }
.mud-cmd { font-weight: 600; color: var(--fg); }
.mud-out { color: var(--fg-muted); }

.table-wrap {
  overflow-x: auto;
  -webkit-overflow-scrolling: touch;
}

table {
  width: 100%;
  border-collapse: collapse;
  font-size: 0.9rem;
}

th, td {
  border: 1px solid var(--border);
  padding: 0.45rem 0.65rem;
  vertical-align: top;
  text-align: left;
}

th {
  background: var(--bg-subtle);
  font-weight: 600;
}

/* Library index page */
.lib-controls {
  display: flex;
  flex-wrap: wrap;
  gap: 0.5rem;
  align-items: center;
  margin: 1rem 0 1.25rem;
}

.lib-controls input {
  flex: 1 1 220px;
  padding: 0.48rem 0.65rem;
  font: inherit;
  font-size: 0.9rem;
  color: var(--fg);
  background: var(--bg);
  border: 1px solid var(--border);
  border-radius: 5px;
}

.lib-controls select {
  padding: 0.48rem 0.6rem;
  font: inherit;
  font-size: 0.88rem;
  color: var(--fg);
  background: var(--bg);
  border: 1px solid var(--border);
  border-radius: 5px;
}

.lib-count {
  font-size: 0.85rem;
  color: var(--fg-muted);
  white-space: nowrap;
}

.lib-card {
  border: 1px solid var(--border);
  border-radius: 6px;
  padding: 0.75rem 0.95rem;
  margin-bottom: 0.65rem;
  background: var(--bg);
}

.lib-card[hidden] { display: none; }

.lib-head {
  display: flex;
  justify-content: space-between;
  align-items: baseline;
  flex-wrap: wrap;
  gap: 0.4rem 0.8rem;
}

.lib-title { font-size: 0.98rem; }
.lib-ver { font-family: var(--font-mono); font-size: 0.85rem; color: var(--fg-muted); }
.lib-find { font-size: 0.82rem; color: var(--fg-muted); }

.lib-systems {
  display: flex;
  flex-wrap: wrap;
  gap: 0.3rem;
}

.badge {
  display: inline-block;
  font-family: var(--font-mono);
  font-size: 0.74rem;
  padding: 0.1rem 0.42rem;
  border-radius: 4px;
  border: 1px solid transparent;
}

.badge-build { background: var(--bg-subtle); color: var(--fg-muted); border-color: var(--border); }
.badge-pass { background: var(--ok-bg); color: var(--ok-fg); }
.badge-fail { background: var(--fail-bg); color: var(--fail-fg); }
.badge-na { background: var(--na-bg); color: var(--na-fg); }

.lib-meta {
  font-size: 0.84rem;
  color: var(--fg-muted);
  margin-top: 0.3rem;
}

.lib-toml {
  margin-top: 0.45rem;
  font-size: 0.85rem;
}

.lib-toml summary {
  cursor: pointer;
  color: var(--accent);
}

.lib-toml pre {
  margin-top: 0.45rem;
  background: var(--bg-code);
  border: 1px solid var(--border);
  border-radius: 5px;
}

footer.site-footer {
  margin-top: 3rem;
  padding-top: 1rem;
  border-top: 1px solid var(--border);
  font-size: 0.82rem;
  color: var(--fg-muted);
  display: flex;
  flex-wrap: wrap;
  gap: 0.5rem 1.25rem;
}

@media (max-width: 840px) {
  .layout { display: block; }
  .sidebar { display: none; }
  .mobile-nav { display: block; }
  .content { padding: 1.25rem 1rem 3rem; }
  h1 { font-size: 1.55rem; }
}
"""

SITE_JS = """\
(function () {
  var root = document.documentElement.dataset.basePrefix || "";
  var searchIndex = null;
  var loading = null;

  function loadIndex() {
    if (searchIndex) return Promise.resolve(searchIndex);
    if (!loading) {
      loading = fetch(root + "/search.json")
        .then(function (r) { return r.json(); })
        .then(function (data) { searchIndex = data; return data; })
        .catch(function () { searchIndex = []; return []; });
    }
    return loading;
  }

  function escapeHtml(s) {
    return s.replace(/[&<>"']/g, function (c) {
      return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c];
    });
  }

  function snippet(text, terms) {
    if (!text) return "";
    var low = text.toLowerCase();
    var pos = -1;
    for (var i = 0; i < terms.length; i++) {
      var idx = low.indexOf(terms[i]);
      if (idx !== -1 && (pos === -1 || idx < pos)) pos = idx;
    }
    var start = Math.max(0, pos - 40);
    var out = text.slice(start, start + 140).trim();
    if (start > 0) out = "..." + out;
    if (start + 140 < text.length) out = out + "...";
    return escapeHtml(out);
  }

  function setupSearch(input, box) {
    if (!input || !box) return;
    function render(query) {
      var terms = query.trim().toLowerCase().split(/\\s+/).filter(Boolean);
      if (!terms.length) {
        box.classList.remove("open");
        box.innerHTML = "";
        return;
      }
      loadIndex().then(function (items) {
        var scored = [];
        for (var i = 0; i < items.length; i++) {
          var it = items[i];
          var t = (it.title || "").toLowerCase();
          var s = (it.section || "").toLowerCase();
          var b = (it.text || "").toLowerCase();
          var all = t + " " + s + " " + b;
          var ok = true;
          var score = 0;
          for (var k = 0; k < terms.length; k++) {
            var term = terms[k];
            if (all.indexOf(term) === -1) { ok = false; break; }
            if (t.indexOf(term) !== -1) score += 10;
            if (s.indexOf(term) !== -1) score += 6;
            if (b.indexOf(term) !== -1) score += 2;
          }
          if (ok) scored.push({ score: score, item: it });
        }
        scored.sort(function (a, b) { return b.score - a.score; });
        var top = scored.slice(0, 12);
        if (!top.length) {
          box.innerHTML = '<div class="search-empty">No matching sections.</div>';
        } else {
          box.innerHTML = top.map(function (entry) {
            var it = entry.item;
            var href = root + "/" + it.url.replace(/^\\//, "");
            return '<a class="search-item" href="' + escapeHtml(href) + '">' +
              '<div class="search-item-title">' + escapeHtml(it.title) + '</div>' +
              (it.section && it.section !== it.title
                ? '<div class="search-item-section">' + escapeHtml(it.section) + '</div>' : '') +
              '<div class="search-item-snippet">' + snippet(it.text, terms) + '</div></a>';
          }).join("");
        }
        box.classList.add("open");
      });
    }
    input.addEventListener("focus", function () { loadIndex(); });
    input.addEventListener("input", function () { render(input.value); });
    input.addEventListener("keydown", function (ev) {
      if (ev.key === "Escape") { box.classList.remove("open"); input.blur(); }
    });
    document.addEventListener("click", function (ev) {
      if (!box.contains(ev.target) && ev.target !== input) box.classList.remove("open");
    });
  }

  document.querySelectorAll(".search-wrap").forEach(function (wrap) {
    setupSearch(wrap.querySelector("input"), wrap.querySelector(".search-results"));
  });

  document.addEventListener("keydown", function (ev) {
    if (ev.key === "/" && !/INPUT|TEXTAREA|SELECT/.test(document.activeElement.tagName)) {
      var inp = document.querySelector(".sidebar .search-wrap input");
      if (inp && inp.offsetParent !== null) {
        ev.preventDefault();
        inp.focus();
      }
    }
  });

  // Library catalog filter
  var libFilter = document.getElementById("lib-filter");
  var libBuild = document.getElementById("lib-build");
  var libSystem = document.getElementById("lib-system");
  var libCount = document.getElementById("lib-count");
  var libList = document.getElementById("lib-list");
  if (libFilter && libList) {
    var cards = Array.prototype.slice.call(libList.querySelectorAll(".lib-card"));
    function applyLibFilter() {
      var terms = libFilter.value.trim().toLowerCase().split(/\\s+/).filter(Boolean);
      var build = libBuild ? libBuild.value : "";
      var sys = libSystem ? libSystem.value : "";
      var shown = 0;
      for (var i = 0; i < cards.length; i++) {
        var c = cards[i];
        var ok = true;
        if (build && c.dataset.build !== build) ok = false;
        if (ok && sys === "all3") {
          ok = c.dataset.macos === "pass" && c.dataset.linux === "pass" && c.dataset.windows === "pass";
        } else if (ok && sys) {
          ok = c.dataset[sys] === "pass";
        }
        if (ok && terms.length) {
          var hay = c.dataset.search || "";
          for (var k = 0; k < terms.length; k++) {
            if (hay.indexOf(terms[k]) === -1) { ok = false; break; }
          }
        }
        c.hidden = !ok;
        if (ok) shown++;
      }
      if (libCount) libCount.textContent = "Showing " + shown + " of " + cards.length;
    }
    libFilter.addEventListener("input", applyLibFilter);
    if (libBuild) libBuild.addEventListener("change", applyLibFilter);
    if (libSystem) libSystem.addEventListener("change", applyLibFilter);
  }
})();
"""


def build_nav_html(base: BaseUrl, current_html_path: str) -> str:
    groups: list[tuple[str, list[tuple[str, str]]]] = [
        ("Guides", []),
        ("Reference", []),
        ("Internals", []),
    ]
    group_map = {name: items for name, items in groups}
    for slug, title, _, grp in USER_PAGES:
        href_rel = "index.html" if slug == "index" else f"{slug}.html"
        group_map[grp].append((title, href_rel))
    # Insert Library index right under Reference after Command reference
    ref_items = group_map["Reference"]
    insert_at = next((idx + 1 for idx, (_, p) in enumerate(ref_items) if p == "commands.html"), len(ref_items))
    ref_items.insert(insert_at, ("Library index", "libraries.html"))

    parts: list[str] = []
    for grp_name, items in groups:
        parts.append(f'<div class="nav-group">{html.escape(grp_name)}</div>')
        parts.append('<ul class="nav-list">')
        for title, rel in items:
            cls = ' class="active"' if rel == current_html_path else ""
            href = base.href("" if rel == "index.html" else rel)
            parts.append(f'<li><a href="{html.escape(href)}"{cls}>{html.escape(title)}</a></li>')
        parts.append("</ul>")
    return "\n".join(parts)


def build_toc_html(headings: list[tuple[int, str, str]]) -> str:
    h2s = [(plain, slug) for lvl, plain, slug in headings if lvl == 2]
    if len(h2s) < 3:
        return ""
    items = "".join(f'<li><a href="#{slug}">{html.escape(plain)}</a></li>' for plain, slug in h2s)
    return f'<nav class="toc" aria-label="On this page"><div class="toc-title">On this page</div><ul>{items}</ul></nav>'


def render_page_shell(
    *,
    title: str,
    body_html: str,
    headings: list[tuple[int, str, str]],
    current_html_path: str,
    md_rel_path: str,
    base: BaseUrl,
    section_label: str,
) -> str:
    nav_html = build_nav_html(base, current_html_path)
    toc_html = build_toc_html(headings)
    # Insert TOC after first <h1>...</h1> if present
    if toc_html:
        body_with_toc = re.sub(r"(</h1>)", r"\1\n" + toc_html, body_html, count=1)
    else:
        body_with_toc = body_html

    full_title = f"{title} — mud" if title.lower() != "mud documentation" else "mud documentation"
    home_href = html.escape(base.href(""))
    css_href = html.escape(base.href("style.css"))
    js_href = html.escape(base.href("site.js"))
    md_href = html.escape(base.href(md_rel_path))
    llms_href = html.escape(base.href("llms.txt"))
    llms_full_href = html.escape(base.href("llms-full.txt"))
    prefix_attr = html.escape(base.prefix, quote=True)

    search_box = (
        '<div class="search-wrap">'
        '<input type="search" placeholder="Search docs (/)" aria-label="Search documentation" autocomplete="off">'
        '<div class="search-results" role="region" aria-label="Search results"></div>'
        "</div>"
    )

    return f"""<!DOCTYPE html>
<html lang="en" data-base-prefix="{prefix_attr}">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>{html.escape(full_title)}</title>
  <link rel="stylesheet" href="{css_href}">
</head>
<body>
  <div class="mobile-nav">
    <div class="brand">
      <a href="{home_href}">mud</a>
      <span class="brand-sub">mudskipper docs</span>
    </div>
    {search_box}
    <details>
      <summary>Navigation</summary>
      {nav_html}
    </details>
  </div>
  <div class="layout">
    <aside class="sidebar" aria-label="Site navigation">
      <div class="brand">
        <a href="{home_href}">mud</a>
        <span class="brand-sub">docs</span>
      </div>
      {search_box}
      <nav>{nav_html}</nav>
    </aside>
    <main class="content">
      <div class="page-bar">
        <span>{html.escape(section_label)}</span>
        <span><a href="{md_href}">Markdown source</a></span>
      </div>
      {body_with_toc}
      <footer class="site-footer">
        <a href="{GITHUB_REPO}">Repository</a>
        <a href="{md_href}">This page as Markdown</a>
        <a href="{llms_href}">llms.txt</a>
        <a href="{llms_full_href}">llms-full.txt</a>
      </footer>
    </main>
  </div>
  <script src="{js_href}" defer></script>
</body>
</html>
"""


# ---------------------------------------------------------------------------
# Site build
# ---------------------------------------------------------------------------

def build_site(out_dir: Path, base: BaseUrl) -> None:
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    # Collect every rendered Markdown file relative to docs/
    user_md_rel = [f"{slug}.md" for slug, _, _, _ in USER_PAGES]
    contract_files = sorted(p.relative_to(DOCS_DIR).as_posix() for p in (DOCS_DIR / "contracts").glob("*.md"))
    note_files = sorted(p.relative_to(DOCS_DIR).as_posix() for p in (DOCS_DIR / "notes").glob("*.md"))
    rendered_docs = set(user_md_rel) | set(contract_files) | set(note_files)

    # Write static assets
    (out_dir / "style.css").write_text(SITE_CSS, encoding="utf-8")
    (out_dir / "site.js").write_text(SITE_JS, encoding="utf-8")

    search_records: list[dict[str, str]] = []
    llms_full_chunks: list[str] = []

    # 1. User documentation pages
    for slug, nav_title, _, nav_group in USER_PAGES:
        src_path = DOCS_DIR / f"{slug}.md"
        raw_md = src_path.read_text(encoding="utf-8")
        rewriter = LinkRewriter(base, src_path.relative_to(REPO_ROOT), rendered_docs)

        body_html, headings, title = render_markdown(raw_md, rewriter)
        html_rel = "index.html" if slug == "index" else f"{slug}.html"
        md_rel = f"{slug}.md"

        page_html = render_page_shell(
            title=title,
            body_html=body_html,
            headings=headings,
            current_html_path=html_rel,
            md_rel_path=md_rel,
            base=base,
            section_label=nav_group,
        )
        (out_dir / html_rel).write_text(page_html, encoding="utf-8")

        rewritten_md = rewrite_markdown_links(raw_md, rewriter)
        (out_dir / md_rel).write_text(rewritten_md, encoding="utf-8")

        search_records.extend(extract_search_sections(raw_md, nav_title, html_rel))
        llms_full_chunks.append(f"<!-- source: {base.absolute(md_rel)} -->\n\n{rewritten_md.strip()}\n")

    # 2. Generated library index page
    entries = load_registry_entries()
    lib_html_body = build_libraries_html(entries, base)
    lib_page_html = render_page_shell(
        title="Library index",
        body_html=lib_html_body,
        headings=[(1, "Library index", "library-index")],
        current_html_path="libraries.html",
        md_rel_path="libraries.md",
        base=base,
        section_label="Reference",
    )
    (out_dir / "libraries.html").write_text(lib_page_html, encoding="utf-8")
    lib_md = build_libraries_markdown(entries)
    (out_dir / "libraries.md").write_text(lib_md, encoding="utf-8")
    llms_full_chunks.append(f"<!-- source: {base.absolute('libraries.md')} -->\n\n{lib_md.strip()}\n")

    for e in entries:
        search_records.append(
            {
                "title": f"Library: {e['name']}",
                "section": f"{e['version']} ({e['build']})",
                "url": f"libraries.html#lib-{e['name']}",
                "text": " ".join([e["name"], e["version"], e["build"], " ".join(e["find"]), e["source_url"]]),
            }
        )

    # 3. Contracts and notes (rendered untouched for contributor links)
    contract_entries: list[tuple[str, str]] = []
    note_entries: list[tuple[str, str]] = []
    for rel_str, section_label, collector in [
        *[(p, "Contracts", contract_entries) for p in contract_files],
        *[(p, "Notes", note_entries) for p in note_files],
    ]:
        src_path = DOCS_DIR / rel_str
        raw_md = src_path.read_text(encoding="utf-8")
        rewriter = LinkRewriter(base, src_path.relative_to(REPO_ROOT), rendered_docs)

        body_html, headings, title = render_markdown(raw_md, rewriter)
        html_rel = rel_str[:-3] + ".html"
        md_rel = rel_str

        out_html = out_dir / html_rel
        out_html.parent.mkdir(parents=True, exist_ok=True)
        out_html.write_text(
            render_page_shell(
                title=title,
                body_html=body_html,
                headings=headings,
                current_html_path="for-contributors.html",
                md_rel_path=md_rel,
                base=base,
                section_label=section_label,
            ),
            encoding="utf-8",
        )
        (out_dir / md_rel).write_text(rewrite_markdown_links(raw_md, rewriter), encoding="utf-8")
        collector.append((title, md_rel))

    # 4. Search index
    (out_dir / "search.json").write_text(
        json.dumps(search_records, ensure_ascii=False, separators=(",", ":")),
        encoding="utf-8",
    )

    # 5. llms.txt and llms-full.txt
    llms_lines = [
        "# mudskipper (mud)",
        "",
        "> Build and package tool for C and C++ that drives CMake and Ninja underneath.",
        "",
        "`mud` builds existing CMake projects unchanged (`mud build` with no `mud.toml` builds as CMake does on this machine; `mud add` moves one library at a time to `mud`; `mud init` or `mud init --isolated` isolates the build) and builds new projects from `mud.toml`. Dependencies managed by `mud` are pinned in `mud.lock`, built statically into a shared per-user store (`~/.mud` or `%LOCALAPPDATA%\\mud`), and isolated from host libraries.",
        "",
        "## Documentation",
        "",
    ]
    for slug, nav_title, desc, _ in USER_PAGES:
        llms_lines.append(f"- [{nav_title}]({base.absolute(f'{slug}.md')}): {desc}")
    llms_lines.append(
        f"- [Library index]({base.absolute('libraries.md')}): All {len(entries)} entries in the built-in index with source links, build kinds, system pass status, and TOML"
    )
    llms_lines.extend(["", "## Optional", ""])
    for title, md_rel in contract_entries + note_entries:
        llms_lines.append(f"- [{title}]({base.absolute(md_rel)})")
    llms_lines.append("")

    (out_dir / "llms.txt").write_text("\n".join(llms_lines), encoding="utf-8")
    (out_dir / "llms-full.txt").write_text("\n---\n\n".join(llms_full_chunks), encoding="utf-8")


# ---------------------------------------------------------------------------
# Checks: internal links + `mud` session commands + sibling Markdown files
# ---------------------------------------------------------------------------

class HtmlLinkCollector(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.ids: set[str] = set()
        self.refs: list[tuple[str, str]] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        attr_map = dict(attrs)
        if "id" in attr_map and attr_map["id"]:
            self.ids.add(attr_map["id"])
        if tag in ("a", "link") and attr_map.get("href"):
            self.refs.append((tag, attr_map["href"] or ""))
        if tag == "script" and attr_map.get("src"):
            self.refs.append((tag, attr_map["src"] or ""))


def parse_real_mud_commands() -> set[str]:
    text = CLI_SOURCE.read_text(encoding="utf-8")
    m = re.search(r"constexpr\s+std::string_view\s+commands\[\]\s*=\s*\{([^}]+)\};", text, re.S)
    if not m:
        raise RuntimeError(f"Could not parse commands[] from {CLI_SOURCE}")
    cmds = set(re.findall(r'"([^"]+)"', m.group(1)))
    if not cmds:
        raise RuntimeError(f"Parsed empty commands[] from {CLI_SOURCE}")
    return cmds


def check_mud_sessions() -> list[str]:
    real_commands = parse_real_mud_commands()
    errors: list[str] = []
    md_files = [REPO_ROOT / "README.md", *sorted(DOCS_DIR.glob("*.md")), *sorted(REPO_ROOT.glob("examples/*/README.md"))]
    session_count = 0
    invocation_count = 0

    for md_path in md_files:
        lines = md_path.read_text(encoding="utf-8").splitlines()
        rel = md_path.relative_to(REPO_ROOT).as_posix()
        i = 0
        while i < len(lines):
            m = re.match(r"^\s*(`{3,})\s*mud\s*$", lines[i])
            if not m:
                i += 1
                continue
            session_count += 1
            fence_len = len(m.group(1))
            start_line = i + 1
            block: list[tuple[int, str]] = []
            i += 1
            while i < len(lines) and not re.match(rf"^\s*`{{{fence_len},}}\s*$", lines[i]):
                block.append((i + 1, lines[i]))
                i += 1
            i += 1

            has_prompt = any(text.startswith("$ ") for _, text in block)
            found_mud = 0
            for lineno, text in block:
                cmd_text: str | None = None
                if has_prompt:
                    if text.startswith("$ "):
                        cmd_text = text[2:].strip()
                else:
                    s = text.strip()
                    if s and not s.startswith("#"):
                        cmd_text = s
                if not cmd_text:
                    continue
                # Split pipelines / compound commands (`|`, `&&`, `;`)
                for segment in re.split(r"\|\||&&|[|;]", cmd_text):
                    seg = segment.strip()
                    if not seg:
                        continue
                    try:
                        tokens = shlex.split(seg)
                    except ValueError:
                        tokens = seg.split()
                    # Skip leading KEY=VALUE env assignments
                    idx = 0
                    while idx < len(tokens) and re.match(r"^[A-Za-z_][A-Za-z0-9_]*=", tokens[idx]):
                        idx += 1
                    if idx >= len(tokens) or tokens[idx] != "mud":
                        continue
                    found_mud += 1
                    invocation_count += 1
                    err = _validate_mud_tokens(tokens[idx + 1:], real_commands)
                    if err:
                        errors.append(f"{rel}:{lineno}: {err} (in `{seg}`)")
            if found_mud == 0:
                errors.append(f"{rel}:{start_line}: `mud` session block contains no `mud` command")

    if session_count == 0:
        errors.append("no ```mud session blocks found in README.md or docs/*.md")
    print(f"Checked {session_count} mud session blocks ({invocation_count} mud commands) against {sorted(real_commands)}")
    return errors


def _validate_mud_tokens(tokens: list[str], real_commands: set[str]) -> str | None:
    i = 0
    while i < len(tokens):
        tok = tokens[i]
        if tok in ("-v", "--verbose", "-q", "--quiet"):
            i += 1
            continue
        if tok == "-C":
            i += 2
            continue
        if tok.startswith("-C="):
            i += 1
            continue
        if tok in ("--help", "--version"):
            return None
        if tok.startswith("-"):
            return f"unexpected flag `{tok}` before command"
        if tok in real_commands:
            return None
        return f"unknown mud command `{tok}`"
    return None  # bare `mud` is valid (prints usage)


def check_site(out_dir: Path, base: BaseUrl) -> list[str]:
    errors: list[str] = []

    required = ["index.html", "index.md", "libraries.html", "libraries.md", "llms.txt", "llms-full.txt", "search.json", "style.css", "site.js"]
    for req in required:
        p = out_dir / req
        if not p.is_file() or p.stat().st_size == 0:
            errors.append(f"missing or empty required site file: {req}")

    # Collect IDs and links from every HTML file
    html_files = sorted(out_dir.rglob("*.html"))
    ids_by_file: dict[Path, set[str]] = {}
    refs_by_file: dict[Path, list[tuple[str, str]]] = {}

    for hp in html_files:
        rel_html = hp.relative_to(out_dir)
        sibling_md = hp.with_suffix(".md")
        if not sibling_md.is_file():
            errors.append(f"{rel_html.as_posix()}: missing sibling Markdown file {sibling_md.name}")
        collector = HtmlLinkCollector()
        collector.feed(hp.read_text(encoding="utf-8"))
        ids_by_file[hp.resolve()] = collector.ids
        refs_by_file[hp.resolve()] = collector.refs

    def check_internal_ref(source_label: str, source_dir: Path, ref: str) -> None:
        if not ref or ref.startswith(("mailto:", "javascript:", "data:")):
            return
        if ref.startswith(("http://", "https://")):
            if base.origin and ref.startswith(base.origin):
                ref = ref[len(base.origin):] or "/"
            else:
                return
        path_part, _, frag = ref.partition("#")
        if not path_part:
            target = (source_dir / source_label.split("/")[-1]).resolve()
            if target in ids_by_file and frag and frag not in ids_by_file[target]:
                errors.append(f"{source_label}: broken anchor #{frag}")
            return
        if path_part.startswith("/"):
            stripped = path_part
            if base.prefix:
                if stripped == base.prefix or stripped == base.prefix + "/":
                    stripped = "/"
                elif stripped.startswith(base.prefix + "/"):
                    stripped = stripped[len(base.prefix):]
                else:
                    errors.append(f"{source_label}: internal link `{ref}` is missing base prefix `{base.prefix}`")
                    return
            rel = stripped.lstrip("/")
            target = (out_dir / ("index.html" if not rel else rel)).resolve()
        else:
            target = (source_dir / path_part).resolve()

        if target.is_dir():
            target = (target / "index.html").resolve()
        try:
            target.relative_to(out_dir.resolve())
        except ValueError:
            errors.append(f"{source_label}: internal link `{ref}` escapes site output")
            return
        if not target.is_file():
            errors.append(f"{source_label}: broken internal link `{ref}` (missing {target.relative_to(out_dir.resolve()).as_posix()})")
            return
        if frag and target in ids_by_file and frag not in ids_by_file[target]:
            errors.append(f"{source_label}: broken anchor `{ref}` (no id `{frag}` in {target.relative_to(out_dir.resolve()).as_posix()})")

    link_count = 0
    for hp in html_files:
        rel_html = hp.relative_to(out_dir).as_posix()
        for _, ref in refs_by_file[hp.resolve()]:
            link_count += 1
            check_internal_ref(rel_html, hp.parent, ref)

    # Also check every link in llms.txt points to a real file in out_dir
    llms_text = (out_dir / "llms.txt").read_text(encoding="utf-8")
    for target in re.findall(r"\[[^\]]+\]\(([^)]+)\)", llms_text):
        link_count += 1
        check_internal_ref("llms.txt", out_dir, target)

    # Also check internal links in README.md and docs/*.md against repository files
    for md_path in [REPO_ROOT / "README.md", *sorted(DOCS_DIR.glob("*.md"))]:
        rel = md_path.relative_to(REPO_ROOT).as_posix()
        in_fence = False
        for line in md_path.read_text(encoding="utf-8").splitlines():
            if re.match(r"^\s*(`{3,}|~{3,})", line):
                in_fence = not in_fence
                continue
            if in_fence:
                continue
            # strip inline code before extracting links
            cleaned = re.sub(r"`+[^`]*`+", "", line)
            for target in re.findall(r"\[[^\]]+\]\(([^)]+)\)", cleaned):
                target = target.strip()
                if not target or target.startswith(("#", "http://", "https://", "mailto:")):
                    continue
                path_part, _, _ = target.partition("#")
                if not path_part:
                    continue
                resolved = (md_path.parent / path_part).resolve()
                if not resolved.exists():
                    errors.append(f"{rel}: broken source link `{target}`")

    print(f"Checked {len(html_files)} HTML pages and {link_count} internal links")
    return errors


# ---------------------------------------------------------------------------
# CLI entry point
# ---------------------------------------------------------------------------

def serve_site(out_dir: Path, port: int) -> None:
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(out_dir))
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("127.0.0.1", port), handler) as httpd:
        print(f"Serving {out_dir} at http://127.0.0.1:{port}/ (Ctrl+C to stop)")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nStopped.")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build and verify the mud documentation site.")
    parser.add_argument("--out", default="_site", help="Output directory (default: _site)")
    parser.add_argument(
        "--base-url",
        default=os.environ.get("SITE_BASE_URL", ""),
        help="Site base URL (default: SITE_BASE_URL env var or empty for root-relative)",
    )
    parser.add_argument("--check", action="store_true", help="Check internal links and mud session code blocks")
    parser.add_argument("--serve", action="store_true", help="Build, check, and preview locally over HTTP")
    parser.add_argument("--port", type=int, default=8000, help="Port for --serve (default: 8000)")
    args = parser.parse_args(argv)

    out_dir = Path(args.out)
    if not out_dir.is_absolute():
        out_dir = REPO_ROOT / out_dir
    base = BaseUrl("" if args.serve else args.base_url)

    build_site(out_dir, base)
    print(f"Built site into {out_dir}")

    if args.check or args.serve:
        errors = check_site(out_dir, base) + check_mud_sessions()
        if errors:
            for err in errors:
                print(f"error: {err}", file=sys.stderr)
            return 1
        print("All checks passed.")

    if args.serve:
        serve_site(out_dir, args.port)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
