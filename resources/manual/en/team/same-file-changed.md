# When two people change the same file

When you and someone else (or two versions) changed the same file, GitEase never decides for you. A notice
says how many files need a decision, and they are listed in Changed files.

![Both versions changed the same line: choose what to keep, then Finish.](images/same-file.png)

*Both versions changed the same line: choose what to keep, then Finish.*

## For each file

Pick the file; the Content Viewer shows both sides. Choose:

- **Keep yours** or **Keep theirs** (the online one, or the other version).
- **Combine line by line…** — for text: go through each place they differ and pick yours, theirs or both.
- **Keep both as separate files** — yours stays, theirs is saved beside it.
- **Open in editor** and fix it yourself, then **I fixed it by hand**.

## Finishing

When every file is decided, press **Finish**. **Cancel and go back** puts everything back exactly as it was
before.

Pictures, videos and other files that can't be combined line by line need one side or the other. To avoid
this for such files, [reserve](topic:team/reserving) them while you work on them.

## Seeing it coming: changes in other versions

GitEase looks at the other versions, on this computer and online, for files changed in the last 7 days since
they parted from yours. Such a file carries a tag in that version's colour in Changed files and the File tree;
hover over it to read "Changed in *ending-b* by Ada, 2 days ago".

When you start changing one of those files too, a notice offers **Bring in *ending-b* first**, so you work on
top of their change instead of next to it. **Dismiss** hides the notice for that file and version for good; the
tag stays. Nothing is reserved by this.

In **Project settings → Servers → Changes in other versions** the team can turn it off, choose how many days
back to look, and name versions to leave out (`release/*`, with commas between names).
