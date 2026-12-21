#!/usr/bin/env python3
from __future__ import annotations

import argparse
import html
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

ROOT = Path(__file__).resolve().parent.parent
PAPERS_SRC = ROOT / "docs" / "papers"
DEFAULT_OUT = ROOT / "app" / "web" / "papers"
GITHUB_BLOB = "https://github.com/lfarroco/ogre-battle-64-recomp/blob/main/"
GITHUB_REPO = "https://github.com/lfarroco/ogre-battle-64-recomp"

FAVICON_DATA = (
    "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'%3E"
    "%3Crect width='32' height='32' rx='7' fill='%230b0d10'/%3E"
    "%3Cpath d='M16 4l9 3v8c0 6-4 10-9 13-5-3-9-7-9-13V7z' fill='none' stroke='%23c9a24a' stroke-width='1.6'/%3E"
    "%3Cpath d='M16 10v9M12 14h8' stroke='%23c9a24a' stroke-width='1.6'/%3E%3C/svg%3E"
)

CSS = """\
:root {
  color-scheme: dark;
  --bg: #08090b;
  --panel: #0d0f13;
  --panel-2: #12151b;
  --text: #e9e6df;
  --text-body: #d6d2c9;
  --muted: #8b909a;
  --faint: #5a5f69;
  --line: rgba(255, 255, 255, 0.08);
  --line-strong: rgba(255, 255, 255, 0.14);
  --gold: #c9a24a;
  --gold-bright: #e7c879;
  --ok: #7fbf8f;
  --font-ui: system-ui, -apple-system, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif;
  --font-display: "Iowan Old Style", "Palatino Linotype", "Book Antiqua", Palatino, Georgia, serif;
  --font-mono: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
}

* { box-sizing: border-box; }
html { scroll-behavior: smooth; }
body {
  min-height: 100vh;
  margin: 0;
  color: var(--text);
  font-family: var(--font-ui);
  line-height: 1.7;
  -webkit-font-smoothing: antialiased;
  background:
    radial-gradient(1200px 700px at 50% -15%, #1b1d23 0%, rgba(27, 29, 35, 0) 62%),
    radial-gradient(900px 600px at 88% 112%, #101720 0%, rgba(16, 23, 32, 0) 62%),
    var(--bg);
  background-attachment: fixed;
}

a { color: var(--gold-bright); text-decoration: none; }
a:hover { text-decoration: underline; }

.topbar {
  position: sticky;
  top: 0;
  z-index: 20;
  height: 64px;
  display: flex;
  align-items: center;
  gap: 16px;
  padding: 0 26px;
  border-bottom: 1px solid var(--line);
  background: rgba(9, 10, 13, 0.82);
  backdrop-filter: blur(14px);
}
.brand {
  display: flex;
  align-items: center;
  gap: 12px;
  min-width: 0;
  color: inherit;
  text-decoration: none;
}
.brand:hover { text-decoration: none; }
.brand-mark {
  flex: 0 0 auto;
  font-size: 26px;
  line-height: 1;
  filter: drop-shadow(0 0 10px rgba(201, 162, 74, 0.18));
}
.brand-text { display: flex; flex-direction: column; gap: 2px; min-width: 0; }
.brand-title {
  font-family: var(--font-display);
  font-size: 16px;
  font-weight: 500;
  letter-spacing: 0.14em;
  text-transform: uppercase;
  color: #f1eee6;
  white-space: nowrap;
}
.brand-sub {
  font-size: 9.5px;
  letter-spacing: 0.16em;
  text-transform: uppercase;
  color: var(--faint);
  white-space: nowrap;
}
.topbar-spacer { flex: 1 1 auto; }
.topbar-actions { display: flex; align-items: center; gap: 8px; }

.btn {
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 7px;
  height: 34px;
  padding: 0 13px;
  border: 1px solid rgba(255, 255, 255, 0.12);
  border-radius: 9px;
  background: linear-gradient(180deg, #1b1e24, #121419);
  color: #d7d4cc;
  font-family: var(--font-ui);
  font-size: 11.5px;
  letter-spacing: 0.04em;
  cursor: pointer;
  text-decoration: none;
  transition: border-color 0.15s, background 0.15s, color 0.15s;
}
.btn:hover {
  border-color: rgba(201, 162, 74, 0.5);
  background: linear-gradient(180deg, #23262d, #171a1f);
  color: #f4f1ea;
  text-decoration: none;
}
.btn-ghost {
  border-color: transparent;
  background: transparent;
  color: var(--muted);
}
.btn-ghost:hover {
  border-color: var(--line);
  background: rgba(255, 255, 255, 0.04);
  color: var(--text);
}

.page-shell {
  max-width: 1140px;
  margin: 0 auto;
  padding: 44px 26px 88px;
}

.index-shell {
  max-width: 860px;
  margin: 0 auto;
  padding: 56px 26px 96px;
}

.eyebrow {
  margin: 0 0 10px;
  font-size: 11px;
  font-weight: 600;
  letter-spacing: 0.18em;
  text-transform: uppercase;
  color: var(--gold);
}

h1.page-title {
  margin: 0 0 14px;
  font-family: var(--font-display);
  font-size: clamp(28px, 4vw, 40px);
  font-weight: 500;
  line-height: 1.2;
  color: #f4f1ea;
}

.page-subtitle {
  margin: 0 0 22px;
  font-size: 17px;
  line-height: 1.55;
  color: var(--muted);
  max-width: 66ch;
}

.meta-bar {
  display: flex;
  flex-wrap: wrap;
  gap: 10px 18px;
  padding: 12px 0 24px;
  margin-bottom: 32px;
  border-bottom: 1px solid var(--line);
  font-size: 12px;
  color: var(--muted);
}
.meta-bar span { display: inline-flex; align-items: center; gap: 6px; }
.badge {
  display: inline-block;
  padding: 2px 8px;
  border-radius: 999px;
  font-size: 10px;
  font-weight: 600;
  letter-spacing: 0.1em;
  text-transform: uppercase;
  border: 1px solid rgba(201, 162, 74, 0.35);
  color: var(--gold-bright);
  background: rgba(201, 162, 74, 0.08);
}
.badge-planned {
  border-color: rgba(255, 255, 255, 0.12);
  color: var(--muted);
  background: rgba(255, 255, 255, 0.03);
}

.article-grid {
  display: grid;
  grid-template-columns: minmax(0, 1fr) 240px;
  gap: 48px;
  align-items: start;
}

.toc {
  position: sticky;
  top: 88px;
  padding: 16px 18px;
  border: 1px solid var(--line);
  border-radius: 12px;
  background: rgba(13, 15, 19, 0.72);
  font-size: 12.5px;
  max-height: calc(100vh - 116px);
  overflow-y: auto;
}
.toc-title {
  margin: 0 0 10px;
  font-size: 10px;
  font-weight: 600;
  letter-spacing: 0.16em;
  text-transform: uppercase;
  color: var(--faint);
}
.toc ul {
  list-style: none;
  margin: 0;
  padding: 0;
}
.toc li { margin: 5px 0; line-height: 1.4; }
.toc li.toc-h3 { padding-left: 12px; font-size: 12px; }
.toc a { color: var(--muted); }
.toc a:hover { color: var(--gold-bright); text-decoration: none; }

.prose {
  max-width: 72ch;
  color: var(--text-body);
  font-size: 15.5px;
}
.prose h2 {
  margin: 44px 0 14px;
  padding-bottom: 8px;
  border-bottom: 1px solid var(--line);
  font-family: var(--font-display);
  font-size: 24px;
  font-weight: 500;
  line-height: 1.3;
  color: #f4f1ea;
  scroll-margin-top: 82px;
}
.prose h3 {
  margin: 28px 0 10px;
  font-family: var(--font-display);
  font-size: 18.5px;
  font-weight: 500;
  color: #ece8df;
  scroll-margin-top: 82px;
}
.prose h4 {
  margin: 22px 0 8px;
  font-size: 14px;
  font-weight: 600;
  letter-spacing: 0.04em;
  text-transform: uppercase;
  color: var(--gold);
}
.prose p { margin: 0 0 16px; }
.prose ul, .prose ol { margin: 0 0 18px; padding-left: 22px; }
.prose li { margin: 6px 0; }
.prose strong { color: #f4f1ea; font-weight: 600; }
.prose hr {
  border: 0;
  border-top: 1px solid var(--line);
  margin: 36px 0;
}
.prose blockquote {
  margin: 20px 0;
  padding: 12px 18px;
  border-left: 3px solid var(--gold);
  background: rgba(201, 162, 74, 0.05);
  border-radius: 0 8px 8px 0;
  color: #e2dfd7;
}
.prose blockquote p:last-child { margin-bottom: 0; }
.prose code {
  font-family: var(--font-mono);
  font-size: 0.87em;
  padding: 2px 5px;
  border-radius: 5px;
  background: rgba(255, 255, 255, 0.06);
  color: #f0d799;
}
.prose pre {
  margin: 20px 0;
  padding: 16px 18px;
  border: 1px solid var(--line);
  border-radius: 10px;
  background: var(--panel);
  overflow-x: auto;
  line-height: 1.5;
}
.prose pre code {
  padding: 0;
  background: transparent;
  color: #e4e1d8;
  font-size: 13px;
}
.table-wrap {
  margin: 22px 0;
  overflow-x: auto;
  border: 1px solid var(--line);
  border-radius: 10px;
  background: var(--panel);
}
.prose table {
  width: 100%;
  border-collapse: collapse;
  font-size: 13.5px;
}
.prose th, .prose td {
  padding: 10px 13px;
  text-align: left;
  border-bottom: 1px solid var(--line);
  vertical-align: top;
}
.prose th {
  font-size: 11px;
  font-weight: 600;
  letter-spacing: 0.08em;
  text-transform: uppercase;
  color: var(--muted);
  background: rgba(255, 255, 255, 0.025);
}
.prose tr:last-child td { border-bottom: 0; }

.paper-cards {
  display: grid;
  gap: 16px;
  margin: 32px 0 40px;
}
.paper-card {
  display: block;
  padding: 22px 24px;
  border: 1px solid var(--line);
  border-radius: 14px;
  background: rgba(13, 15, 19, 0.84);
  color: inherit;
  text-decoration: none;
  transition: border-color 0.15s, background 0.15s, transform 0.12s;
}
.paper-card:hover {
  border-color: rgba(201, 162, 74, 0.45);
  background: rgba(18, 21, 27, 0.92);
  text-decoration: none;
  transform: translateY(-1px);
}
.paper-card.is-planned {
  opacity: 0.72;
  cursor: default;
}
.paper-card.is-planned:hover {
  border-color: var(--line);
  background: rgba(13, 15, 19, 0.84);
  transform: none;
}
.paper-card-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  margin-bottom: 8px;
}
.paper-num {
  font-family: var(--font-mono);
  font-size: 11.5px;
  letter-spacing: 0.1em;
  text-transform: uppercase;
  color: var(--gold);
}
.paper-card h2 {
  margin: 0 0 8px;
  font-family: var(--font-display);
  font-size: 21px;
  font-weight: 500;
  color: #f4f1ea;
}
.paper-card p {
  margin: 0;
  font-size: 14.5px;
  color: var(--muted);
  line-height: 1.55;
}

.article-nav {
  display: flex;
  justify-content: space-between;
  gap: 16px;
  margin-top: 48px;
  padding-top: 24px;
  border-top: 1px solid var(--line);
  font-size: 13.5px;
}

@media (max-width: 960px) {
  .article-grid { grid-template-columns: minmax(0, 1fr); gap: 28px; }
  .toc { position: static; max-height: none; order: -1; }
}

@media (max-width: 640px) {
  .topbar { padding: 0 14px; }
  .brand-sub { display: none; }
  .page-shell, .index-shell { padding: 28px 16px 64px; }
}

@media print {
  :root { color-scheme: light; }
  body { background: #fff; color: #111; }
  .topbar, .toc, .article-nav { display: none !important; }
  .page-shell { max-width: none; padding: 0; }
  .article-grid { display: block; }
  .prose { max-width: none; color: #111; font-size: 11pt; }
  .prose h1, .prose h2, .prose h3, h1.page-title, .prose strong { color: #000; }
  .prose pre, .table-wrap, .prose blockquote {
    background: #f7f7f7;
    border-color: #ccc;
    color: #111;
    break-inside: avoid;
  }
  .prose code, .prose pre code { background: #f0f0f0; color: #111; }
  a { color: #111; text-decoration: underline; }
}
"""


