# FMOD Studio projects

If your sounds are made in **FMOD Studio**, GitEase shows what you changed the way Studio names it, and lets
you hear it, without you reading any of the files Studio writes.

## Seeing what changed

FMOD Studio saves a project as many small files with long, made-up names. GitEase gathers them into one row,
**FMOD project changes**, in Changed files, in every snapshot and in Put aside. Tick it to save the whole
project together.

Click the row to see each event, bus, bank or sound file that was added, taken out, renamed, moved or changed,
and what changed inside it, for example *Audio 1 › Multi instrument: Volume was -13.5 dB, now -9 dB*.

- A sound in the project's **Assets** folder says which events play it (**Played by**).
- A built bank (`.bank`) says which bank in Studio it was built from and how many events it holds
  (**Built from**), and what changed inside it (**Changed inside**): events put in or taken out, events that
  changed and sounds that changed. GitEase reads this from the FMOD project, never from the bank file itself.
- If you keep built banks in the project and change events without building their bank again, the list warns
  you: the game would still play the old sounds. In FMOD Studio choose **File › Build**, then save the banks
  too.

## Hearing it

With FMOD Studio on your computer, each changed event has **Hear before** and **Hear now**. GitEase plays the
event in your own FMOD Studio, so it sounds exactly as it will in the game. Without FMOD Studio the list says
so and shows everything else as usual.

- **Hear now** plays your project as it is.
- **Hear before**, and anything from an older snapshot, opens a copy of the project as it was. FMOD Studio
  puts your own project away while the copy is open. If it asks whether to save your project, answer it in
  FMOD Studio; anything you don't save is kept and comes back when your project opens again. **Back to my
  project** opens yours again.
- The copies are GitEase's own and live inside the project's hidden Git folder. They go away once FMOD Studio
  is back on your project.

## Files to leave out

FMOD Studio keeps some folders for this computer only: `.cache`, `.unsaved` and `.user`. When GitEase sees an
FMOD project it offers to leave them out, so they never end up in a snapshot.

See also [What each kind of file shows](topic:viewing/file-types).
