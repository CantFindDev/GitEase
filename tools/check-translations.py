"""Reports how far each language is translated, against English (docs/09).

A language is resources/i18n/<code>.json for the wording on screen and resources/manual/<code>/ for the
Help tab's documentation. Anything a language lacks shows in English, key by key and page by page, so a
half-done translation works; this lists what is still English and what is wrong:

  * wording keys still in English, and keys English no longer has (stale)
  * a sentence whose {placeholders} differ from English's -- GitEase would show "{file}" as is
  * manual topics English has but the language's index.json leaves out (they would be missing, not English)
  * manual pages and pictures still in English, and links to topics that don't exist

Run it from the repository root:
    python tools/check-translations.py              a summary per language
    python tools/check-translations.py tr           the full list for one language
Exits non-zero when something is wrong (placeholders, missing topics, broken links), not merely untranslated.
"""
import io
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
I18N = os.path.join(ROOT, "resources", "i18n")
MANUAL = os.path.join(ROOT, "resources", "manual")
NOT_WORDING = {"_note", "_schemaVersion", "_language"}
LANGUAGE_FILE = re.compile(r"^([A-Za-z]{2,3}(?:-[A-Za-z0-9]+)*)\.json$")
PLACEHOLDER = re.compile(r"\{([A-Za-z_][A-Za-z0-9_]*)\}")
TOPIC_LINK = re.compile(r"\(topic:([^)\s]+)\)")
IMAGE = re.compile(r"!\[[^\]]*\]\((images/[^)\s]+)\)")


def load(path):
    with io.open(path, encoding="utf-8") as handle:
        return json.load(handle)


def flatten(obj, prefix=""):
    """Every sentence in a wording file, by dotted key."""
    out = {}
    for key, value in obj.items():
        if key in NOT_WORDING:
            continue
        path = "%s.%s" % (prefix, key) if prefix else key
        if isinstance(value, dict):
            out.update(flatten(value, path))
        else:
            out[path] = value
    return out


def languages():
    """Every language code with a wording file or a manual folder, English left out."""
    codes = set()
    for name in os.listdir(I18N):
        match = LANGUAGE_FILE.match(name)
        if match:
            codes.add(match.group(1))
    if os.path.isdir(MANUAL):
        codes |= {name for name in os.listdir(MANUAL) if os.path.isdir(os.path.join(MANUAL, name))}
    codes.discard("en")
    return sorted(codes)


def topics_of(index):
    return ["%s/%s" % (category["id"], topic["id"])
            for category in index.get("categories", []) for topic in category.get("topics", [])]


def check_wording(code, english):
    path = os.path.join(I18N, code + ".json")
    report = {"untranslated": [], "stale": [], "placeholders": [], "total": len(english), "done": 0, "name": code}
    if not os.path.exists(path):
        report["untranslated"] = sorted(english)
        return report
    data = load(path)
    report["name"] = data.get("_language", code)
    mine = flatten(data)
    for key, sentence in english.items():
        if key not in mine:
            report["untranslated"].append(key)
            continue
        report["done"] += 1
        if isinstance(sentence, str) and isinstance(mine[key], str):
            wanted, have = set(PLACEHOLDER.findall(sentence)), set(PLACEHOLDER.findall(mine[key]))
            if have - wanted:
                report["placeholders"].append("%s: {%s} isn't in English" % (key, "}, {".join(sorted(have - wanted))))
    report["stale"] = sorted(k for k in mine if k not in english)
    return report


def check_manual(code, english_index):
    folder = os.path.join(MANUAL, code)
    english_topics = topics_of(english_index)
    report = {"pages": [], "pictures": [], "leftOut": [], "links": [], "total": len(english_topics), "done": 0}
    own_index = os.path.join(folder, "index.json")
    topics = english_topics
    if os.path.exists(own_index):
        topics = topics_of(load(own_index))
        report["leftOut"] = [t for t in english_topics if t not in topics]
    known = set(english_topics) | set(topics)
    english_pictures = set()
    images = os.path.join(MANUAL, "en", "images")
    if os.path.isdir(images):
        english_pictures = {"images/" + name for name in os.listdir(images)}
    for topic in topics:
        page = os.path.join(folder, topic + ".md")
        if not os.path.exists(page):
            report["pages"].append(topic)
            continue
        report["done"] += 1
        text = io.open(page, encoding="utf-8").read()
        for link in TOPIC_LINK.findall(text):
            if link not in known:
                report["links"].append("%s links to %s" % (topic, link))
        for picture in IMAGE.findall(text):
            if not os.path.exists(os.path.join(folder, picture)):
                if picture in english_pictures:
                    report["pictures"].append(picture)
                else:
                    report["links"].append("%s shows %s, which no language has" % (topic, picture))
    report["pictures"] = sorted(set(report["pictures"]))
    return report


def percent(done, total):
    return "%d%%" % (100 * done // total) if total else "-"


def main():
    english = flatten(load(os.path.join(I18N, "en.json")))
    english_index = load(os.path.join(MANUAL, "en", "index.json"))
    only = sys.argv[1] if len(sys.argv) > 1 else None
    codes = [only] if only else languages()
    wrong = False
    if not codes:
        print("Only English so far. Add resources/i18n/<code>.json to start a language (docs/09).")
    for code in codes:
        wording = check_wording(code, english)
        manual = check_manual(code, english_index)
        print("%s (%s): wording %d/%d (%s), manual pages %d/%d (%s)" % (
            wording["name"], code, wording["done"], wording["total"], percent(wording["done"], wording["total"]),
            manual["done"], manual["total"], percent(manual["done"], manual["total"])))
        problems = wording["placeholders"] + ["manual topic left out of index.json: " + t for t in manual["leftOut"]] \
            + manual["links"]
        for problem in problems:
            print("  WRONG  " + problem)
        wrong = wrong or bool(problems)
        if wording["stale"]:
            print("  %d keys English no longer has%s" % (len(wording["stale"]), ":" if only else " (name the language to list them)"))
            if only:
                for key in wording["stale"]:
                    print("    " + key)
        if only:
            for title, items in (("still English (wording)", wording["untranslated"]),
                                 ("still English (manual pages)", manual["pages"]),
                                 ("still English (manual pictures)", manual["pictures"])):
                if items:
                    print("  %s:" % title)
                    for item in items:
                        print("    " + item)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
