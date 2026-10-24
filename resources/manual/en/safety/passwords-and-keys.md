# Passwords and keys

Some files hold a password or a **key**: a long code that lets a program into an online service (a cloud
store, a payment service, an AI service, a game's signing key). A key works like the password to an account.

## Why it is dangerous to save one

- **Everyone who can see the project can read it**: your team, and everybody if the project is ever made public.
- **Anyone who has it can act as you**: get into the account, read its data, or run up bills in your name.
  People run programs that look through online projects for keys all day long.
- **It stays.** Once a key is in a snapshot it stays in the project's history even after you delete it from the
  file, and every copy of the project keeps it.

## What GitEase does

Before every save GitEase looks through the ticked files. When one seems to hold a password or a key, or is a kind
of file that usually does (a `.env` settings file, a signing key such as Android's `.keystore`, a file of saved
passwords), it stops and names each one, with the line it is on. It never shows the whole key: at most its
first few letters, which are only the service's mark.

- **Save without these files** saves everything else; the files stay in Changed files, unticked work for later.
- **Go back** saves nothing yet, so you can take the key out of the file first.
- **Save anyway** saves them as they are. Use it only when you are sure it isn't a real key, such as a made-up
  one in an example.

A file that only holds keys is best [left out](topic:saving/leaving-files-out) for good: right-click it in
Changed files and choose **Leave out**. Each person then keeps their own copy on their computer.

## If a key was already saved or uploaded

Deleting it from the file is not enough, because older snapshots still hold it. Go to the service the key
belongs to, make a new key and turn the old one off. Then the old one is useless to anyone who found it.

Online services check too: if GitHub or GitLab finds a key in an upload, they refuse it with
[GE-421](topic:troubleshooting/error-codes).
