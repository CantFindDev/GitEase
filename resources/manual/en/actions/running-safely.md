# Running an action safely

An action runs real Git commands, so GitEase puts the same safety net under it as under the Git console.

## Before it runs: the Run window

**Run** on a card, **⋯ → Run…**, or **Actions → its name** in the main menu opens the Run window. It shows:

- **every command, in order**, with its settings written out: *for each item in branches*, *only if the step
  before worked*, *output kept as files*, *keeps going if it fails*;
- **a box for every value it asks for**: a text box for *Asked when it runs* (already filled in when the
  action has a starting answer), a drop-down for *Picked from a list*;
- **what it will change**:
  - nothing, when every command only looks (`status`, `log`, `diff`, `ls-files`…);
  - *"This action changes the project. GitEase keeps a safety copy of your files first."*;
  - or, in red, *"This action has commands that can throw work away or change what others already have"*,
    followed by each such step and why — for example *"Step 1: This deletes or moves a tag."*. The button turns red.
    You can still go ahead.

![The Run window: its commands, and the value it asks for.](images/action-run.png)

*The Run window: its commands, and the value it asks for.*

The warning is worked out with **your answers filled in**, and changes as you type: answering `-D` where
`branch {how} old` asks for `{how}` turns the window red, because that deletes a version.

Nothing has run yet: **Cancel** closes the window and nothing happened.

## While it runs: no surprises

Some values are only known once the action runs: GitEase's own (`{changedFiles}`, `{branches}`…) and kept
outputs. If one of them would make a command riskier than the Run window said — a kept `-D`, a file named
`--force` — GitEase doesn't run it. The action stops before that step with *"Step 2 of the action was not
run"*, showing the command it would have become and why. If the action really should do that, write it into
the step itself, so the Run window warns about it before anything runs.

## While it runs: the safety backup

Unless every command only looks, GitEase first keeps a **safety backup** of your files and of where your
version was. It's listed in **Put aside** as *taken before running an action*, and **Bring back** puts your
files back as they were. See [Backups](topic:safety/backups).

What a backup can't undo is what already left your computer: a `push` that uploaded tags, a version deleted
online. Those are why the warning above is red.

## When it can't start

- **Advanced mode is off**: actions are hidden and can't be run.
- **Files are waiting for your decision** (you and someone else changed the same file): decide or cancel
  first.
- **The action has a mistake** — someone saved it in a newer GitEase, or edited it by hand: *"This action isn't
  ready to run"* says what is wrong; Edit it to fix it ([When something is wrong](topic:actions/mistakes)).

## After it runs

**What the last actions did** keeps each command and Git's answer. GitEase then reads the project again, so
the timeline, Changed files and versions show what the action did.

![The log under the cards after an action ran.](images/action-log.png)

*The log under the cards after an action ran.*

## Good habits

- Try a new action on a copy first: **⋯ → Duplicate…**, then run the copy.
- Prefer commands that only look while building one up — `log`, `status`, `diff` — and add the changing step
  last.
- Leave out commands GitEase already has a button for (`commit`, `push`, `merge`, `checkout`): the buttons keep
  copies and explain clashes; a raw command doesn't.
