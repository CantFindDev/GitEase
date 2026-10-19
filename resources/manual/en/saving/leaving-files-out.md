# Leaving files out

Some files should never be in snapshots: temporary files, caches, exports you can make again, system clutter.
**Leaving them out** keeps them on your computer but out of the project's history and out of Changed files.

## Leave a file out

Right-click it in Changed files → **Leave out ▸**:

- **This file** — just this one.
- **Every .psd file** — every file of that kind, anywhere in the project.
- **The folder "…"** — the folder it is in.

GitEase shows what it will write and how many files it affects before doing it. The list is saved as its own
small snapshot so your whole team leaves the same files out. If your latest snapshot
is still on this computer only, the change goes into it instead of making a new one.

## A file that is already in snapshots

Leaving out only affects new files. For a file already kept in snapshots, use **Stop keeping this file…**: it
stays on your computer but snapshots stop including it.

## Seeing what is left out

The **eye** button in Changed files shows left-out files, dimmed, with the rule that leaves each out. Select
one to **Stop leaving out just this**, or stop the whole rule.

## Ready-made lists

When GitEase recognises a Unity, Unreal, Godot, Node or Python project, it offers that kind of project's usual
list once. **Leave them out** adds it; **No thanks** is remembered.

## The whole list

**Project settings… → Files left out** shows every rule with what it leaves out right now, and a **Remove** on
each. In [Advanced mode](topic:advanced/advanced-mode) the page ends with **Edit the .gitignore file as text**,
for rules the list can't write; saving it works the same way.

The list itself (`.gitignore`) never shows in Changed files. If someone edits it by hand, a notice offers to
**save** or **undo** that change.
