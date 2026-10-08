# When something is wrong

The editor checks an action as you type. While something is wrong, it says what under the steps and **Save the
action** waits. Here is what each message means and how to fix it.

## While editing

| Message | Why | Fix |
|---|---|---|
| *Give the action a name.* | The name is empty | Type one |
| *Add at least one step.* | No steps | **Add a step** |
| *Step 2 has no command.* | The step is empty | Type a command, or remove the step (×) |
| *Step 2 has a quote that is never closed.* | A `"` or `'` without its pair | Close it: `"my file.txt"` |
| *"2nd" can't be a name: start with a letter, then letters, digits or _.* | A value or Keep as name starts with a digit, or has a space or `-` | `second`, `my_files` |
| *"today" is already used: GitEase or another value has that name.* | One of GitEase's own names, or two values with one name | Pick another name |
| *"folders" needs at least one item.* | A Fixed list or Picked from a list with no items | Type items with commas between them |
| *Step 3 uses {files}, which isn't known there.* | A misspelt name, a name kept only by a **later** step, or `{item}` / `{index}` in a step that doesn't repeat | Check the spelling, move the steps, or pick a list under **Repeat for** |
| *Step 3 repeats over "files", which isn't a list or a kept result before it.* | The Repeat for name doesn't exist yet at that step | Keep it in an earlier step, or make a Fixed list |
| *Step 1: "git gui" needs a terminal or an editor window, so it can't run here.* | See below | Use another command |

### Commands that can't run in an action

An action runs Git without a window to type in, so a few things are refused:

- **`-c name=value` or `-C folder` before the command**: an action always works in this project, with its own
  settings. Most settings have an option of their own after the command instead.
- **Programs with their own window**: `gui`, `gitk`, `citool`, `difftool`, `mergetool`, `send-email`,
  `credential`, and the like.
- **Options that wait for typing**: `-i` / `--interactive`, `-p` / `--patch`, `-e` / `--edit` (except where they
  only change how something is shown, as in `log -p` or `diff`), and `config --edit`.

## While running

| Message | Why | Fix |
|---|---|---|
| **This action isn't ready to run** | It has one of the mistakes above (saved by hand or by another GitEase) | Edit it |
| **Step 2 of the action could not run** — *{versions} holds several items, so it has to stand on its own* | A list, or a kept output with no line or several, inside a longer word | Repeat the step over it and use `{item}` ([Repeating a step](topic:actions/repeating)) |
| **Step 2 of the action could not run** — *uses {files}, which isn't known there* | The step that keeps `files` was skipped | Give both steps the same *Only if…* ([Using one step's output](topic:actions/keeping-output)) |
| **Step 2 of the action failed** — the command and Git's last line | Git refused the command | Read Git's line; let the step **Keep going** if that failure is fine, or add a plan B ([Only if… and Keep going](topic:actions/only-if)) |
| **Step 2 of the action was not run** — *with its values filled in it became …* | A value only known while running (a kept output, a file name) made the command riskier than the Run window showed | Write that option into the step itself, so the Run window warns about it ([Running an action safely](topic:actions/running-safely)) |
| **Two people changed the same file** | Files are waiting for your decision | Decide or cancel, then run again |

A common one: *"Failed to resolve 'main'"* from a `tag`, `log` or `diff` step that uses `{version}` or
`{versions}`. Those are the names the server knows; on this computer your copy has another name. Use
`{branch}` or `{branches}` instead ([Values](topic:actions/values)).

Nothing after a failed or stopped step runs, and the safety backup taken at the start is in **Put aside**.
