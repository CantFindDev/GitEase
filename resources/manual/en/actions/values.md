# Values

A **value** is a blank in a command. You write it as its name in curly brackets — `{mark}` — and GitEase fills
it in just before the command runs. There are two sorts: **your own**, made in the editor's **Values** list,
and **GitEase's own**, which are always there.

![The editor: a value asked for when the action runs, and two steps that use it.](images/action-edit.png)

*The editor: a value asked for when the action runs, and two steps that use it.*

## Your own values

Click **Add a value**, give it a name, and pick what sort it is:

| Sort | What happens | Example |
|---|---|---|
| **Asked when it runs** | The Run window asks for it in a text box; what you wrote under *Filled in already* is there to start with | `mark`, question "Name the mark", filled in with `review` |
| **Picked from a list** | The Run window shows a drop-down of the items you gave | `server` choices `origin, backup` |
| **Fixed list** | Nothing is asked; the value is every item, in order | `folders` = `art, chapters, notes` |

Items of a list or a drop-down are typed with commas between them: `art, chapters, notes`.

A name starts with a letter and goes on with letters, digits or `_`: `mark`, `tag_name`, `step2`. It can't be
the name of one of GitEase's own values below, or of another value.

## GitEase's own values

| Value | What it holds | Example |
|---|---|---|
| `{version}` | The version you're on, as the server knows it | `main` |
| `{versions}` | Every version on this computer, as the server knows them (a list) | `main`, `new-ending` |
| `{branch}` | Your copy of the current version on this computer | `gitease/ada-moreno/main` |
| `{branches}` | Your copy of every version on this computer (a list) | `gitease/ada-moreno/main`, `gitease/ada-moreno/new-ending` |
| `{changedFiles}` | Every file in Changed files (a list; empty when nothing changed) | `art/cover.png`, `chapters/chapter-1.md` |
| `{today}` | Today's date, year first | `2026-10-08` |
| `{me}` | Your name, as on your snapshots | `Ada Moreno` |
| `{email}` | Your email address, as on your snapshots | `ada@example.com` |
| `{server}` | The name of the project's online copy | `origin` |
| `{snapshot}` | The full id of the snapshot you're on | `3f9c2e…` |

### `{version}` or `{branch}`?

GitEase keeps your work on each version in a copy of its own on this computer (`gitease/<you>/<version>`), so
that Sync can put your snapshots and your teammates' together safely. The two pairs of values are for the two
places a command can point at:

- **The server** — `push`, `ls-remote`, anything with `{server}` — knows versions by their shared names: use
  `{version}` / `{versions}`. Example: `ls-remote {server} {version}` asks the server where the current version
  is.
- **This computer** — `tag`, `log`, `diff`, `merge-base` — knows your copies: use `{branch}` / `{branches}`.
  `tag review {version}` fails with *"Failed to resolve 'main'"*, because there is no `main` here, while
  `tag review {branch}` works.

A version that someone else made and you never opened has no copy of yours yet; `{branches}` then gives the
name it has here instead, so every item still points at something.

## How a value is filled in

Each step is first cut into **words** at the spaces (quotes keep spaces inside a word: `"my file.txt"` is one
word). Then each `{value}` is filled in. Two rules follow:

**1. A value standing alone takes all its items, each as a word of its own.**

| Command | Value | Git gets |
|---|---|---|
| `add {changedFiles}` | `a.txt`, `b.txt` | `add` `a.txt` `b.txt` |
| `add {changedFiles}` | nothing changed | `add` (no files at all) |
| `stash push -m {why}` | `before the big change` (typed in) | `stash` `push` `-m` `before the big change` — still **one** word |

What someone types into an *Asked when it runs* box always stays one word, spaces and all. That word can still
be an option — `-D` in `branch {how} old` turns making a version into deleting one — so the Run window checks
the commands with your answers filled in, and turns red as you type one that makes a step riskier
([Running an action safely](topic:actions/running-safely)).

**2. Inside a longer word, a value must be a single item.**

| Command | Value | Git gets |
|---|---|---|
| `tag {mark}-{today}` | `review`, `2026-10-08` | `tag` `review-2026-10-08` |
| `tag v-{versions}` | `main`, `new-ending` | stops: *{versions} holds several items, so it has to stand on its own* |

To use each item of a list inside a word, **repeat the step** over the list and use `{item}`:
[Repeating a step](topic:actions/repeating).
