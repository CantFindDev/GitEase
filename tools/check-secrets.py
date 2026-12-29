"""Looks for keys, tokens and passwords in the repository, and fails when it finds one.

A made-up key in a test is allowed by its fingerprint (printed with every finding), never by its file,
so a real key pasted into the same test is still caught. Run from anywhere:

    python tools/check-secrets.py              every tracked file, as it is on disk
    python tools/check-secrets.py --history    everything ever saved, on every branch, tag and ref
"""
import hashlib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

SHAPES = {name: re.compile(pattern) for name, pattern in {
    "private key": rb"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY(?: BLOCK)?-----",
    "AWS key": rb"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b",
    "GitHub token": rb"\bgh[pousr]_[A-Za-z0-9]{30,}|\bgithub_pat_[A-Za-z0-9_]{40,}",
    "GitLab token": rb"\bgl(?:pat|oas|dt|rt|ptt)-[\w-]{16,}",
    "Slack token": rb"\bxox[abprs]-[\w-]{10,}|hooks\.slack\.com/services/\w+",
    "Stripe key": rb"\b[sr]k_(?:live|test)_\w{16,}",
    "AI service key": rb"\bsk-(?:ant-|proj-)?(?=[\w-]*[0-9])[\w-]{20,}|\bhf_[A-Za-z0-9]{30,}",
    "Google key": rb"\bAIza[\w-]{35}|\bGOCSPX-[\w-]{20,}",
    "npm token": rb"\bnpm_[A-Za-z0-9]{36}",
    "SendGrid key": rb"\bSG\.[\w-]{20,}\.[\w-]{20,}",
    "Telegram token": rb"\b\d{9,10}:AA[\w-]{33}\b",
    "Discord webhook": rb"discord(?:app)?\.com/api/webhooks/\d+/[\w-]+",
    "signed web token": rb"\beyJ[\w-]{15,}\.eyJ[\w-]{15,}\.[\w-]{10,}",
    "password in an address": rb"\b[a-z][a-z0-9+.]*://[^\s/:@\"'<>{}]+:[^\s/@\"'<>{}]{3,}@[\w.-]+",
    "quoted secret": rb"(?i)(?:api[_-]?key|secret|passw(?:or)?d|token)[\"']?\s*[:=]\s*[\"'][^\"'\s]{12,}[\"']",
}.items()}

# Made-up keys the tests, the manual and the tutorial use, by fingerprint.
KNOWN_FAKES = {
    "32fb83c3d7d6",  # tests/tst_log.cpp, a GitLab token to mask
    "9a9fbe317932",  # tests/tst_log.cpp, a password in an address to mask
    "f9be4b6b5373",  # src/core/log/Log.cpp, the example the mask is explained with
    "6a6c2bc9f2c4",  # src/core/safety/SecretScan.cpp, the example of a password in an address
    "608cd24840c1",  # src/core/safety/SecretScan.cpp, a line that matches its own shape
    "0ecc6071acef",  # docs/TO-TEST.md, "your-api-key-here"
    "5f72790c86aa",  # docs/TO-TEST.md, a made-up key to try the warning with
    "5345f6ddef90",  # old history only, a type name in a generated cache
}


def fingerprint(value):
    """The short name a finding goes by, so the value itself is never printed or kept."""
    return hashlib.sha256(value).hexdigest()[:12]


def findings(data):
    """Every (kind, fingerprint, masked value) in `data` that is not a known made-up one.

    Pictures, fonts and other binary files are passed over: they are most of the bytes and hold no text."""
    found = set()
    if b"\0" in data[:8000]:
        return found
    for kind, shape in SHAPES.items():
        for match in shape.finditer(data):
            value = match.group()
            if fingerprint(value) not in KNOWN_FAKES:
                found.add((kind, fingerprint(value), value[:8].decode("utf-8", "replace") + "…"))
    return found


def git(*arguments, **options):
    """What a git command prints, as bytes."""
    return subprocess.run(["git", "-C", str(ROOT), *arguments], check=True, stdout=subprocess.PIPE, **options).stdout


def tracked_files():
    """The path and content of every tracked file on disk."""
    for name in git("ls-files", "-z").split(b"\0"):
        path = ROOT / name.decode("utf-8")
        if name and path.is_file():
            yield name.decode("utf-8"), path.read_bytes()


def whole_history():
    """The path and content of every file version, commit message and tag message any ref reaches."""
    names = {}
    for line in git("rev-list", "--objects", "--all").splitlines():
        object_id, _, name = line.partition(b" ")
        names[object_id] = name.decode("utf-8", "replace")
    with subprocess.Popen(["git", "-C", str(ROOT), "cat-file", "--batch", "--batch-all-objects", "--unordered"],
                          stdout=subprocess.PIPE) as reader:
        while header := reader.stdout.readline():
            object_id, kind, size = header.split()
            data = reader.stdout.read(int(size) + 1)
            if object_id in names and kind != b"tree":
                yield f"{names[object_id] or kind.decode()} ({object_id.decode()[:10]})", data


def main():
    """Scans, prints each finding once with where it is, and answers 1 when there is any."""
    sys.stdout.reconfigure(encoding="utf-8")
    assert findings(b"key = AKIA" + b"Q7" * 8) and not findings(b"nothing to see"), "the scanner itself is broken"

    count, where = 0, {}
    for name, data in whole_history() if "--history" in sys.argv else tracked_files():
        count += 1
        for finding in findings(data):
            where.setdefault(finding, []).append(name)
    for (kind, mark, masked), places in sorted(where.items()):
        more = f" and {len(places) - 1} more" if len(places) > 1 else ""
        print(f"{kind}: {masked} [{mark}] in {places[0]}{more}")
    print(f"{count} files checked, {len(where)} possible secrets.")
    if where:
        print("Real: revoke it where it was made first, then remove it. Made up: add its [fingerprint] to KNOWN_FAKES.")
    return 1 if where else 0


if __name__ == "__main__":
    sys.exit(main())