def parse_front_matter(text: str) -> Tuple[Dict[str, str], str]:
    if not text.startswith("---\n"):
        return {}, text
    end = text.find("\n---\n", 4)
    if end < 0:
        raise ValueError("unterminated front matter")
    meta: Dict[str, str] = {}
    for line in text[4:end].splitlines():
        if not line.strip():
            continue
        key, _, value = line.partition(":")
        meta[key.strip()] = value.strip()
    return meta, text[end + 5 :]


def slugify(text: str) -> str:
    cleaned = re.sub(r"`([^`]*)`", r"\1", text)
    cleaned = re.sub(r"[^a-zA-Z0-9\s-]", "", cleaned).strip().lower()
    return re.sub(r"[\s-]+", "-", cleaned) or "section"


def rewrite_href(href: str, src_path: Path) -> str:
    if href.startswith(("http://", "https://", "mailto:", "#")):
        return href
    path_part, sep, frag = href.partition("#")
    if not path_part:
        return href
    resolved = (src_path.parent / path_part).resolve()
    try:
        rel_papers = resolved.relative_to(PAPERS_SRC)
        target = rel_papers.with_suffix(".html").as_posix()
        return f"{target}#{frag}" if sep else target
    except ValueError:
        pass
    try:
        rel_root = resolved.relative_to(ROOT)
        target = f"{GITHUB_BLOB}{rel_root.as_posix()}"
        return f"{target}#{frag}" if sep else target
    except ValueError:
        return href


