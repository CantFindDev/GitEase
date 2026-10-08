# Discarding changes

**Discard changes…** puts files back to how they were in your last snapshot — for when an edit went wrong.

1. Pick the file or files in Changed files.
2. Press **Discard…** (or D, or right-click → Discard changes…).
3. GitEase says exactly what will go back and asks first.

## It can be undone

Before discarding, GitEase keeps a **safety backup** of the files. An **Undo** bar appears for a moment; after
that, the backup is in **Put aside**, where **Bring back** returns the files. Several discards in a row are kept
together as one backup.

Files that were **new** (never saved) are removed by discarding — they are in the backup too.
