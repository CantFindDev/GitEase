# Reserving files

**Reserving** a file tells your team "I'm working on this, please don't change it". It matters most for files
that can't be combined line by line, like a Photoshop file, a video or a 3D scene.

## Reserve and give back

In a shared project, right-click any file in Changed files or the File tree → **Reserve this file**, or click
the lock beside it. With several files picked, **Reserve these N files** reserves them all. When you are done,
**Give it back**.

## Reserved automatically

In an online project, changing a big file reserves it for you on its own, so nobody else starts changing it
too. Changed files, deleted ones and renamed ones count; a new file doesn't, since only you have it. When **Sync**
has uploaded your change, GitEase gives the file back. Files you reserved yourself stay reserved until you give
them back.

If someone else already holds a file you changed, a notice says who: you can **Put my change aside** (only that
file, the rest of your work stays) or **Keep it anyway** and wait for them to give it back. GitEase never takes a
reservation away from anyone.

The team chooses how this works in **Project settings → Big files → Reserving automatically**: switch it off,
also reserve scenes and prefabs (text files that can't be put together line by line), name versions where it is
off (like `release/*`) and folders it leaves alone.

## What others see

A lock with your name beside the file, everywhere. GitEase won't let them save that file until you give it
back — the rest of their work can still be saved.

## Reserved files

The **Reserved files** screen (Ctrl+4) lists every reservation: yours with **Give it back**, others' with who
holds them. Only the person who reserved a file can give it back; GitEase never forces one open.

For big files stored alongside the project, the server itself also refuses uploads of a file someone else
reserved.
