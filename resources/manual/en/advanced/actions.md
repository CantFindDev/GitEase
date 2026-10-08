# Actions

An **action** is a chain of Git commands saved under a name — "Get everything and update", "Tag every
version" — that anyone on the project can run with one click. Actions are in Advanced mode: the **Actions**
screen in the rail and the **Actions** menu in the main menu.

![The Actions screen with two actions.](images/actions.png)

*The Actions screen with two actions.*

## Making one

**New action**, then:

- a **name** and a line about when to use it;
- **values**, used in commands as `{name}`:
  - *Asked when it runs* — typed in the Run window;
  - *Picked from a list* — chosen in the Run window;
  - *Fixed list* — every item; standing alone in a command, each item becomes its own word;
- **steps**, one Git command each, in order (with or without `git`). A step can:
  - **repeat for** a list, using `{item}` and `{index}`;
  - **keep its output as** a name — one item per line — for later steps;
  - run **always**, **only if the step before worked**, or **only if it failed**;
  - **keep going** if it fails (otherwise the action stops there).

GitEase fills in `{version}`, `{versions}`, `{changedFiles}`, `{today}`, `{me}`, `{email}`, `{server}` and
`{snapshot}`. Mistakes are listed as you type, and Save waits until there are none.

## Example

| Step | Command | How |
|---|---|---|
| 1 | `fetch --prune {server}` | always |
| 2 | `pull --ff-only` | only if the step before worked |
| 3 | `tag {mark}-{today}` | always, `mark` asked when it runs |

## Running one

![Running an action: its commands, and the value it asks for.](images/action-run.png)

*Running an action: its commands, and the value it asks for.*

**Run** (or Actions → its name) shows every command in order and asks for its values. If any command can
throw work away or change what others have, it says which, and the button turns red — you can still go ahead.
GitEase keeps a safety backup first unless every command only looks. Each command and Git's answer appear
under the list as it runs.

Actions are shared with your team through Sync and never make a snapshot.
