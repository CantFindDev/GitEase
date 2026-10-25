# Big files

Photos, videos, 3D scenes and Photoshop files are huge. If every snapshot kept another whole copy of them, a
project would become slow and heavy. GitEase can store such files **alongside** the project instead: your
folder looks exactly the same, only the storing changes.

## Setting it up

**Project settings → Big files** lists kinds of file (Photoshop, video, 3D, audio, Unreal and Unity assets…).
Tick the ones that are big in your project. The choice is saved as its own snapshot, so everyone on the team
gets the same setup. If your latest snapshot
is still on this computer only, the change goes into it instead of making a new one.

GitEase also offers it by itself before you save a file of 50 MB or more.

## A kind of your own

Under the usual kinds, **Project settings… → Big files** has **Another kind of file**: type a file ending (`.exr`),
a file name, or a folder with a star (`renders/*.bin`) and press **Store alongside**. It joins **Your own kinds**
below, each with a **Remove** button, the same way a line is added to and taken off [files left
out](topic:saving/leaving-files-out). Adding or removing a kind is saved the same way. It counts from the
next snapshot on: files already saved stay as they are.

In [Advanced mode](topic:advanced/advanced-mode) the page ends with **Edit the .gitattributes file as text**: the
whole list as it is written in the project, for kinds the boxes above can't write. Saving it is a snapshot of its
own too.

## Ready before you sync

When a teammate saves new big files, GitEase downloads them quietly in the background after it checks for new
changes, so [Sync](topic:team/sync) is quick: it only has to put them in your folder. Nothing in your project
changes until you sync. While it works, a thin line moves under the Sync button; hover it to see whose files they
are, for example "Getting Ada's new files ready…".

It stops by itself as soon as you save, sync or switch versions, and carries on after the next check.
**Settings → Big files** has three choices:

- **Download big files ahead of time**: on, unless you switch it off.
- **Also on metered connections**: off, so a phone hotspot or a capped plan isn't used up. Sync still downloads as
  always.
- **Only files up to**: 2 GB at first. Pick another size from the list, or type your own in **Size**; bigger files
  wait for Sync.

## Freeing up space

GitEase keeps a hidden copy of every big file it has downloaded, so going back to an old snapshot is quick. Over
time that fills the disk, so once a week GitEase clears the older ones by itself: files that only snapshots older
than 14 days use, and that the online copy has. **Project settings… → Big files → Space big files take** shows how
much room they take now and how much can go, with **Free up space…** to clear it at once.

Nothing unsaved, [put aside](topic:saving/put-aside) or not yet uploaded is ever cleared. If you go back to an older
snapshot later, its big files download again. **Settings → Big files** turns the weekly clearing off, and sets how
many days of snapshots keep their big files (7, 14, 30 or 90).

## In the lists

Files stored alongside the project carry a small mark in Changed files and the File tree.

## Reserving

Big files are exactly the ones worth [reserving](topic:team/reserving) while you work on them.