def render_inline(text: str, src_path: Path) -> str:
    tokens: List[str] = []

    def stash(fragment: str) -> str:
        idx = len(tokens)
        tokens.append(fragment)
        return f"\x00T{idx}\x00"

    def repl_code(m: re.Match[str]) -> str:
        return stash(f"<code>{html.escape(m.group(1))}</code>")

    def repl_link(m: re.Match[str]) -> str:
        label = render_inline(m.group(1), src_path)
        href = html.escape(rewrite_href(m.group(2).strip(), src_path), quote=True)
        return stash(f'<a href="{href}">{label}</a>')

    out = re.sub(r"`([^`]+)`", repl_code, text)
    out = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", repl_link, out)
    out = html.escape(out, quote=False)
    out = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", out)
    out = re.sub(r"(?<!\*)\*([^*]+)\*(?!\*)", r"<em>\1</em>", out)

    for idx, fragment in enumerate(tokens):
        out = out.replace(f"\x00T{idx}\x00", fragment)
    return out


def split_table_row(line: str) -> List[str]:
    stripped = line.strip()
    if stripped.startswith("|"):
        stripped = stripped[1:]
    if stripped.endswith("|"):
        stripped = stripped[:-1]
    return [cell.strip() for cell in stripped.split("|")]


def is_table_sep(line: str) -> bool:
    cells = split_table_row(line)
    return bool(cells) and all(bool(re.match(r"^:?-{3,}:?$", c)) for c in cells)


