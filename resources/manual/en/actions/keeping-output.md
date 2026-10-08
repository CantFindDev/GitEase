# Using one step's output

A step can **keep what Git printed** under a name, so the steps after it can use it like any other value.
Type the name under **Keep as** — for example `files`.

## What gets kept

- **One item per line** of Git's output. Spaces at the start and end of a line are dropped, and empty lines are
  left out.
- **Only Git's answer, not its messages.** What Git prints as a warning or an error shows in the log but isn't
  kept.
- **Every round of a repeating step**, one after the other, as one list.
- **Even when the command failed**, whatever it printed before failing.

So `diff --name-only {branch} {server}/{version}` with **Keep as** `different` keeps the list of files that
differ from the online copy, one file per item.

## Using it

The kept name works in the steps **after** the one that keeps it, exactly like a Fixed list:

| Step | Command | Repeat for | Keep as |
|---|---|---|---|
| 1 | `ls-files --modified` | | `edited` |
| 2 | `add {edited}` | | |
| 3 | `log -1 --format=%h -- {item}` | `edited` | |

Step 2 puts every kept file in one command; step 3 runs once per file, with `{item}`
([Repeating a step](topic:actions/repeating)).

A kept output with exactly **one** line can also sit inside a word, like `{mark}-{today}`. With no lines or
several, it has to stand alone ([Values](topic:actions/values)).

## Things worth knowing

- **Nothing printed means an empty list**: a step repeating over it runs nothing, and `add {edited}` becomes
  plain `add`.
- **A skipped step keeps nothing.** If the step that keeps `edited` didn't run (its *Only if…* didn't hold), a
  later step using `{edited}` stops the action with *"Step 3 uses {edited}, which isn't known there"*. Give the
  later step the same *Only if…*, or make sure the keeping step always runs.
- **A name can be kept again.** A later step with the same **Keep as** replaces the list from there on.
- A kept name can't be one of GitEase's own (`version`, `branches`, `today`…); the editor says so.
