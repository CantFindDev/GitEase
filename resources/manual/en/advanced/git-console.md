# The Git console

The **Git console** (Advanced mode, Ctrl+6) runs any Git command you type in the open project, with Git's own
answer.

![The Git console.](images/git-console.png)

*The Git console.*

GitEase still looks after you:

- Commands that only look run straight away.
- Commands that change the project get a **safety backup** first.
- Commands that can throw work away or change what others have are explained, and you type the command's name
  to confirm.
- Commands that need a terminal or an editor window (like `rebase -i`) are refused, with why.

Up and Down go through the commands you typed before.
