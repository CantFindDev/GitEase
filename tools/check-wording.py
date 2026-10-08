"""Checks the wording files against the code, and writes resources/i18n/_keys.json.

Reports two things (docs/09):
  * keys the code asks for that no language file has -- these show as key paths on screen
  * keys a language file has that no code asks for -- dead wording

Run it from the repository root:
    python tools/check-wording.py            report only
    python tools/check-wording.py --write    also refresh resources/i18n/_keys.json
Exits non-zero when a key is missing, so CI can fail on it.
"""
import io
import os
import sys
import json
import glob
import re
import collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Calls whose first string literal is a wording key. problem()'s Kind is not a literal, so the
# key is still the first string in every one of them.
CALLS = {"L": 0, "Ln": 0, "core::L": 0, "core::Ln": 0, "blocked": 0, "problem": 0}


def skip_string(s, i):
    quote = s[i]
    i += 1
    while i < len(s):
        if s[i] == "\\":
            i += 2
            continue
        if s[i] == quote:
            return i + 1
        i += 1
    return i


def literals_in(text):
    """Every plain string literal in `text`, in order."""
    out, i = [], 0
    while i < len(text):
        c = text[i]
        if c == '"':
            end = skip_string(text, i)
            out.append(text[i + 1:end - 1])
            i = end
            continue
        if c == "/" and text[i + 1:i + 2] == "/":
            nl = text.find("\n", i)
            i = len(text) if nl < 0 else nl
            continue
        i += 1
    return out


KEY = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*$")


# A key the code builds at run time, e.g. "bigFiles.presets.%1.name" filled in with a preset id.
PATTERN_KEY = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*(\.(%\d|[A-Za-z_][A-Za-z0-9_]*))*$")


def looks_like_key(text):
    """A key is a dotted identifier, or one with %1 where the code fills a name in. This keeps
    sentences out: CommandSafety has a blocked() of its own that takes an explanation."""
    return bool(PATTERN_KEY.match(text))


def key_matcher(pattern):
    """Turns a key with %1 in it into a test for 'is this key one that pattern stands for'."""
    parts = pattern.split(".")

    def matches(key):
        bits = key.split(".")
        if len(bits) != len(parts):
            return False
        return all(p.startswith("%") or p == b for p, b in zip(parts, bits))

    return matches


def keys_used():
    """Every wording key the code asks for, as key -> the places asking for it."""
    used = collections.defaultdict(list)
    for path in glob.glob(os.path.join(ROOT, "src", "**", "*.cpp"), recursive=True) + \
                glob.glob(os.path.join(ROOT, "src", "**", "*.h"), recursive=True):
        text = io.open(path, encoding="utf-8").read()
        rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
        for name, skip in CALLS.items():
            i = 0
            while True:
                at = text.find(name + "(", i)
                if at < 0:
                    break
                i = at + len(name) + 1
                before = text[at - 1] if at else " "
                if before.isalnum() or before in "_.>" or (before == ":" and "::" not in name):
                    continue                      # part of a longer identifier
                depth, j = 1, i
                while j < len(text) and depth:
                    if text[j] == '"':
                        j = skip_string(text, j)
                        continue
                    if text[j] == "(":
                        depth += 1
                    elif text[j] == ")":
                        depth -= 1
                    j += 1
                lits = literals_in(text[i:j - 1])
                if len(lits) > skip and looks_like_key(lits[skip]):
                    used[lits[skip]].append("%s:%d" % (rel, text.count("\n", 0, at) + 1))
    return used


# Keys that carry notes or a version rather than something shown on screen.
NOT_WORDING = {"_note", "_schemaVersion", "_language"}


def flatten(obj, prefix=""):
    """Every leaf key in a wording file, as dotted paths. _topics counts: those are shown."""
    out = []
    for key, value in obj.items():
        if key in NOT_WORDING:
            continue
        path = "%s.%s" % (prefix, key) if prefix else key
        if isinstance(value, dict):
            out += flatten(value, path)
        else:
            out.append(path)
    return out


def main():
    en_path = os.path.join(ROOT, "resources", "i18n", "en.json")
    en = json.load(io.open(en_path, encoding="utf-8"))
    have = set(flatten(en))
    used = keys_used()

    # Every error defined in the host rules is reachable by matching git's output, even when no
    # line of code names it, so those ids count as used too.
    rules_path = os.path.join(ROOT, "resources", "hosts", "rules.json")
    rule_ids, topics = [], set()
    if os.path.exists(rules_path):
        rules = json.load(io.open(rules_path, encoding="utf-8"))
        for entry in rules.get("errors", []):
            rule_ids.append(entry["id"])
            if entry.get("topic"):
                topics.add(entry["topic"])

    # Keys the code builds at run time stand for every key they could produce.
    patterns = [k for k in used if "%" in k]
    literal_used = [k for k in used if "%" not in k]
    covered = set()
    for pattern in patterns:
        matches = key_matcher(pattern)
        covered |= {k for k in have if matches(k)}
        if not any(matches(k) for k in have):
            print("  note: nothing matches the built key %r" % pattern)

    # An error id stands for a title and a message; a suggestion is optional.
    wanted = set(covered)
    for key in literal_used + rule_ids:
        if key.startswith(("err_", "guard_")) and "." not in key:
            wanted |= {"errors.%s.%s" % (key, f) for f in ("title", "message")}
        else:
            wanted.add(key)
    optional = {"errors.%s.suggestion" % k for k in literal_used + rule_ids
                if k.startswith(("err_", "guard_")) and "." not in k}
    wanted |= {"errors._topics.%s" % t for t in topics}

    # A plural key is written as <key>.one / <key>.other, so the parent counts as present.
    have_or_plural = set(have) | {k.rsplit(".", 1)[0] for k in have
                                  if k.rsplit(".", 1)[-1] in ("one", "other")}
    missing = sorted(wanted - have_or_plural)
    wanted |= optional & have   # a suggestion that exists is used; one that does not is fine
    # A plural key is written as one.other / one.one, so treat its parent as used.
    used_paths = set()
    for key in wanted:
        used_paths.add(key)
        used_paths.add(key.rsplit(".", 1)[0])
    unused = sorted(k for k in have if k not in used_paths and k.rsplit(".", 1)[0] not in used_paths)

    print("keys in en.json: %d" % len(have))
    print("keys asked for by the code: %d" % len(wanted))
    if missing:
        print("\nMISSING -- these render as the key path on screen:")
        for key in missing:
            where = used.get(key.split(".")[1] if key.startswith("errors.") else key, [])
            print("  %-56s %s" % (key, where[0] if where else ""))
    if unused:
        print("\nunused (wording nothing asks for):")
        for key in unused:
            print("  %s" % key)
    if not missing and not unused:
        print("\neverything matches.")

    if "--write" in sys.argv:
        keys_path = os.path.join(ROOT, "resources", "i18n", "_keys.json")
        report = collections.OrderedDict([
            ("_note", "Generated by tools/check-wording.py. Every wording key the code asks for, "
                      "and where it asks. Do not edit by hand."),
            ("keys", collections.OrderedDict(
                (k, sorted(v)) for k, v in sorted(used.items()))),
        ])
        io.open(keys_path, "w", encoding="utf-8", newline="\n").write(
            json.dumps(report, indent=2, ensure_ascii=False) + "\n")
        print("\nwrote resources/i18n/_keys.json")

    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
