"""Port-only (the personal build): checks the code conventions a formatter can't, over the files format.py formats.

- No pointer parameter defaults to nullptr: an optional borrowed parameter is `MCOptionalRef<T> x = std::nullopt`
  (lib/MCOptionalRef.h), so code can't keep a pointer to something that vanishes. Raw pointers stay only where an API
  needs them; the editor's MFC dialogs and records take their parent and database that way, so the editor is exempt.

Usage:
    python scripts/ci/conventions.py                 # report every break; exit 1 if any
    python scripts/ci/conventions.py object/ gui/updisp.cpp   # only these (relative to src/lib/MCCore, or the repo)

windows.yml's checks job runs it beside format.py and sync_projects.py.
"""
import argparse
import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FORMAT_SCRIPT = os.path.join(HERE, "format.py")


def load_format():
    """format.py, for its file list (its roots, extensions and skipped folders), loaded by path: `python -I` leaves this
    folder off sys.path."""
    spec = importlib.util.spec_from_file_location("ci_format", FORMAT_SCRIPT)
    if spec is None or spec.loader is None:
        sys.exit(f"conventions: can't load {FORMAT_SCRIPT} for its file list")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


ci_format = load_format()

REPO = ci_format.REPO
# MFC's own signatures (CWnd* pParent = nullptr, CDaoDatabase* pDatabase = nullptr).
EXEMPT = [os.path.join(REPO, "src", "apps", "MCEditor")]

# A parameter of pointer type (to any depth) defaulting to nullptr or NULL, closed by the next parameter or the list's
# end. Members (`T* x = nullptr;`) and template arguments end otherwise and don't match.
NULLPTR_DEFAULT = re.compile(
    r"\b[A-Za-z_][\w:<>]*\s*(?:\*\s*)+(?:const\s+)?[A-Za-z_]\w*\s*=\s*(?:nullptr|NULL)\s*(?=[,)])")
# Raw string literals (R"delim(...)delim", over lines, quotes inside), string and character literals and both kinds of
# comment, in one left-to-right pass, so whichever starts first wins: a "/*" in a // comment or in a string
# ("vfx/*.cpp") opens nothing, and a "//" in a string ("http://") comments nothing out.
LITERAL_OR_COMMENT = re.compile(
    r'\b(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/',
    re.DOTALL)
NOT_NEWLINE = re.compile(r"[^\n]")


def blank_comments(text):
    """The text with its comments and literals blanked (newlines kept), so a pattern in a comment or a string isn't a
    break and lines still count."""
    return LITERAL_OR_COMMENT.sub(lambda match: NOT_NEWLINE.sub(" ", match.group(0)), text)


def breaks(path):
    """(line, text) for each pointer parameter defaulting to nullptr in the file."""
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = blank_comments(f.read())
    return [(text.count("\n", 0, m.start()) + 1, " ".join(m.group(0).split())) for m in NULLPTR_DEFAULT.finditer(text)]


def main():
    parser = argparse.ArgumentParser(description="Checks the code conventions a formatter can't.")
    parser.add_argument("paths", nargs="*", help="files or folders (default: everything format.py covers)")
    args = parser.parse_args()

    files = [f for f in ci_format.expand(args.paths) if not any(f.startswith(e + os.sep) for e in EXEMPT)]
    found = 0
    for path in files:
        for line, text in breaks(path):
            found += 1
            print(f"{os.path.relpath(path, REPO)}:{line}: a pointer parameter defaults to nullptr ({text}): take an "
                  "MCOptionalRef<T> = std::nullopt (lib/MCOptionalRef.h)")
    print(f"{found} convention breaks in {len(files)} files")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
