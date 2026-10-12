# Changing what is online

Everything in GitEase is built so that what is online never changes under anyone's feet. In **Advanced mode**
three commands step outside that rule. Each one changes the online version **for the whole team**, warns you
first, and asks you to type the version's name.

Use them rarely, and tell your team before you do.

## Rewind for everyone…

History → a snapshot → **Rewind for everyone…**. Like [Rewinding a version](topic:history/rewinding), but for
snapshots that are already online: the snapshots after the one you picked leave the version online too. Your
copy has to match the online one first, so Sync before it.

The Undo bar puts the snapshots back on this computer; the next Sync shares them again.

## Sync, mine first…

The version's **⋯** menu → **Sync, mine first…**. An ordinary Sync puts your snapshots after the online ones.
This does it the other way round: your snapshots stay as they are, and the snapshots only the online copy has
are saved again after yours. Nothing in them is dropped. If one of them clashes with yours, nothing is changed
at all; use Sync then, which asks file by file.

## Replace the online version with mine…

The version's **⋯** menu → **Replace the online version with mine…**. The online version becomes exactly
yours. Snapshots other people uploaded and you never got **leave the version**. This is the strongest of the
three and has no Undo button.

## What it means for the team

- While it runs, syncing pauses for everyone else for a moment.
- Each teammate's GitEase follows by itself on their next Sync: their copy moves to the new history, and
  snapshots they had not uploaded yet are put after it. If their own work builds on something that was removed,
  they may be asked to sort it out.
- Someone using another Git program has to repair their copy by hand, and can upload the removed snapshots again.
- Reviews, builds and links on the host that point at the old snapshots may stop finding them.

## What is kept

GitEase keeps a copy of how things were before it changes anything: on your computer, and on each teammate's
when their copy moves. Nothing is deleted from a computer. The copies are kept by Git itself and have no screen
of their own yet; the [Git console](topic:advanced/git-console) can reach them under `refs/gitease/`.