def render_markdown(body: str, src_path: Path) -> Tuple[str, List[Tuple[int, str, str]]]:
    lines = body.splitlines()
    blocks: List[str] = []
    toc: List[Tuple[int, str, str]] = []
    slug_counts: Dict[str, int] = {}
    i = 0
    n = len(lines)

    def unique_slug(raw: str) -> str:
        base = slugify(raw)
        count = slug_counts.get(base, 0)
        slug_counts[base] = count + 1
        return base if count == 0 else f"{base}-{count + 1}"

    while i < n:
        line = lines[i]
        stripped = line.strip()

        if not stripped:
            i += 1
            continue

        if stripped.startswith("```"):
            lang = stripped[3:].strip()
            code_lines: List[str] = []
            i += 1
            while i < n and not lines[i].strip().startswith("```"):
                code_lines.append(lines[i])
                i += 1
            if i < n:
                i += 1
            cls = f' class="language-{html.escape(lang, quote=True)}"' if lang else ""
            code_html = html.escape("\n".join(code_lines))
            blocks.append(f"<pre><code{cls}>{code_html}</code></pre>")
            continue

        heading = re.match(r"^(#{1,4})\s+(.*)$", line)
        if heading:
            level = len(heading.group(1))
            raw_title = heading.group(2).strip()
            if level == 1:
                i += 1
                continue
            slug = unique_slug(raw_title)
            if level in (2, 3):
                toc.append((level, slug, raw_title))
            blocks.append(f'<h{level} id="{slug}">{render_inline(raw_title, src_path)}</h{level}>')
            i += 1
            continue

        if re.match(r"^-{3,}$", stripped):
            blocks.append("<hr>")
            i += 1
            continue

        if stripped.startswith("> "):
            quote_lines: List[str] = []
            while i < n and lines[i].strip().startswith(">"):
                q = lines[i].strip()[1:]
                quote_lines.append(q[1:] if q.startswith(" ") else q)
                i += 1
            inner_html, _ = render_markdown("\n".join(quote_lines), src_path)
            blocks.append(f"<blockquote>{inner_html}</blockquote>")
            continue

        if "|" in line and i + 1 < n and is_table_sep(lines[i + 1]):
            headers = split_table_row(line)
            i += 2
            rows: List[List[str]] = []
            while i < n and lines[i].strip() and "|" in lines[i]:
                rows.append(split_table_row(lines[i]))
                i += 1
            th = "".join(f"<th>{render_inline(h, src_path)}</th>" for h in headers)
            tr_list = [
                "<tr>" + "".join(f"<td>{render_inline(c, src_path)}</td>" for c in r) + "</tr>"
                for r in rows
            ]
            blocks.append(
                f'<div class="table-wrap"><table><thead><tr>{th}</tr></thead>'
                f'<tbody>{"".join(tr_list)}</tbody></table></div>'
            )
            continue

        if re.match(r"^[-*]\s+", stripped):
            items: List[str] = []
            while i < n and re.match(r"^[-*]\s+", lines[i].strip()):
                item_parts = [re.sub(r"^[-*]\s+", "", lines[i].strip())]
                i += 1
                while i < n and lines[i].startswith("  ") and lines[i].strip():
                    item_parts.append(lines[i].strip())
                    i += 1
                items.append(f'<li>{render_inline(" ".join(item_parts), src_path)}</li>')
            blocks.append(f'<ul>{"".join(items)}</ul>')
            continue

        if re.match(r"^\d+\.\s+", stripped):
            items = []
            while i < n and re.match(r"^\d+\.\s+", lines[i].strip()):
                item_parts = [re.sub(r"^\d+\.\s+", "", lines[i].strip())]
                i += 1
                while i < n and lines[i].startswith("  ") and lines[i].strip():
                    item_parts.append(lines[i].strip())
                    i += 1
                items.append(f'<li>{render_inline(" ".join(item_parts), src_path)}</li>')
            blocks.append(f'<ol>{"".join(items)}</ol>')
            continue

        para_lines: List[str] = []
        while i < n:
            cur = lines[i]
            cur_s = cur.strip()
            if (
                not cur_s
                or cur_s.startswith("```")
                or re.match(r"^#{1,4}\s+", cur)
                or re.match(r"^-{3,}$", cur_s)
                or cur_s.startswith("> ")
                or re.match(r"^[-*]\s+", cur_s)
                or re.match(r"^\d+\.\s+", cur_s)
                or ("|" in cur and i + 1 < n and is_table_sep(lines[i + 1]))
            ):
                break
            para_lines.append(cur_s)
            i += 1
        if para_lines:
            blocks.append(f'<p>{render_inline(" ".join(para_lines), src_path)}</p>')

    return "\n".join(blocks), toc


