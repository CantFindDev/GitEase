# Repeating a step

Any step can run **once for each item of a list**. Pick the list under **Repeat for** — one of your Fixed
lists, one of GitEase's lists (`versions`, `branches`, `changedFiles`), or a kept output of an earlier step
([Using one step's output](topic:actions/keeping-output)). Inside that step two more values appear:

| Value | What it holds |
|---|---|
| `{item}` | The item this round is about |
| `{index}` | Which round it is, counting from 1 |

## Example: mark every version

**Repeat for** `branches`, command `tag {mark}-{index}-{today} {item}`, with `mark` asked when it runs and
answered `review`:

| Round | `{item}` | `{index}` | Git runs |
|---|---|---|---|
| 1 | `gitease/ada-moreno/main` | `1` | `git tag review-1-2026-10-08 gitease/ada-moreno/main` |
| 2 | `gitease/ada-moreno/new-ending` | `2` | `git tag review-2-2026-10-08 gitease/ada-moreno/new-ending` |

A second step, `push {server} --tags`, then uploads the new tags once. This is the action in the picture:

![What the last actions did: each command, and Git's answer under it.](images/action-log.png)

*What the last actions did: each command, and Git's answer under it.*

## Repeat, or put the whole list in once?

Many Git commands take several names at once. Then you don't need to repeat:

| You want | Write | Runs |
|---|---|---|
| One command with every file | `add {changedFiles}` (no Repeat for) | once: `git add a.txt b.txt c.txt` |
| One command per file | `add {item}`, Repeat for `changedFiles` | three times: `git add a.txt`, … |

Putting the list in once is faster and shows one line in the log. Repeat when the item has to sit **inside**
a word (`{mark}-{item}`), when the command takes only one name (`tag`, `branch`), or when you want each one's
answer separately.

## Things worth knowing

- **An empty list runs nothing.** The step is shown as *skipped* in the log, and counts as having worked for
  an *Only if the step before worked* after it.
- **Every round uses the same values** apart from `{item}` and `{index}`.
- **A failure stops the remaining rounds**, unless the step has **Keep going** on, or the step after it is
  *Only if the step before failed* ([Only if… and Keep going](topic:actions/only-if)). With either, every round
  runs, and the step counts as failed if any round failed.
- `{item}` and `{index}` exist only inside a step that repeats; anywhere else the editor says they aren't known.
