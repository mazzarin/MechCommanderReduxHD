"""Port-only (the personal build): checks the code conventions a formatter can't, over the files format.py formats.

- No pointer parameter defaults to nullptr: an optional borrowed parameter is `MCOptionalRef<T> x = std::nullopt`
  (lib/MCOptionalRef.h), so code can't keep a pointer to something that vanishes. Raw pointers stay only where an API
  needs them; the editor's MFC dialogs and records take their parent and database that way, so the editor is exempt.
- No two of the tests that run at once open one port: the other's host is taken for the test's own, or it can't host at
  all. A test in a process of its own (TEST_CASE_ISOLATED) runs beside every other; the rest share a process and run in
  turn, so may share a port. A port counts as a test's where the test names it or a constant of its file that holds it;
  one only a helper holds counts as its whole file's.
- No header that many files include brings in one that changes often, nor a big file one that every commit changes
  (REFUSED_INCLUDES): each change of it would compile them all again.
- No long in the game, nor atol and its like, which hand one back: a long is 4 bytes on Windows and in the 1998 files,
  and 8 on a Mac, so one read, written or sent as bytes is right on one of them alone. The tests and LONG_ALLOWED may
  have one. The map editor's own are its database's; its stand-ins for MFC's files (portable/PortableFile.h) refuse one.
- No box of the map editor gives a field the keys by SetFocus, which leaves its text unselected, so what is typed adds to
  the text refused: GotoDlgCtrl selects it.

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
# The tests' folder, its test cases (each to its closing brace, at a line's start) and the constants beside them.
TESTS = os.path.join(REPO, "src", "apps", "MCRedux", "tests")
TEST_CASE = re.compile(r"^TEST_CASE(_ISOLATED)?\((.*?)^\{(.*?)^\}", re.DOTALL | re.MULTILINE)
CONSTANT = re.compile(r"\bconstexpr\s+[\w:<>]+\s+(\w+)\s*=\s*([^;]*);")
# The ports the tests take, alone or after an address ("127.0.0.1:29131"); not the game's own (28800), which they open
# only on a loopback in the process.
PORT = re.compile(r"(?<![\w.])2[89]\d{3}(?![\w.])")
GAME_PORT = "28800"
# The includes refused: the header, where, but for which file, and what to do instead.
REFUSED_INCLUDES = [
    ("linkup/MCSessionManager.h", os.path.join(REPO, "src", "lib", "MCCore", "network", "MCMultiPlayer.h"), None,
     "some 200 files include this one, which needs only the class's name: include it where it's used"),
    ("MCVersion.h", TESTS, os.path.join(TESTS, "VersionTests.cpp"),
     "every commit changes it: take the version from MCTestVersion.h"),
]
# Where no long is, and the files there whose long is another's: Windows' flags and error codes, RmlUi's interface,
# and curl's options.
LONG_REFUSED = [os.path.join(REPO, "src", "lib", "MCCore"), os.path.join(REPO, "src", "apps", "MCRedux")]
LONG_ALLOWED = re.compile(r"(?:Win\.cpp|/MCSetupRun\.h|/MCSdlDirect3D\.cpp|/(?:MCRmlSystem|MCCurl)\.(?:cpp|h))$")
# long long is 8 bytes everywhere.
LONG = re.compile(r"\b(?<!long )long\b(?! long)|\b(?:atol|strtou?l|wcstou?l|stou?l)\b(?=\s*\()")
# A box's own field that takes the keys; not one of another box's, which GotoDlgCtrl doesn't reach.
SET_FOCUS = re.compile(r"(?<![\w>.])GetDlgItem\(\w+\)\s*->\s*SetFocus\(\)")
INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)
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


def blank_only_comments(text):
    """The text with its comments blanked, its literals kept."""
    return LITERAL_OR_COMMENT.sub(
        lambda match: NOT_NEWLINE.sub(" ", match.group(0)) if match.group(0).startswith("/") else match.group(0), text)


def refused_includes(path):
    """(line, header, why) for each include the file may not have."""
    rules = [(header, why) for header, where, but, why in REFUSED_INCLUDES
             if (path == where or path.startswith(where + os.sep)) and path != but]
    if not rules:
        return []
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = blank_only_comments(f.read())
    return [(text.count("\n", 0, m.start(1)) + 1, header, why)
            for m in INCLUDE.finditer(text) for header, why in rules if m.group(1) == header]


def longs(path):
    """(line, text) for each long in the file, unless it may have them."""
    if (not any(path.startswith(folder + os.sep) for folder in LONG_REFUSED) or path.startswith(TESTS + os.sep) or
            LONG_ALLOWED.search(path.replace(os.sep, "/"))):
        return []
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = blank_comments(f.read())
    return [(text.count("\n", 0, m.start()) + 1,
             f"{m.group(0)}: a long is 4 bytes on Windows and 8 on a Mac: take an int32_t or int64_t")
            for m in LONG.finditer(text)]


def ports_in(text):
    return {m.group(0) for m in PORT.finditer(text)} - {GAME_PORT}


def port_holders(path):
    """(port, who, line, runs beside others) for each port the file's tests open, and those only its helpers do."""
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = blank_only_comments(f.read())
    outside = TEST_CASE.sub(lambda match: NOT_NEWLINE.sub(" ", match.group(0)), text)
    constants = {m.group(1): ports_in(m.group(2)) for m in CONSTANT.finditer(outside)}
    holders = []
    for case in TEST_CASE.finditer(text):
        ports = ports_in(case.group(3))
        for word in set(re.findall(r"\w+", case.group(3))) & constants.keys():
            ports |= constants[word]
        name = "".join(re.findall(r'"((?:\\.|[^"\\])*)"', case.group(2)))
        line = text.count("\n", 0, case.start()) + 1
        holders += [(port, f'"{name}"', line, case.group(1) is not None) for port in ports]
    held = {port for port, *_ in holders}
    # A helper runs beside other tests' processes if any test of its file does; a header's may be any test's.
    beside_others = path.endswith(".h") or any(case.group(1) for case in TEST_CASE.finditer(text))
    for match in PORT.finditer(outside):
        if match.group(0) not in held | {GAME_PORT}:
            holders.append((match.group(0), "a helper", outside.count("\n", 0, match.start()) + 1, beside_others))
            held.add(match.group(0))
    return holders