def render_shell(title: str, topbar_actions: str, main_html: str) -> str:
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#08090b">
<title>{html.escape(title)} · Ogre Battle 64 Recompilation</title>
<link rel="icon" href="{FAVICON_DATA}">
<style>
{CSS}
</style>
</head>
<body>
<header class="topbar">
  <a class="brand" href="index.html">
    <span class="brand-mark" aria-hidden="true">⚔️</span>
    <div class="brand-text">
      <span class="brand-title">Ogre Battle 64</span>
      <span class="brand-sub">Technical Whitepapers</span>
    </div>
  </a>
  <div class="topbar-spacer"></div>
  <nav class="topbar-actions" aria-label="Site navigation">
    {topbar_actions}
  </nav>
</header>
{main_html}
</body>
</html>
"""


def render_paper_page(
    meta: Dict[str, str],
    body_html: str,
    toc: List[Tuple[int, str, str]],
    prev_link: Optional[Tuple[str, str]],
    next_link: Optional[Tuple[str, str]],
) -> str:
    title = meta.get("title", "Technical Paper")
    subtitle = meta.get("subtitle", "")
    paper_num = meta.get("paper", "")
    status = meta.get("status", "published")
    date = meta.get("date", "")

    toc_items = "\n".join(
        f'<li class="toc-h{lvl}"><a href="#{slug}">{html.escape(re.sub(r"`([^`]*)`", r"\\1", label))}</a></li>'
        for lvl, slug, label in toc
    )
    toc_html = (
        f'<aside class="toc" aria-label="Table of contents">'
        f'<p class="toc-title">Contents</p><ul>{toc_items}</ul></aside>'
        if toc
        else ""
    )

    prev_html = (
        f'<a href="{html.escape(prev_link[0], quote=True)}">&larr; {html.escape(prev_link[1])}</a>'
        if prev_link
        else '<a href="index.html">&larr; All papers</a>'
    )
    next_html = (
        f'<a href="{html.escape(next_link[0], quote=True)}">{html.escape(next_link[1])} &rarr;</a>'
        if next_link
        else ""
    )

    eyebrow = f"Whitepaper Series · Paper {paper_num}" if paper_num else "Whitepaper Series"
    sub_html = f'<p class="page-subtitle">{html.escape(subtitle)}</p>' if subtitle else ""
    meta_parts = [f'<span class="badge">{html.escape(status)}</span>']
    if date:
        meta_parts.append(f"<span>Updated {html.escape(date)}</span>")
    meta_parts.append('<span>Target: Ogre Battle 64 (USA, Rev A)</span>')

    main_html = f"""<main class="page-shell">
  <p class="eyebrow">{html.escape(eyebrow)}</p>
  <h1 class="page-title">{html.escape(title)}</h1>
  {sub_html}
  <div class="meta-bar">{"".join(meta_parts)}</div>
  <div class="article-grid">
    <article class="prose">
      {body_html}
      <nav class="article-nav" aria-label="Paper navigation">
        <span>{prev_html}</span>
        <span>{next_html}</span>
      </nav>
    </article>
    {toc_html}
  </div>
