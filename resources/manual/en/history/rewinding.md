# Rewinding a version

**Rewind to here…** makes an older snapshot the **latest** one of your version, so you carry on from there.
The snapshots saved after it leave the version, and your files look like they did at that snapshot.

Use it when the last few snapshots were a wrong turn and you want them gone from the timeline, not undone
with one more snapshot.

## How

Pick the snapshot to carry on from and press **Rewind to here…**, then **Rewind**. While you are looking at
an old snapshot (see [Going back to an old snapshot](topic:history/going-back)) the notice at the top has the
same button.

## Nothing is thrown away

- GitEase keeps a copy of the snapshots that left. **Undo** in the bar that appears puts them back, as long
  as you have not saved anything new since.
- Changes you had not saved are **put aside**. Bring them back from Put aside when you want them; Undo
  brings them back by itself.

## Only before the snapshots are online

Rewinding is offered only while the later snapshots are on this computer alone. Once a snapshot is online
other people may have it, so it can no longer leave the version. For those, use
[Undoing a snapshot](topic:history/undoing-a-snapshot), or **Start a new version from here…**.

In Advanced mode there is also **Rewind for everyone…**, which changes the online version for the whole team:
see [Changing what is online](topic:advanced/changing-online).
