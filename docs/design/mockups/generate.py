#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Orcinus contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Draws the mockups of the design documents as SVG, each in a light and a dark variant.

Run it without arguments; it writes next to itself. The mockups show layout and wording, not the
exact look: the real widgets follow the user's style and color scheme.
"""
import pathlib
from xml.sax.saxutils import escape

OUT = pathlib.Path(__file__).resolve().parent
LIGHT = dict(win="#eff0f1", view="#ffffff", alt="#f7f7f8", line="#bcbebf", text="#232629", dim="#707d8a", sel="#c5e3f6", acc="#3daee9",
             btn="#fcfcfc", title="#dee0e2", modified="#1d5fbf", added="#8e2fa8", deleted="#a3272f", conflict="#da1e28", renamed="#1d5fbf",
             plus="#1f7a45", plusbg="#e1f5e8", minus="#a3272f", minusbg="#fbe6e7", hunk="#e6eef7", warn="#fdf0dd", warnline="#f67400")
DARK = dict(win="#2a2e32", view="#1b1e20", alt="#202428", line="#5a6066", text="#fcfcfc", dim="#a1a9b1", sel="#1f4a63", acc="#3daee9",
            btn="#31363b", title="#31363b", modified="#6cb2f5", added="#d08be6", deleted="#e8727a", conflict="#ff5c66", renamed="#6cb2f5",
            plus="#6fdc9a", plusbg="#173526", minus="#f08a91", minusbg="#3d1f22", hunk="#26323d", warn="#453015", warnline="#f67400")


class Svg:
    def __init__(self, width, height, colors):
        self.w, self.h, self.c, self.parts = width, height, colors, []

    def color(self, name):
        return self.c.get(name, name)

    def rect(self, x, y, w, h, fill="view", line="line", r=3):
        stroke = f'stroke="{self.color(line)}"' if line else ""
        self.parts.append(f'<rect x="{x + .5}" y="{y + .5}" width="{w}" height="{h}" rx="{r}" fill="{self.color(fill)}" {stroke}/>')

    def hline(self, x, y, w, color="line"):
        self.parts.append(f'<path d="M{x} {y + .5}h{w}" stroke="{self.color(color)}"/>')

    def vline(self, x, y, h, color="line"):
        self.parts.append(f'<path d="M{x + .5} {y}v{h}" stroke="{self.color(color)}"/>')

    def text(self, x, y, text, color="text", bold=False, anchor="start", size=13, mono=False, strike=False):
        family = "Hack, monospace" if mono else "Noto Sans, sans-serif"
        extra = (' font-weight="bold"' if bold else "") + (' text-decoration="line-through"' if strike else "")
        self.parts.append(f'<text x="{x}" y="{y}" fill="{self.color(color)}" font-family="{family}" font-size="{size}" '
                          f'text-anchor="{anchor}" xml:space="preserve"{extra}>{escape(text)}</text>')

    def check(self, x, y, state):
        """state: 0 unchecked, 1 partially, 2 checked"""
        self.rect(x, y, 14, 14, "acc" if state else "view", "acc" if state else "dim", 2)
        if state == 2:
            self.parts.append(f'<path d="M{x + 3.5} {y + 7.5}l3 3l5-6" fill="none" stroke="#fff" stroke-width="2"/>')
        elif state == 1:
            self.parts.append(f'<path d="M{x + 4} {y + 7.5}h7" stroke="#fff" stroke-width="2"/>')

    def button(self, x, y, w, text, menu=False, default=False, h=28):
        self.rect(x, y, w, h, "btn", "acc" if default else "line")
        self.text(x + (w - (18 if menu else 0)) / 2, y + h / 2 + 4.5, text, anchor="middle")
        if menu:
            self.vline(x + w - 22, y + 4, h - 8)
            self.arrow(x + w - 11, y + h / 2)

    def arrow(self, x, y):
        self.parts.append(f'<path d="M{x - 4} {y - 2}l4 4l4-4" fill="none" stroke="{self.color("text")}" stroke-width="1.4"/>')

    def combo(self, x, y, w, text, h=28):
        self.rect(x, y, w, h, "btn")
        self.text(x + 9, y + h / 2 + 4.5, text)
        self.arrow(x + w - 14, y + h / 2)

    def icon(self, x, y, kind="file"):
        if kind == "folder":
            self.parts.append(f'<path d="M{x} {y + 2}h6l2 2h6v9h-14z" fill="#3daee9"/>')
        elif kind == "lock":
            self.parts.append(f'<path d="M{x + 3} {y + 6}v-2a3 3 0 0 1 6 0v2" fill="none" stroke="{self.color("text")}" stroke-width="1.5"/>'
                              f'<rect x="{x + 1}" y="{y + 6}" width="10" height="7" rx="1" fill="{self.color("text")}"/>')
        else:
            self.parts.append(f'<path d="M{x + 2} {y}h7l3 3v10h-10z" fill="{self.color("view")}" stroke="{self.color("dim")}"/>')

    def window(self, title):
        self.rect(0, 0, self.w - 1, self.h - 1, "win", "line", 6)
        self.rect(0, 0, self.w - 1, 30, "title", "line", 6)
        self.text(self.w / 2, 20, title, anchor="middle")
        for i, shape in enumerate(("M0 3l4 4l4-4", "M0 7l4-4l4 4", "M0 1l8 8M8 1l-8 8")):
            self.parts.append(f'<g transform="translate({self.w - 70 + i * 22},10)"><path d="{shape}" fill="none" stroke="{self.color("text")}"/></g>')

    def save(self, name):
        head = ('<!--\nSPDX-FileCopyrightText: 2026 Orcinus contributors\nSPDX-License-Identifier: GPL-2.0-or-later\n-->\n')
        (OUT / name).write_text(f'{head}<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" '
                                f'viewBox="0 0 {self.w} {self.h}">\n' + "\n".join(self.parts) + "\n</svg>\n", encoding="utf8")


MODIFIED = [("config/game.ini", ".ini", "Modified", "3", "1", "modified", 2, "10:42"),
            ("docs/intro.md", ".md", "Renamed", "0", "0", "renamed", 2, "10:40"),
            ("docs/old.txt", ".txt", "Deleted", "0", "12", "deleted", 2, ""),
            ("src/enemy.cpp", ".cpp", "Added", "84", "0", "added", 2, "10:31"),
            ("src/player.cpp", ".cpp", "Modified", "3", "1", "modified", 1, "10:44")]
NEW = [("art/hero.psd", ".psd", "Unknown", "", "", "text", 0, "10:12"), ("notes.txt", ".txt", "Unknown", "", "", "text", 0, "09:58")]


def file_list(s, x, y, w, h, columns, checks, selected, lfs=False):
    """columns: (title, offset from the left, right-aligned)"""
    s.rect(x, y, w, h)
    s.rect(x, y, w, 24, "win")
    for title, offset, right in columns:
        s.text(x + offset, y + 17, title, anchor="end" if right else "start", size=12)
        if offset > 30 and not right:
            s.vline(x + offset - 8, y, 24)
    line = y + 24
    for name, rows in (("Modified Files (5)", MODIFIED), ("Not Versioned Files (2)", NEW)):
        if not rows:
            continue
        s.text(x + 8, line + 17, name, "modified", size=12, bold=True)
        s.hline(x + 160, line + 12, w - 170)
        line += 24
        for path, ext, status, plus, minus, color, state, time in rows:
            if path == selected:
                s.rect(x + 1, line, w - 2, 22, "sel", None, 0)
            left = x + 10
            if checks:
                s.check(left, line + 4, state)
                left += 22
            s.icon(left, line + 4)
            s.text(left + 20, line + 16, path, color, strike=status == "Deleted")
            values = {"Extension": ext, "Status": status, "Lines added": plus, "Lines removed": minus, "Added": plus, "Removed": minus,
                      "Last Modified": time, "LFS": "LFS" if lfs and ext == ".psd" else ""}
            for title, offset, right in columns[1:]:
                s.text(x + offset, line + 16, values[title], color, anchor="end" if right else "start")
            line += 22
        line += 4
    return line


def overview(c):
    s = Svg(960, 470, c)
    s.window("mygame – Working Tree")
    s.text(16, 54, "Branch:")
    s.text(68, 54, "main", "modified", bold=True)
    s.text(112, 54, "↑2 ↓0 origin/main", "dim")
    s.rect(716, 38, 228, 26)
    s.text(726, 56, "Filter…", "dim")
    file_list(s, 16, 72, 928, 286, [("Path", 10, False), ("Extension", 440, False), ("Status", 530, False), ("Lines added", 700, True),
                                    ("Lines removed", 810, True), ("Last Modified", 832, False)], False, "src/player.cpp")
    s.check(16, 370, 2)
    s.text(38, 382, "Show not versioned files")
    s.check(16, 392, 0)
    s.text(38, 404, "Show ignored files")
    s.text(944, 382, "Lines: +90 −14.  Modified 2, added 1, deleted 1, renamed 1, not versioned 2", "dim", anchor="end", size=12)
    s.button(16, 426, 110, "Refresh")
    s.button(712, 426, 110, "Commit…", default=True)
    s.button(834, 426, 110, "Close")
    # context menu
    entries = ["Compare with Base", "Show Changes as Unified Diff", None, "Commit…", "Revert…", None, "Show Log", "Open", "Open With…", "Show in View", None,
               "Copy to Clipboard        ›"]
    s.rect(250, 158, 230, 270, "btn")
    y = 164
    for i, entry in enumerate(entries):
        if entry is None:
            s.hline(258, y + 4, 214)
            y += 9
        else:
            s.text(280, y + 18, entry, bold=i == 0)
            y += 26
    return s


def compact_list(s, x, y, w, h, selected="src/player.cpp"):
    """The file list of the panel: check boxes, name, folder, status."""
    s.rect(x, y, w, h, "view", "line", 0)
    y += 2
    for name, rows in (("Modified Files (5)", MODIFIED), ("Not Versioned Files (2)", NEW)):
        if not rows:
            continue
        s.arrow(x + 13, y + 12)
        s.text(x + 24, y + 17, name, bold=True, size=12)
        y += 24
        for path, ext, status, plus, minus, color, state, time in rows:
            folder, _, name_only = path.rpartition("/")
            if path == selected:
                s.rect(x + 1, y, w - 2, 22, "sel", None, 0)
            s.check(x + 10, y + 4, state)
            s.icon(x + 32, y + 4)
            s.text(x + 52, y + 16, name_only, color, strike=status == "Deleted")
            s.text(x + 60 + len(name_only) * 7.4, y + 16, folder, "dim", size=12)
            s.text(x + w - 9, y + 16, {"Unknown": ""}.get(status, status), color, anchor="end", size=12)
            y += 22
        y += 6


def diff(s, x, y, w, h, hint=True, checks=True):
    """The changes of src/player.cpp with a check box each; the second one is not chosen."""
    s.rect(x, y, w, h)
    s.rect(x, y, w, 24, "win")
    s.text(x + 10, y + 17, "src/player.cpp", bold=True, size=12)
    if checks:
        s.text(x + w - 10, y + 17, "1 of 2 changes chosen", "dim", anchor="end", size=12)
    bottom = y + h
    y += 26
    hunks = ((2, "@@ -12,4 +12,4 @@ void Player::jump()", [(" ", "{"), ("-", "    const float height = 2.0f;"), ("+", "    const float height = 2.6f;"),
                                                              (" ", "    m_velocity.y = speedFor(height);"), (" ", "}")]),
             (0, "@@ -40,2 +40,4 @@ void Player::update(float delta)", [(" ", "    move(delta);"), ("+", "    qDebug() << \"position\" << m_position;"),
                                                                       ("+", "    qDebug() << \"velocity\" << m_velocity;"), (" ", "    animate(delta);")]))
    for state, title, lines in hunks:
        state = state if checks else 2
        if y + 24 > bottom:
            return
        s.rect(x + 1, y, w - 2, 24, "hunk", None, 0)
        if checks:
            s.check(x + 10, y + 5, state)
        s.text(x + (34 if checks else 10), y + 17, title, "text" if state else "dim", mono=True, size=12)
        y += 24
        for kind, line in lines:
            if y + 20 > bottom:
                return
            if kind != " " and state:
                s.rect(x + 1, y, w - 2, 20, "plusbg" if kind == "+" else "minusbg", None, 0)
            color = "dim" if not state else {"+": "plus", "-": "minus"}.get(kind, "text")
            s.text(x + 34, y + 15, kind + line, color, mono=True, size=12, strike=kind != " " and not state)
            y += 20
        y += 10
    if hint:
        s.text(x + 14, y + 14, "Unchecked changes stay in your file for a later commit.", "dim", size=12)


def panel_header(s, x, w):
    """Branch, commits to push and to pull, and the buttons. Commit is below the message."""
    s.combo(x + 8, 34, w - 104, "main", 30)
    s.text(x + w - 84, 54, "↑2 ↓0", bold=True)
    s.button(x + w - 36, 34, 28, "⧉", h=30)
    for i, name in enumerate(("Pull", "Push", "Sync")):
        s.button(x + 8 + i * 70, 72, 62, name)


def section(s, y, title, is_open, note="", w=329):
    """The header of a part that can be collapsed; @return where its content starts."""
    s.rect(0, y, w, 26, "title", "line", 0)
    shape = f"M9 {y + 11}l4 4l4-4" if is_open else f"M11 {y + 9}l4 4l-4 4"
    s.parts.append(f'<path d="{shape}" fill="none" stroke="{s.color("text")}" stroke-width="1.4"/>')
    s.text(26, y + 18, title, bold=True, size=12.5)
    s.text(w - 11, y + 18, note, "dim", anchor="end", size=12)
    return y + 26


def narrow_diff(s, y, h):
    """The diff in the panel: long lines are cut off, it scrolls."""
    s.rect(0, y, 329, h, "view", "line", 0)
    y += 1
    for state, title, lines in ((2, "void Player::jump()", (("-", "const float height = 2.0f;"), ("+", "const float height = 2.6f;"),
                                                            (" ", "m_velocity.y = speedFor(height);"))),
                                (0, "void Player::update(float delta)", ((" ", "move(delta);"), ("+", "qDebug() << \"position\" << m_po…"),
                                                                         ("+", "qDebug() << \"velocity\" << m_ve…")))):
        s.rect(1, y, 327, 22, "hunk", None, 0)
        s.check(10, y + 4, state)
        s.text(32, y + 16, title, "text" if state else "dim", mono=True, size=11.5)
        y += 22
        for kind, line in lines:
            if kind != " " and state:
                s.rect(1, y, 327, 19, "plusbg" if kind == "+" else "minusbg", None, 0)
            s.text(14, y + 14, kind, "dim" if not state else {"+": "plus", "-": "minus"}.get(kind, "text"), mono=True, size=11.5)
            s.text(32, y + 14, line, "dim" if not state else {"+": "plus", "-": "minus"}.get(kind, "text"), mono=True, size=11.5,
                   strike=kind != " " and not state)
            y += 19
        y += 5


def panel(c, diff_open=True, commit_open=True):
    """Docked at a side."""
    s = Svg(330, 760, c)
    s.rect(0, 0, 329, 759, "win", "line", 0)
    s.text(12, 21, "Git", bold=True)
    panel_header(s, 0, 330)
    bottom = 759 - 26                       # Last Commits
    commit = bottom - 26 - (158 if commit_open else 0)
    diff_top = commit - 26 - (170 if diff_open else 0)
    compact_list(s, 0, 108, 329, diff_top - 108)
    y = section(s, diff_top, "Diff", diff_open, "player.cpp, 1 of 2 chosen" if diff_open else "player.cpp")
    if diff_open:
        narrow_diff(s, y, 170)
    y = section(s, commit, "Commit", commit_open, "5 of 7 files, +90 −14")
    if commit_open:
        s.rect(8, y + 8, 313, 104)
        s.text(16, y + 27, "Make the player jump higher", mono=True, size=12)
        s.text(16, y + 59, "The first level needs it. The debug", mono=True, size=12)
        s.text(16, y + 76, "output stays here for now.", mono=True, size=12)
        s.text(314, y + 105, "27/72", "dim", anchor="end", size=11)
        s.check(8, y + 129, 0)
        s.text(30, y + 141, "Amend")
        s.combo(88, y + 122, 46, "↺")
        s.button(196, y + 122, 125, "Commit", menu=True, default=True)
    section(s, bottom, "Last Commits", False)
    return s


def panel_sections(c):
    """The same panel with different parts open."""
    s = Svg(1060, 800, c)
    for i, (title, args) in enumerate((("Default", (False, True)), ("With the diff", (True, True)), ("Only the files", (False, False)))):
        s.text(i * 365 + 165, 20, title, "dim", bold=True, anchor="middle")
        s.parts.append(f'<g transform="translate({i * 365},34)">{"".join(panel(c, *args).parts)}</g>')
    return s


def panel_wide(c):
    """Docked at the bottom, or detached: wide enough for the diff."""
    s = Svg(1100, 330, c)
    s.rect(0, 0, 1099, 329, "win", "line", 0)
    s.text(12, 21, "Git", bold=True)
    panel_header(s, 0, 330)
    s.rect(8, 108, 313, 146)
    s.text(16, 127, "Make the player jump higher", mono=True, size=12)
    s.text(16, 159, "The first level needs it. The debug", mono=True, size=12)
    s.text(16, 176, "output stays here for now.", mono=True, size=12)
    s.text(314, 247, "27/72", "dim", anchor="end", size=11)
    s.check(8, 270, 0)
    s.text(30, 282, "Amend")
    s.combo(88, 263, 46, "↺")
    s.button(196, 263, 125, "Commit", menu=True, default=True)
    s.text(12, 314, "5 of 7 files chosen", "dim", size=12)
    s.text(318, 314, "+90 −14", "dim", anchor="end", size=12)
    compact_list(s, 332, 8, 330, 312)
    diff(s, 670, 8, 421, 312, hint=False)
    return s


def workbench(c):
    """The panel in its place: Git, files, AI."""
    s = Svg(1240, 810, c)
    s.window("mygame – Orcinus")
    inner = panel(c)
    s.parts.append(f'<g transform="translate(0,38)">{"".join(inner.parts)}</g>')
    s.rect(336, 38, 560, 759, "view", "line", 0)
    s.text(348, 59, "mygame  ›  src", bold=True)
    s.hline(336, 68, 560)
    for i, (name, kind, color) in enumerate((("assets", "folder", None), ("levels", "folder", "warnline"), ("enemy.cpp", "file", "added"), ("enemy.h", "file", None),
                                             ("main.cpp", "file", None), ("player.cpp", "file", "warnline"), ("player.h", "file", None))):
        y = 78 + i * 26
        if name == "player.cpp":
            s.rect(337, y - 4, 558, 25, "sel", None, 0)
        s.icon(350, y, kind)
        if color:
            s.parts.append(f'<circle cx="362" cy="{y + 12}" r="4.5" fill="{s.color(color)}"/>')
        s.text(374, y + 12, name)
    s.rect(902, 38, 337, 759, "win", "line", 0)
    s.text(914, 59, "AI Assistant", bold=True)
    s.rect(912, 72, 317, 636)
    s.text(924, 98, "The jump height is now 2.6. I left two", size=12)
    s.text(924, 115, "debug lines in update() for you to check.", size=12)
    s.rect(912, 718, 317, 64)
    s.text(924, 740, "Message…", "dim")
    return s


def commit_dialog(c, lfs=False):
    s = Svg(1100, 760, c)
    s.window("mygame – Commit")
    s.text(16, 56, "Commit to:")
    s.text(90, 56, "main", bold=True)
    s.check(150, 45, 0)
    s.text(172, 56, "new branch")
    s.combo(868, 40, 216, "Recent messages", 26)
    s.rect(16, 74, 1068, 100)
    s.text(26, 94, "Make the player jump higher", mono=True)
    s.text(26, 128, "The first level needs it. The debug output stays here for now.", mono=True)
    s.text(1074, 166, "27/72", "dim", anchor="end", size=12)
    s.check(16, 186, 0)
    s.text(38, 198, "Amend last commit")
    s.hline(16, 214, 1068)
    top = 226
    if lfs:
        s.rect(16, 226, 1068, 54, "warn", "warnline")
        s.text(30, 249, "art/hero.psd (212 MB) should go to Git LFS, but Git LFS is not set up in this repository.", bold=True)
        s.text(30, 268, "Without it the file would become a permanent part of the history, and many servers would refuse the push.")
        s.button(942, 239, 130, "Set Up LFS")
        top = 292
    s.text(16, top + 14, "Check:")
    x = 66
    for name, on in (("All", 1), ("None", 1), ("Versioned", 1), ("Not versioned", 1), ("Added", 1), ("Deleted", 1), ("Modified", 1)):
        s.text(x, top + 14, name, "modified" if on else "dim", bold=True)
        x += len(name) * 8 + 16
    height = 686 - top - 26
    global NEW
    saved = NEW
    if lfs:
        NEW = [NEW[0][:6] + (2,) + NEW[0][7:], NEW[1]]
    columns = [("Path", 10, False), ("Status", 258, False), ("Added", 390, True), ("Removed", 458, True)]
    if lfs:
        columns.append(("LFS", 478, False))
    file_list(s, 16, top + 24, 526, height, columns, True, "art/hero.psd" if lfs else "src/player.cpp", lfs)
    NEW = saved
    s.rect(552, top + 24, 532, height)
    if lfs:
        s.text(570, top + 54, "art/hero.psd", bold=True)
        s.text(570, top + 80, "Binary file, 212 MB, not versioned yet")
        s.text(570, top + 102, "Goes to: Git LFS (rule *.psd in .gitattributes)")
        s.rect(570, top + 120, 200, 150, "alt")
        s.text(670, top + 200, "Preview", "dim", anchor="middle")
    else:
        diff(s, 552, top + 24, 532, height)
    s.check(16, 696, 2)
    s.text(38, 708, "Show not versioned files")
    s.text(542, 708, "6 files chosen, 7 in total" if lfs else "5 files chosen, 7 in total", "dim", anchor="end", size=12)
    s.button(850, 720, 130, "Commit", menu=True, default=True)
    s.button(990, 720, 94, "Close")
    if not lfs:
        s.rect(830, 626, 150, 88, "btn")
        for i, name in enumerate(("Commit", "Commit and Stay", "Commit and Push")):
            s.text(846, 648 + i * 27, name, bold=i == 0)
    return s


def lfs_menu(c):
    s = Svg(760, 330, c)
    s.rect(0, 0, 759, 329, "win", "line", 0)
    s.text(16, 24, "A file that is not versioned yet", bold=True)
    s.rect(16, 36, 300, 160, "btn")
    for i, name in enumerate(("Git Commit…", "Git Add", "Git Ignore", "Git Ignore All *.psd", "Store All *.psd in Git LFS")):
        s.text(34, 60 + i * 30, name, bold=i == 4)
    s.text(16, 226, "The last one writes the rule to .gitattributes.", "dim", size=12)
    s.text(396, 24, "A lockable file", bold=True)
    s.rect(396, 36, 300, 160, "btn")
    for i, name in enumerate(("Git Commit…", "Git Revert…", "Show Log", "LFS                              ›")):
        s.text(414, 60 + i * 30, name, bold=i == 3)
    s.rect(560, 144, 184, 100, "btn")
    for i, name in enumerate(("Lock", "Unlock", "Show Locks…")):
        s.text(576, 168 + i * 30, name, "dim" if i == 1 else "text")
    s.icon(396, 262, "lock")
    s.text(416, 273, "art/hero.psd")
    s.text(516, 273, "locked by Kim since yesterday", "dim")
    s.text(396, 298, "Before it is locked, git-lfs keeps the file read-only.", "dim", size=12)
    return s


def revert_dialog(c):
    s = Svg(1100, 620, c)
    s.window("mygame – Revert")
    s.text(16, 58, "The changes of the checked files are undone. The files go to the trash first, so nothing is lost.")
    s.text(16, 84, "Check:")
    x = 66
    for name in ("All", "None", "Added", "Deleted", "Modified"):
        s.text(x, 84, name, "modified", bold=True)
        x += len(name) * 8 + 16
    global NEW, MODIFIED
    saved = NEW, MODIFIED
    NEW = []
    MODIFIED = [row[:6] + (0 if row[0] == "src/player.cpp" else 2,) + row[7:] for row in MODIFIED]
    columns = [("Path", 10, False), ("Status", 258, False), ("Added", 390, True), ("Removed", 458, True)]
    file_list(s, 16, 96, 526, 440, columns, True, "src/player.cpp")
    NEW, MODIFIED = saved
    s.rect(552, 96, 532, 440)
    diff(s, 552, 96, 532, 440, hint=False, checks=False)
    s.check(16, 548, 0)
    s.text(38, 560, "Delete added files (otherwise they stay as untracked files)")
    s.text(542, 560, "4 of 5 files checked", "dim", anchor="end", size=12)
    s.button(850, 578, 130, "Revert", default=True)
    s.button(990, 578, 94, "Cancel")
    return s


def git_menu(c):
    s = Svg(820, 400, c)
    s.rect(0, 0, 819, 399, "win", "line", 0)
    s.text(16, 24, "Context menu of the view", bold=True)
    s.rect(16, 36, 250, 160, "btn")
    for i, name in enumerate(("Open", "…", "Git Commit…", "Git                         ›", "…")):
        s.text(34, 60 + i * 30, name, "dim" if name in ("Open", "…") else "text", bold=i == 3)
    s.rect(250, 116, 300, 270, "btn")
    items = ("Check for Modifications…", "Revert…", "Undo Add", "Stop Versioning (Keep File)", "—",
             "Add", "Ignore", "Ignore All *.log", "—", "LFS                               ›")
    yy = 140
    for name in items:
        if name == "—":
            s.hline(258, yy - 12, 284)
            yy += 8
            continue
        s.text(268, yy, name, bold=name in ("Revert…", "Undo Add", "Stop Versioning (Keep File)"))
        yy += 28
    s.text(580, 140, "Only what fits the chosen files:", "dim", size=12)
    s.text(580, 160, "Revert… for changed ones,", "dim", size=12)
    s.text(580, 180, "Undo Add for added ones,", "dim", size=12)
    s.text(580, 200, "Stop Versioning for versioned ones,", "dim", size=12)
    s.text(580, 220, "Add / Ignore for untracked ones.", "dim", size=12)
    s.text(580, 250, "The panel's file list has the", "dim", size=12)
    s.text(580, 270, "same entries.", "dim", size=12)
    return s


def stash(c):
    s = Svg(1000, 560, c)
    s.rect(0, 0, 999, 559, "win", "line", 0)
    s.text(16, 24, "Menu Git", bold=True)
    s.rect(16, 36, 220, 220, "btn")
    for i, name in enumerate(("Commit…", "Check for Modifications…", "—", "Fetch", "Pull", "Push", "Branches          ›", "Stash             ›")):
        if name == "—":
            continue
        s.text(34, 60 + i * 26, name, bold=i == 7)
    s.rect(220, 222, 360, 150, "btn")
    s.text(238, 246, "Stash Changes…")
    s.hline(228, 256, 344)
    s.text(238, 278, "Try the new jump", bold=True)
    s.text(566, 278, "main, 2 hours ago", "dim", anchor="end", size=12)
    s.text(238, 304, "New menu layout", bold=True)
    s.text(566, 304, "feature/menu, yesterday", "dim", anchor="end", size=12)
    s.hline(228, 316, 344)
    s.text(238, 340, "Delete Stash                              ›")
    s.text(600, 270, "A click pops the stash: its changes", "dim", size=12)
    s.text(600, 288, "are back, and it leaves the list.", "dim", size=12)
    s.text(600, 306, "If it conflicts, it stays here.", "dim", size=12)

    s.text(16, 410, "Stash Changes… (with the diff on the right, as in Revert…)", bold=True)
    s.rect(16, 422, 470, 126, "win", "line", 6)
    s.text(30, 446, "Name:")
    s.rect(80, 430, 390, 24)
    s.text(90, 447, "Changes on main", "dim")
    s.check(30, 462, 2)
    s.text(52, 474, "src/player.cpp")
    s.check(30, 484, 0)
    s.text(52, 496, "src/new.cpp")
    s.text(180, 496, "Untracked", "dim")
    s.text(30, 527, "1 of 2 files checked", "dim", size=12)
    s.button(260, 508, 120, "Stash", default=True)
    s.button(390, 508, 80, "Cancel")

    s.text(516, 410, "Switching the branch fails", bold=True)
    s.rect(516, 422, 468, 126, "win", "line", 6)
    s.text(530, 446, "Switching the branch of mygame failed", bold=True)
    s.text(530, 468, "Your changes to these files are not committed yet")
    s.text(530, 486, "and would be overwritten: src/app.py.")
    s.button(530, 508, 180, "Stash and Switch", default=True)
    s.button(720, 508, 160, "Ask the AI Assistant")
    s.button(890, 508, 80, "Close")
    return s


def merge(c):
    s = Svg(1000, 600, c)
    s.rect(0, 0, 999, 599, "win", "line", 0)
    s.text(16, 24, "Branches → Merge…", bold=True)
    s.rect(16, 36, 470, 250, "win", "line", 6)
    s.text(30, 64, "Merge into main:")
    s.combo(150, 48, 320, "feature/jump", 26)
    s.text(150, 96, "Brings 3 commits into main.", "dim")
    s.check(30, 116, 0)
    s.text(52, 128, "Always create a merge commit (no fast forward)")
    s.check(30, 144, 0)
    s.text(52, 156, "Squash: take the changes as one, commit them yourself")
    s.rect(30, 176, 440, 50, "warn", "warnline")
    s.text(42, 196, "3 files have changes that are not committed.")
    s.text(42, 215, "Commit them first, so a conflict cannot mix them up.")
    s.button(270, 242, 110, "Merge", default=True)
    s.button(390, 242, 80, "Cancel")

    s.text(516, 24, "Panel while a merge is in progress", bold=True)
    s.rect(516, 36, 468, 110, "view")
    s.icon(530, 50, "folder")
    s.text(552, 62, "main", bold=True)
    s.rect(526, 76, 448, 60, "warn", "warnline")
    s.text(538, 96, "Merging feature/jump into main. Resolve the conflicts,")
    s.text(538, 114, "then commit.")
    s.button(850, 100, 114, "Abort Merge", h=26)

    s.text(16, 320, "Context menu of a file with conflicts", bold=True)
    s.rect(16, 332, 400, 220, "btn")
    items = ("Edit Conflicts…", "Use the Version of main", "Use the Version of feature/jump", "Mark as Resolved", "—", "Compare with Base", "Open")
    yy = 356
    for name in items:
        if name == "—":
            s.hline(24, yy - 12, 384)
            yy += 8
            continue
        s.text(34, yy, name, bold=yy == 356)
        yy += 30
    s.text(440, 356, "Edit Conflicts opens the merge program set in git (merge.tool), otherwise KDiff3 or Meld.", "dim", size=12)
    s.text(440, 380, "\"Use the Version of …\" names the branches: \"mine\" and \"theirs\" are easily mixed up.", "dim", size=12)
    s.text(440, 404, "Mark as Resolved refuses while the file still has conflict markers.", "dim", size=12)
    s.text(440, 428, "After a stash that conflicts: \"the Current Version\" and \"the Incoming Version\".", "dim", size=12)
    s.text(440, 452, "Checking the file in the commit window resolves it as well (as before).", "dim", size=12)
    return s


def tags(c):
    s = Svg(1000, 300, c)
    s.rect(0, 0, 999, 299, "win", "line", 0)
    s.text(16, 24, "Branches → New Branch…", bold=True)
    s.rect(16, 36, 470, 200, "win", "line", 6)
    s.text(30, 64, "Name:")
    s.rect(110, 48, 360, 26)
    s.text(120, 66, "feature/jump")
    s.text(30, 100, "Start at:")
    s.combo(110, 84, 360, "The current commit (main)", 26)
    s.text(110, 130, "or a branch, a remote branch, a tag", "dim", size=12)
    s.check(110, 146, 2)
    s.text(132, 158, "Switch to the new branch")
    s.button(250, 194, 130, "Create", default=True)
    s.button(390, 194, 80, "Cancel")

    s.text(516, 24, "Branches → New Tag…", bold=True)
    s.rect(516, 36, 468, 200, "win", "line", 6)
    s.text(530, 64, "Name:")
    s.rect(610, 48, 360, 26)
    s.text(620, 66, "v1.0")
    s.text(530, 100, "Message:")
    s.rect(610, 84, 360, 50)
    s.text(620, 102, "First release (optional)", "dim")
    s.text(610, 152, "Tags the current commit of main.", "dim", size=12)
    s.check(610, 162, 2)
    s.text(632, 174, "Push the tag to origin")
    s.button(750, 194, 130, "Create Tag", default=True)
    s.button(890, 194, 80, "Cancel")
    s.text(16, 270, "The log gets \"Create Branch Here…\" and \"Create Tag Here…\" with the same dialogs.", "dim", size=12)
    return s


for variant, palette in (("light", LIGHT), ("dark", DARK)):
    overview(palette).save(f"overview-{variant}.svg")
    panel_sections(palette).save(f"panel-{variant}.svg")
    panel_wide(palette).save(f"panel-wide-{variant}.svg")
    workbench(palette).save(f"workbench-{variant}.svg")
    commit_dialog(palette).save(f"commit-{variant}.svg")
    commit_dialog(palette, lfs=True).save(f"commit-lfs-{variant}.svg")
    lfs_menu(palette).save(f"lfs-menu-{variant}.svg")
    revert_dialog(palette).save(f"revert-{variant}.svg")
    git_menu(palette).save(f"git-menu-{variant}.svg")
    stash(palette).save(f"stash-{variant}.svg")
    merge(palette).save(f"merge-{variant}.svg")
    tags(palette).save(f"tags-{variant}.svg")