</main>"""

    actions = (
        '<a class="btn btn-ghost" href="index.html">All papers</a>'
        '<button class="btn btn-ghost" type="button" onclick="window.print()">Print / PDF</button>'
        '<a class="btn btn-ghost" href="../">Play in browser</a>'
        f'<a class="btn" href="{GITHUB_REPO}">GitHub</a>'
    )
    return render_shell(title, actions, main_html)


def render_index_page(
    index_meta: Dict[str, str],
    index_body_html: str,
    papers: List[Tuple[Path, Dict[str, str]]],
) -> str:
    title = index_meta.get("title", "Technical Whitepapers")
    subtitle = index_meta.get("subtitle", "")
    sub_html = f'<p class="page-subtitle">{html.escape(subtitle)}</p>' if subtitle else ""

    cards: List[str] = []
    for path, meta in papers:
        status = meta.get("status", "published").lower()
        planned = status == "planned"
        num = meta.get("paper", "")
        p_title = meta.get("title", path.stem)
        summary = meta.get("summary", "")
        badge_cls = "badge badge-planned" if planned else "badge"
        label = f"Paper {num}" if num else "Paper"
        head = (
            f'<div class="paper-card-head">'
            f'<span class="paper-num">{html.escape(label)}</span>'
            f'<span class="{badge_cls}">{html.escape(status)}</span>'
            f"</div>"
            f"<h2>{html.escape(p_title)}</h2>"
            f"<p>{html.escape(summary)}</p>"
        )
        if planned:
            cards.append(f'<div class="paper-card is-planned">{head}</div>')
        else:
            href = html.escape(path.with_suffix(".html").name, quote=True)
            cards.append(f'<a class="paper-card" href="{href}">{head}</a>')

    cards_html = f'<section class="paper-cards" aria-label="Papers">{"".join(cards)}</section>'
    main_html = f"""<main class="index-shell">
  <p class="eyebrow">Ogre Battle 64 · Static Recompilation</p>
  <h1 class="page-title">{html.escape(title)}</h1>
  {sub_html}
  {cards_html}
  <section class="prose">{index_body_html}</section>
