# When a file is too big to upload

GitHub refuses single files bigger than 100 MB in normal snapshots. If an upload is refused for that reason,
GitEase explains it and offers to fix it:

1. It sets up that kind of file to be stored alongside the project.
2. It converts your snapshots that **aren't uploaded yet**, so the big file moves out of them.
3. Sync again.

Snapshots already uploaded are never changed. Everything is kept safe first.
