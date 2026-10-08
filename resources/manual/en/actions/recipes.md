# Recipes

Ready-made actions to copy into **New action**. Each one says what it's for, its values and its steps.

## Get everything and update

*Download what the others uploaded, then move your version forward if nothing clashes.*

| Step | Command | Only if… |
|---|---|---|
| 1 | `fetch --prune {server}` | Always |
| 2 | `pull --ff-only` | Only if the step before worked |

## What's new online?

*Only looks: lists the snapshots online that you don't have yet. Nothing changes, so no backup is taken.*

| Step | Command |
|---|---|
| 1 | `log --oneline {branch}..{server}/{version}` |

Run **Sync** or the first recipe first so the online copy is fresh.

## Mark every version

*A tag with the same name and today's date on every version, then uploaded.*

Values: `mark` — Asked when it runs, *Name the mark*, filled in with `review`.

| Step | Command | Repeat for | Only if… |
|---|---|---|---|
| 1 | `tag {mark}-{index}-{today} {item}` | `branches` | Always |
| 2 | `push {server} --tags` | | Only if the step before worked |

## Is every version uploaded?

*Only looks: asks the server about each version; a version it doesn't have shows as (failed) in the log.*

| Step | Command | Repeat for | Keep going |
|---|---|---|---|
| 1 | `ls-remote --exit-code --heads {server} {item}` | `versions` | on |

`--exit-code` makes Git fail when the server has no such version, so the log marks exactly the ones missing.
It uses `{versions}`, not `{branches}`: the server knows the shared names ([Values](topic:actions/values)).

## Who saved how much?

*Only looks: the number of snapshots each person saved on this version.*

| Step | Command |
|---|---|
| 1 | `shortlog -sn {branch}` |

## Who changed these files last?

*For each changed file, the last snapshot that touched it.*

| Step | Command | Repeat for | Keep going |
|---|---|---|---|
| 1 | `log -1 --format=%an,%ar -- {item}` | `changedFiles` | on |

## Try, or else

*A plan B for when the first command fails.*

| Step | Command | Only if… |
|---|---|---|
| 1 | `pull --ff-only` | Always |
| 2 | `status --short --branch` | Only if the step before failed |

When step 1 can't move forward, step 2 shows where things stand instead of stopping with an error
([Only if… and Keep going](topic:actions/only-if)).
