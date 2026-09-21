#!/usr/bin/env python3
"""Checks the icon names the code asks for against resources/icons/icons.json.

The same idea as check-wording.py, for the other half of docs/09: no icon path may be written in
C++, so every icon is a logical name, and a name nothing defines would otherwise paint a magenta
square that only shows up if somebody happens to open that screen. This runs in CI, before anything
is compiled, and exits non-zero when a name is missing or a file is not there.

    python tools/check-icons.py            report and exit non-zero on a problem
    python tools/check-icons.py --quiet     only print problems
"""

import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REGISTRY = os.path.join(ROOT, "resources", "icons", "icons.json")
SOURCE = os.path.join(ROOT, "src")

# themeIcon(QStringLiteral("sync")), themeIconPixmap(QStringLiteral("warning"), 24, ...),
# Icons::instance().pixmap(QStringLiteral("folder"), ...) and setIconName(QStringLiteral("help")).
ASK = re.compile(
    r"(?:themeIcon|themeIconPixmap|setIconName|\bicon|\bpixmap)\s*\(\s*QStringLiteral\(\"([a-z0-9-]+)\"\)"
)


def asked_for():
    """Every icon name the code asks for, as {name: [file:line, ...]}."""
    found = {}
    for folder, _, files in os.walk(SOURCE):
        for name in files:
            if not name.endswith((".cpp", ".h")):
                continue
            path = os.path.join(folder, name)
            with open(path, encoding="utf-8") as handle:
                for number, line in enumerate(handle, 1):
                    for match in ASK.finditer(line):
                        where = "%s:%d" % (os.path.relpath(path, ROOT).replace("\\", "/"), number)
                        found.setdefault(match.group(1), []).append(where)
    return found


def main():
    quiet = "--quiet" in sys.argv
    with open(REGISTRY, encoding="utf-8") as handle:
        registry = json.load(handle)["icons"]

    folder = os.path.dirname(REGISTRY)
    problems = []

    for name, entry in sorted(registry.items()):
        file_name = entry.get("file", "")
        if not file_name or not os.path.exists(os.path.join(folder, file_name)):
            problems.append("icons.json says %s is %s, and that file is not there" % (name, file_name))
        if not entry.get("what"):
            problems.append("%s does not say what it is for" % name)

    wanted = asked_for()
    for name, places in sorted(wanted.items()):
        if name not in registry:
            problems.append("no icon called %s (asked for at %s)" % (name, ", ".join(places[:3])))

    unused = sorted(set(registry) - set(wanted))

    if not quiet:
        print("icons in icons.json: %d" % len(registry))
        print("icon names asked for by the code: %d" % len(wanted))
        if unused:
            print("\nnot asked for yet (fine; they are there to be used):")
            for name in unused:
                print("  %s" % name)

    if problems:
        print("\nproblems:")
        for problem in problems:
            print("  %s" % problem)
        return 1
    if not quiet:
        print("\neverything matches.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
