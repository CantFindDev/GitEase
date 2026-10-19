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

## In the lists

Files stored alongside the project carry a small mark in Changed files and the File tree.

## Reserving

Big files are exactly the ones worth [reserving](topic:team/reserving) while you work on them.
