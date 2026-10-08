# Only if… and Keep going

Normally an action runs every step in order and **stops at the first command that fails**. Two settings on each
step change that.

## Only if…

| Setting | The step runs… |
|---|---|
| **Always** | whatever happened before (the first step is always this) |
| **Only if the step before worked** | only when the last step that ran succeeded |
| **Only if the step before failed** | only when the last step that ran failed — a plan B |

**"The step before" means the last step that actually ran.** A step that was skipped doesn't count, so in this
action:

| Step | Command | Only if… | Download works | Download fails |
|---|---|---|---|---|
| 1 | `fetch {server}` | Always | runs, works | runs, fails |
| 2 | `pull --ff-only` | Only if the step before worked | runs | skipped |
| 3 | `status --short` | Only if the step before failed | skipped (2 worked) | runs (1 failed) |

When download fails, step 2 is skipped, so for step 3 "the step before" is still step 1 — which failed.

## A failure followed by a plan B

When a step fails and **the very next step is Only if the step before failed**, the action doesn't stop: the
plan B runs instead. Without one, the action stops at the failing step and shows:

> **Step 1 of the action failed**
> git fetch origin
> fatal: unable to access …

— the command as it ran and Git's last line, so you can tell what went wrong. Nothing after it is run.

## Keep going

**Keep going** on a step means *a failure here is fine*: the action carries on with the next step as if nothing
had happened, but the step still counts as **failed** for an *Only if…* after it.

Use it for commands that fail harmlessly, such as removing a tag that might not be there:

| Step | Command | Keep going |
|---|---|---|
| 1 | `tag -d nightly` | on — fine if there was no such tag |
| 2 | `tag nightly {branch}` | |

## A repeating step that fails

A step that repeats stops at the first round that fails, and the action stops with it — unless the step has
**Keep going** or is followed by a plan B. Then every round runs, and the step counts as failed if any of them
failed.

## What the log shows

Under the cards, **What the last actions did** writes each command as `$ git …`, Git's answer under it,
`(failed)` after a failed command, `– Step 3 skipped` for a step whose *Only if…* didn't hold, and finally
`✓ Done` or `✗ Stopped:` with the reason.
