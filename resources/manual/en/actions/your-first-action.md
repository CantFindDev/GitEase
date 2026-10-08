# Your first action

This page makes a real action, **Get everything and update**, step by step. It downloads what the others
uploaded and then moves your copy of the version forward — the two commands people most often type one after
the other.

## 1. Open the editor

Turn on **Advanced mode** (Settings), open **Actions** in the rail and click **New action**.

## 2. Name it

- **Name:** `Get everything and update`
- **Description:** `Morning routine` — this line shows on the card, so the team knows when to use it.

## 3. Add the steps

Click **Add a step** twice and fill them in:

| Step | Command | Only if… |
|---|---|---|
| 1 | `fetch --prune {server}` | Always |
| 2 | `pull --ff-only` | Only if the step before worked |

What each part means:

- `fetch` downloads what is new online without touching your files. `--prune` forgets versions that were
  removed online.
- `{server}` is a **value GitEase fills in**: the name of the project's online copy (usually `origin`). You
  could type `origin`, but `{server}` keeps working in a project whose server has another name.
- `pull --ff-only` moves your version forward to what was downloaded, and refuses (instead of mixing
  snapshots) when you have snapshots of your own that aren't uploaded yet.
- **Only if the step before worked** means: if the download failed — no internet, say — don't try to update.

## 4. Save

The editor checks the action as you type. While something is wrong, a line under the steps says what
([When something is wrong](topic:actions/mistakes)) and **Save the action** waits. Once it's saved, the action
appears as a card on the Actions screen and in the **Actions** menu, for everyone on the project after their
next Sync.

## 5. Run it

Click **Run** on the card. A window lists the two commands in order and asks you to confirm. Click **Run the
action**: each command and Git's answer appear in **What the last actions did** under the cards.

![Running an action: the window lists its commands and asks for its values.](images/action-run.png)

*Running an action: the window lists its commands and asks for its values.*

## 6. Change, copy or remove it

- **Edit** opens the same editor again. Saving replaces the action for everyone.
- **⋯ → Duplicate…** makes a copy to try changes on without touching the original.
- **⋯ → Delete…** removes it for everyone on the project. Deleting runs nothing; only the card goes.

Next: give the action a blank to fill in, on [Values](topic:actions/values).
