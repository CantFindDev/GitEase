# Security

## Reporting a problem

Please **do not open a public issue** for a security problem. Use GitHub's private form instead:
[Report a vulnerability](https://github.com/CantFindDev/GitEase/security/advisories/new) (the repository's
**Security** tab → **Report a vulnerability**).

Say what you did, what happened, and which version and system you use. GitEase is a small project, so please allow a few
days for an answer. Only the newest version gets fixes.

## What matters most here

- **Opening, syncing or previewing someone else's project must never run their code.** Projects, shared Actions, notes,
  themes and file names all come from other people.
- **Sign-in tokens** stay in the operating system's keychain and reach Git through `GIT_ASKPASS`. They must never appear
  on disk, in a log, in a command line or in an environment variable.
- **Work must never be lost.** A way to lose files or snapshots without a warning counts as serious.

## Not a leak

The OAuth client ids in the source are public by design: GitEase signs in with the device flow, which has no client
secret. The keys in the tests are made up.

`python tools/check-secrets.py` looks for real ones in the current files, and with `--history` in everything ever saved.
It runs on every pull request.

If you ever commit a real key: revoke it where it was made **first**, then remove it. Deleting the line is not enough, the
history keeps it.
