# Lining versions up

**Lining up** gives several versions exactly the same timeline: all of them end on one snapshot holding
everything each of them had.

## How

Version picker → **Line up versions…** (or right-click a version → **Line up "…" with "…"…**, or the same on
a snapshot in All versions). Switch on the versions to line up; the one you are on is always included. The
button says how many.

![Lining up "main" and "new-ending".](images/line-up.png)

*Lining up "main" and "new-ending".*

## What happens

1. GitEase gets the latest of every version from the server.
2. Everything from each version comes into the one you are on, the same way as
   [bringing changes in](topic:versions/bringing-in).
3. The other versions move forward to that same snapshot.
4. On a shared project, all of them are uploaded together — or none, if someone uploaded meanwhile; then they
   stay lined up on your computer and Sync shares them later.

Your unsaved work is put aside first and comes back at the end. If two versions changed the same file,
GitEase asks; **Finish** carries on with the rest, **Cancel** keeps what was already brought in.
