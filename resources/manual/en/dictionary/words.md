# GitEase words and Git words

GitEase uses plain words. If you know Git, or read about it elsewhere, this is what they mean:

| GitEase | Git |
|---|---|
| Snapshot | Commit |
| Save a snapshot | Commit |
| Version | Branch |
| Switch to a version | Checkout / switch |
| Your own copy of a version | A local branch (`gitease/<you>/<version>`) |
| Sync | Fetch, rebase or merge, then push |
| Check for changes | Fetch |
| Bring in | Merge (or rebase when only your snapshots move) |
| Line up versions | Merge everything into one branch and fast-forward the others |
| Put aside | Stash |
| Safety backup | A stash-like commit under `refs/gitease/backup/` |
| Go back to a snapshot | Detached HEAD checkout |
| Undo this snapshot | Revert |
| You and someone else changed the same file | Merge conflict |
| Leave out | `.gitignore` |
| Stop keeping this file | `git rm --cached` |
| Big files stored alongside | Git LFS |
| Reserve / give back | `git lfs lock` / `unlock` |
| The server | The remote (`origin`) |
| Notes, tags, actions | Files on GitEase's own shared history, `refs/gitease/shared/main` |

**Settings → Wording → Original Git words** (Advanced mode) shows Git's words throughout GitEase.
