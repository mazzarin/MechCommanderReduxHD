"""Port-only (the personal build): says in short what a run of the tests (mc_tests' output, kept in a file) came to: its
counts, the end of what each failed test said, and the tests that took longest.

For a run whose output isn't to be shown whole (linux.yml's with the game's files, whose texts the tests quote).

Usage:
    python scripts/ci/failed_tests.py <the output's file>
"""
import re
import sys

PROCESS_MARK = "[ PROC ] "
RUN_MARK = "[ RUN  ] "
PASSED_LINE = re.compile(r"\[   OK \] (.*) \((\d+) ms\)$")
FAILED_LINE = "  FAILED: "
COUNTS_LINE = re.compile(r"\d+ of \d+ tests passed")

# What's shown of a failed test: the last lines it said, each cut.
MOST_LINES = 40
MOST_LETTERS = 300
SLOWEST_SHOWN = 30


def test_named(line):
    """The test a line says is starting, or none."""
    for mark in (PROCESS_MARK, RUN_MARK):
        if line.startswith(mark):
            return line[len(mark):]

    return None


def blocks_of(lines):
    """What each test said, by its name: a test in a process of its own starts with two lines of its name."""
    blocks = {}
    block = None
    current = None

    for line in lines:
        name = test_named(line)

        if name is not None and name != current:
            current = name
            block = blocks.setdefault(name, [])

        if block is not None:
            block.append(line)

    return blocks


def show(lines):
    """Prints the last of some lines, each cut."""
    for line in lines[-MOST_LINES:]:
        print("    " + line[:MOST_LETTERS])


def main():
    with open(sys.argv[1], encoding="utf-8", errors="replace") as file:
        lines = file.read().splitlines()

    counts = [line for line in lines if COUNTS_LINE.match(line)]
    failed = dict.fromkeys(line[len(FAILED_LINE):] for line in lines if line.startswith(FAILED_LINE))
    blocks = blocks_of(lines)

    if counts:
        print(counts[-1])
    else:
        print("The run stopped before its end. Its last lines:")
        show(lines)

    for name in failed:
        print(f"\nFAILED: {name}")
        show(blocks.get(name, ["(nothing of it is in the output)"]))

    took = [(int(found[2]), found[1]) for found in map(PASSED_LINE.match, lines) if found]
    print(f"\nThe {SLOWEST_SHOWN} that took longest, of those that passed (ms):")

    for time, name in sorted(took, reverse=True)[:SLOWEST_SHOWN]:
        print(f"{time:>9} {name[:MOST_LETTERS]}")


if __name__ == "__main__":
    main()