</main>"""

    actions = (
        '<a class="btn btn-ghost" href="../">Play in browser</a>'
        f'<a class="btn" href="{GITHUB_REPO}">GitHub</a>'
    )
    return render_shell(title, actions, main_html)


def build_papers(src_dir: Path, out_dir: Path) -> List[Path]:
    if not src_dir.is_dir():
        raise FileNotFoundError(f"papers source directory not found: {src_dir}")

    out_dir.mkdir(parents=True, exist_ok=True)
    written: List[Path] = []

    index_src = src_dir / "index.md"
    index_meta: Dict[str, str] = {}
    index_body_html = ""
    if index_src.is_file():
        index_meta, index_body = parse_front_matter(index_src.read_text(encoding="utf-8"))
        index_body_html, _ = render_markdown(index_body, index_src)

    paper_files: List[Tuple[int, Path, Dict[str, str], str]] = []
    for md in sorted(src_dir.glob("*.md")):
        if md.name == "index.md":
            continue
        meta, body = parse_front_matter(md.read_text(encoding="utf-8"))
        order = int(meta.get("order", "999"))
        paper_files.append((order, md, meta, body))
    paper_files.sort(key=lambda item: (item[0], item[1].name))

    published = [item for item in paper_files if item[2].get("status", "published").lower() != "planned"]

    for idx, (_, md, meta, body) in enumerate(published):
        body_html, toc = render_markdown(body, md)
        prev_link = (
            (published[idx - 1][1].with_suffix(".html").name, published[idx - 1][2].get("title", "Previous"))
            if idx > 0
            else None
        )
        next_link = (
            (published[idx + 1][1].with_suffix(".html").name, published[idx + 1][2].get("title", "Next"))
            if idx + 1 < len(published)
            else None
        )
        page_html = render_paper_page(meta, body_html, toc, prev_link, next_link)
        out_path = out_dir / md.with_suffix(".html").name
        out_path.write_text(page_html, encoding="utf-8")
        written.append(out_path)

    all_cards = [(md, meta) for _, md, meta, _ in paper_files]
    index_html = render_index_page(index_meta, index_body_html, all_cards)
    index_out = out_dir / "index.html"
    index_out.write_text(index_html, encoding="utf-8")
    written.append(index_out)

    return written


def main(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(description="Render docs/papers/*.md into static HTML.")
    parser.add_argument("--src", type=Path, default=PAPERS_SRC)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args(argv)
    written = build_papers(args.src, args.out)
    for path in written:
        print(f"papers: wrote {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