def shared_ports(files):
    """(path, line, text) for each port two tests may open at once, naming both."""
    holders = {}
    for path in files:
        for port, who, line, beside_others in port_holders(path):
            holders.setdefault(port, []).append((path, line, who, beside_others))
    for port, held in sorted(holders.items()):
        if len(held) > 1 and any(beside_others for *_, beside_others in held):
            (path, line, who, _), *others = held
            also = ", ".join(f"{other} ({os.path.relpath(at, REPO)}:{on})" for at, on, other, _ in others)
            yield path, line, f"port {port} is {who}'s, and {also}'s: give one of them a port of its own"


def breaks(path):
    """(line, text) for each pointer parameter defaulting to nullptr in the file."""
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = blank_comments(f.read())
    return [(text.count("\n", 0, m.start()) + 1, " ".join(m.group(0).split())) for m in NULLPTR_DEFAULT.finditer(text)]


def unselected(path):
    """(line, text) for each field of a box of the editor's that takes the keys without its text selected."""
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = blank_comments(f.read())
    return [(text.count("\n", 0, m.start()) + 1,
             f"{m.group(0)} leaves the text unselected, so what is typed adds to it: GotoDlgCtrl(GetDlgItem(...))")
            for m in SET_FOCUS.finditer(text)]


def main():
    parser = argparse.ArgumentParser(description="Checks the code conventions a formatter can't.")
    parser.add_argument("paths", nargs="*", help="files or folders (default: everything format.py covers)")
    args = parser.parse_args()

    files = [f for f in ci_format.expand(args.paths) if not any(f.startswith(e + os.sep) for e in EXEMPT)]
    found = 0
    for path in files:
        for line, text in longs(path):
            found += 1
            print(f"{os.path.relpath(path, REPO)}:{line}: {text}")
        for line, text in breaks(path):
            found += 1
            print(f"{os.path.relpath(path, REPO)}:{line}: a pointer parameter defaults to nullptr ({text}): take an "
                  "MCOptionalRef<T> = std::nullopt (lib/MCOptionalRef.h)")
        for line, header, why in refused_includes(path):
            found += 1
            print(f"{os.path.relpath(path, REPO)}:{line}: includes {header}: {why}")
    # The editor, exempt from the rest, whichever files are asked for.
    for path in ci_format.expand(EXEMPT):
        for line, text in unselected(path):
            found += 1
            print(f"{os.path.relpath(path, REPO)}:{line}: {text}")
    # Every test file, whichever are asked for: a port is shared with a file that isn't.
    for path, line, text in shared_ports(ci_format.expand([TESTS])):
        found += 1
        print(f"{os.path.relpath(path, REPO)}:{line}: {text}")
    print(f"{found} convention breaks in {len(files)} files")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
