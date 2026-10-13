# What an action is

An **action** is a short list of Git commands saved under a name, so that anyone on the project can run the
whole list with one click. Think of it as a **recipe card**: the card has a name ("Morning routine"), a list
of steps in order, and a few blanks to fill in ("which name?"). GitEase follows the card step by step and
shows you what happened at each one.

Actions are part of **Advanced mode** (Settings → Advanced mode). With it on, the rail has an **Actions**
screen and the main menu an **Actions** menu. With it off, they are gone, and nobody is ever asked to run one.

![The Actions screen: every action of the project, with Run and Edit.](images/actions.png)

*The Actions screen: every action of the project, with Run and Edit.*

## When an action helps

Use one when you, or someone on your team, keeps typing the same Git commands in the Git console:

- **A routine.** "Get everything, then update my copy": `fetch`, then `pull`.
- **The same thing for many things.** "Tag every version with today's date": one command, repeated once for
  each version.
- **A command with a blank.** "Make a tag named …": the same command, with a different name each time.
- **Something rare and fiddly.** A command a teammate looked up once; saved as an action, nobody has to look it
  up again.

You don't need actions for anything GitEase already has a button for — saving, Sync, switching versions,
going back. Those buttons do more than the Git command would: they keep copies, guard against mistakes and
explain clashes.

## The parts of an action

| Part | What it is | Example |
|---|---|---|
| **Name** | What the team sees on the card and in the menu | Mark every version |
| **Description** | One line about when to use it (optional) | Before a review |
| **Values** | Blanks a command can use, written `{name}` | `{mark}`, asked each time |
| **Steps** | The Git commands, run one after the other | `tag {mark}-{today}` |

Each step is **one** Git command, written as you would after `git` (the `git` itself is optional). A step
can also:

- **repeat** for every item of a list ([Repeating a step](topic:actions/repeating));
- **keep its output** for the steps after it ([Using one step's output](topic:actions/keeping-output));
- run **only if** the step before it worked, or failed, and **keep going** when it fails
  ([Only if… and Keep going](topic:actions/only-if)).

## What an action is not

- **Not a script.** There is no shell: no `&&`, `|`, `>` or `cd`. Each step is handed straight to Git, word by
  word, exactly as written once its `{values}` are filled in.
- **Not a way round the safety net.** Before an action changes anything, GitEase keeps a safety backup, and it
  tells you before running a command that can throw work away ([Running an action safely](topic:actions/running-safely)).
- **Not a snapshot.** Saving or deleting an action makes no snapshot: actions live on the project's shared
  history, next to notes and tags, and reach the team with the next Sync.

## Handing an action to someone

Everyone on the project gets its actions through Sync. For someone on another project, an action's ⋯ menu has
**Save as a file…**, which writes a `.giteaseaction` file you can send. On the other side, **Add from a file…** at
the top of Actions opens it in the editor first, so its commands are read before it joins the project; nothing is
added until Save is pressed there.

## Where to go next

1. [Your first action](topic:actions/your-first-action) — make one in two minutes.
2. [Values](topic:actions/values) — blanks, choices, lists and the values GitEase fills in.
3. [Recipes](topic:actions/recipes) — ready-made actions to copy.
