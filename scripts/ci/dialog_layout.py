"""Port-only: checks that the map editor's dialog boxes (src/apps/MCEditor/MCEditor.rc) follow one layout.

The layout, in dialog units (a quarter of the font's average letter across, an eighth of its height down):

- MARGIN (12) of the box's ground on every side of what it holds, and between two groups of controls.
- One scale of gaps: CLOSE (4) between a caption and its field, two rows of a group and two buttons; APART (8) between
  two columns; MARGIN between groups.
- One height a kind of control (HEIGHTS): a field, a drop-down list and a button are as tall as each other, so a row of
  them lines up; captions and choices beside a field share its middle.
- Columns: two controls start at the same place across or at least APART from each other, never nearly the same.
- The buttons that close a box are BUTTON_WIDTH wide, CLOSE from each other, at its foot, the last at its right margin.
- A banner (a picture as wide as the box) fills its top; the margin starts under it.
- Every drop-down list opens in the theme's look: its lines are drawn by DialogTheme.cpp (THEMED_LIST).
- A caption has no colon.
- No box is taller than TALLEST: at Windows' 150% it still fits a screen 900 pixels tall, above the task bar.
- No frames: a group box is its caption alone (DialogTheme.cpp), round the choices it names.

A resizable box (AFX_DIALOG_LAYOUT) is checked at its smallest. A dialog that is a part of another (WS_CHILD) has no
margin. EXEMPT boxes hold no controls of the layout's.

Usage:
    python scripts/ci/dialog_layout.py               # report every break; exit 1 if any
    python scripts/ci/dialog_layout.py <file.rc>     # another file

windows.yml's checks job runs it beside conventions.py.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RC = os.path.join(HERE, "..", "..", "src", "apps", "MCEditor", "MCEditor.rc")

MARGIN = 12
APART = 8
CLOSE = 4
BUTTON_WIDTH = 60
FIELD_HEIGHT = 14
CHOICE_HEIGHT = 10
TEXT_HEIGHT = 8
TALLEST = 260
CLOSING = ("IDOK", "IDCANCEL", "IDC_YES", "IDC_APPLY")
EXEMPT = ("IDD_SPLASH_DIALOG",)

# Every dialog's first line, also one DIALOG can't read.
DECLARED = re.compile(r"^(IDD_\w+) DIALOG", re.MULTILINE)
DIALOG = re.compile(r"^(IDD_\w+) DIALOG(?:EX)? 0, 0, (\d+), (\d+)\n(.*?)^BEGIN\n(.*?)^END", re.DOTALL | re.MULTILINE)
CONTROL = re.compile(r'^    CONTROL ("(?:[^"]|"")*"|\w+), ([\w +]+), "(\w+)", ([^,]*(?:\|[^,]*)*), '
                     r"(\d+), (\d+), (\d+), (\d+)", re.MULTILINE)


class Control:
    """One control: its text, id, kind (HEIGHTS' keys and the ones of any height) and box."""

    def __init__(self, found):
        self.text, self.id, window_class, style = found.group(1).strip('"'), found.group(2), found.group(3), found.group(4)
        self.x, self.y, self.width, self.height = (int(value) for value in found.group(5, 6, 7, 8))
        self.style = style
        self.kind = self.kind_of(window_class, style)

        # A drop-down list's height is its open list's.
        if self.kind == "drop-down list":
            self.height = FIELD_HEIGHT

    @staticmethod
    def kind_of(window_class, style):
        if window_class == "Button":
            if "BS_GROUPBOX" in style:
                return "group"
            return "choice" if "RADIOBUTTON" in style or "CHECKBOX" in style else "button"
        if window_class == "Edit":
            return "text box" if "ES_MULTILINE" in style else "field"
        if window_class == "ComboBox":
            return "drop-down list"
        if window_class == "Static":
            if "SS_ICON" in style or "SS_OWNERDRAW" in style or "SS_BLACKFRAME" in style:
                return "picture"
            if "SS_ETCHEDHORZ" in style:
                return "line"
            if "NOT WS_VISIBLE" in style:
                return "place"
            return "field" if "SS_CENTERIMAGE" in style else "text"
        return "slider" if window_class == "msctls_trackbar32" else "list"

    @property
    def right(self):
        return self.x + self.width

    @property
    def bottom(self):
        return self.y + self.height

    @property
    def middle(self):
        return self.y + self.height / 2

    def __str__(self):
        return f"{self.kind} {self.id if self.id != 'IDC_STATIC' else repr(self.text)}"


# A drop-down list whose lines the theme draws (DROP_DOWN_STYLE in DialogTheme.h).
THEMED_LIST = ("CBS_OWNERDRAWFIXED", "CBS_HASSTRINGS")
HEIGHTS = {"field": FIELD_HEIGHT, "drop-down list": FIELD_HEIGHT, "button": FIELD_HEIGHT, "slider": FIELD_HEIGHT,
           "choice": CHOICE_HEIGHT}


def breaks_of(name, width, height, style, body):
    """Every break of the layout in one dialog, as text."""
    controls = [Control(found) for found in CONTROL.finditer(body)]
    found = []

    if len(controls) != body.count("    CONTROL "):
        found.append("a control's line can't be read")

    if not controls:
        return found + ["it holds no control"]

    if height > TALLEST:
        found.append(f"it is {height} tall, more than {TALLEST}")

    # The margins: what the box holds reaches each one, and nothing passes it.
    margin = 0 if "WS_CHILD" in style else MARGIN
    banners = [c for c in controls if c.kind == "picture" and (c.x, c.y, c.width) == (0, 0, width)]
    controls = [c for c in controls if c not in banners]
    top = max((c.bottom for c in banners), default=0)
    for side, reached, wanted in (("left", min(c.x for c in controls), margin),
                                  ("top", min(c.y for c in controls) - top, margin),
                                  ("right", width - max(c.right for c in controls), margin),
                                  ("bottom", height - max(c.bottom for c in controls), margin)):
        if reached != wanted and not (margin == 0 and reached > 0):
            found.append(f"its {side} margin is {reached}, not {wanted}")

    for control in controls:
        if control.kind == "drop-down list" and not all(part in control.style for part in THEMED_LIST):
            found.append(f"{control} isn't drawn by the theme ({', '.join(THEMED_LIST)})")

        wanted = HEIGHTS.get(control.kind)

        if wanted is not None and control.height != wanted:
            found.append(f"{control} is {control.height} tall, not {wanted}")

        if control.kind == "text" and control.text.endswith(":"):
            found.append(f"{control} ends with a colon")

        if control.kind == "text" and control.height % TEXT_HEIGHT != 0:
            found.append(f"{control} is {control.height} tall, not whole lines of {TEXT_HEIGHT}")

    # The columns: no two controls start nearly at one place, and what shares a row shares its middle.
    placed = [c for c in controls if c.kind != "group"]
    for i, one in enumerate(controls):
        for other in controls[i + 1:]:
            if 0 < abs(one.x - other.x) < APART:
                found.append(f"{one} starts at {one.x} and {other} at {other.x}")

    for i, one in enumerate(placed):
        for other in placed[i + 1:]:
            across = min(one.right, other.right) - max(one.x, other.x)
            down = min(one.bottom, other.bottom) - max(one.y, other.y)

            if across > 0 and down > 0:
                found.append(f"{one} lies over {other}")
            elif across <= 0 and down > 0 and one.kind in HEIGHTS and other.kind in HEIGHTS:
                stacked = [c for c in placed if c.kind == "choice" and c.x in (one.x, other.x)]

                if one.middle != other.middle and len(stacked) < 2:
                    found.append(f"{one} and {other} share a row but not its middle ({one.middle}, {other.middle})")

            if across > 0 and -CLOSE < down <= 0 and "choice" not in (one.kind, other.kind):
                found.append(f"{one} and {other} are {-down} apart, less than {CLOSE}")

    for group in (c for c in controls if c.kind == "group"):
        held = [c for c in placed if group.y < c.middle < group.bottom and group.x <= c.x < group.right]

        if not held or min(c.x for c in held) != group.x or min(c.y for c in held) != group.y + TEXT_HEIGHT + CLOSE:
            found.append(f"{group}'s first choice isn't under its caption's start, {CLOSE} below it")

    # The buttons that close it.
    closing = sorted((c for c in controls if c.id in CLOSING), key=lambda c: c.x)
    if len({c.y for c in closing}) > 1 and len({c.x for c in closing}) > 1:
        found.append(f"{closing[0]} and {closing[-1]} are on different rows")
    elif len({c.y for c in closing}) == 1:
        if closing[-1].right != width - margin or closing[-1].bottom != height - margin:
            found.append(f"{closing[-1]} isn't at its foot's right end")

        for one, other in zip(closing, closing[1:]):
            if other.x - one.right != CLOSE:
                found.append(f"{one} and {other} are {other.x - one.right} apart, not {CLOSE}")

        found += [f"{c} is {c.width} wide, not {BUTTON_WIDTH}" for c in closing
                  if c.width != BUTTON_WIDTH and c.width != width - 2 * margin]

    return found


def main(path):
    with open(path, encoding="latin-1") as file:
        text = file.read()

    dialogs = DIALOG.findall(text)
    count = 0

    for name in sorted(set(DECLARED.findall(text)) - {found[0] for found in dialogs}):
        print(f"{name}: its first lines can't be read")
        count += 1

    for name, width, height, style, body in dialogs:
        if name in EXEMPT:
            continue

        for text in breaks_of(name, int(width), int(height), style, body):
            print(f"{name}: {text}")
            count += 1

    print(f"{count} layout breaks in {len(dialogs)} dialog boxes")
    return 1 if count != 0 or not dialogs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else RC))
