#include "core/errors/ErrorCatalog.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <initializer_list>

namespace gitease::core {
namespace {

using Kind = UserFacingError::Kind;

struct RawEntry {
    const char *code;
    Kind kind;
    const char *topic;
    const char *title;
    const char *message;
    const char *suggestion;
    std::initializer_list<const char *> phrases;
    const char *keywords;
};

// Order matters: the first entry with a matching phrase wins, so specific problems come before
// general ones (e.g. "Permission denied (publickey)" is a sign-in problem, not a file problem).
const RawEntry kEntries[] = {
    // ---- Git itself and the project folder (1xx) ----
    {"GE-102", Kind::UntrustedFolder, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Git doesn't trust this folder yet"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This folder belongs to a different user account on this computer, so Git refuses to work in it for safety."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Open a folder that belongs to your own account, or ask the owner of the computer for help."),
     {"dubious ownership", "safe.directory"}, "owner ownership shared drive usb"},
    {"GE-104", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The project's history is damaged"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some of the files Git uses to remember your snapshots are broken or missing. This can happen after a crash, a full disk or a sync tool (like Dropbox or OneDrive) changing the hidden .git folder."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Don't delete anything. If the project is online, get a fresh copy (Clone) into a new folder and copy your newest files over. Keep projects out of Dropbox/OneDrive folders."),
     {"object file", "loose object", "is corrupt", "bad object", "fatal: bad tree", "broken link from",
      "missing blob", "missing tree", "index file corrupt", "bad signature 0x", "unable to read tree"},
     "corrupt broken damaged dropbox onedrive crash"},
    {"GE-105", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The disk is full"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "There isn't enough free space on this drive to finish."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Free up some space (empty the trash, delete big files you don't need), then try again."),
     {"no space left on device", "not enough space", "disk quota exceeded"}, "space full storage drive"},
    {"GE-106", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This folder can't be changed"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The project is on a drive or in a folder that is read-only."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Copy the project to a normal folder on your computer (for example Documents) and open it from there."),
     {"read-only file system", "read only file system"}, "readonly locked drive"},
    {"GE-107", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Something is still unfinished"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "An earlier action (bringing changes in or syncing) was not finished, so Git won't start a new one."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Finish deciding about the changed files, or choose \"Cancel and go back\"."),
     {"you have not concluded your merge", "merge_head exists", "rebase-merge directory", "rebase-apply directory",
      "it seems that there is already a rebase", "you are in the middle of", "cherry-pick is already in progress",
      "a cherry-pick or revert is already in progress"},
     "unfinished in progress merge rebase"},
    {"GE-108", Kind::RepositoryBusy, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Another program is working on this project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A different Git program is using this project right now."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Wait a moment and try again. If it keeps happening, close other Git tools and restart your computer."),
     {"index.lock", "another git process seems to be running", ".lock': file exists", "unable to create '"},
     "lock busy locked another program"},
    {"GE-109", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A Git settings file is broken"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "One of Git's settings files contains something Git can't read."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Ask someone who knows Git to fix the file named in the details (usually .gitconfig or .git/config)."),
     {"bad config line", "bad config variable", "fatal: bad numeric config value", "invalid config"},
     "config settings gitconfig"},
    {"GE-110", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A project check stopped this"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This project runs its own checks (\"hooks\") before snapshots or uploads, and one of them said no."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Read the details to see what the check wants, or ask the person who set up the project."),
     {"hook declined", "pre-commit hook", "hook exited with error", "pre-push hook", "commit-msg hook"},
     "hook check pre-commit"},
    {"GE-103", Kind::NotARepository, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This folder isn't tracked yet"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase isn't keeping snapshots of this folder."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Choose a different folder, or start tracking this one."),
     {"not a git repository"}, "tracked repository folder open"},

    // ---- Online: sign-in, permissions, uploads (4xx) ----
    {"GE-419", Kind::SignInFailed, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Your organization needs extra sign-in"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This project belongs to an organization that requires single sign-on (SSO) before apps may use it."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Open github.com, go to Settings → Applications → Authorized OAuth Apps → GitEase, and grant access to the organization. Then try again."),
     {"saml sso", "single sign-on", "sso enforcement"}, "sso saml organization company"},
    {"GE-407", Kind::SignInFailed, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The SSH key wasn't accepted"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This project's online address uses an SSH key, and the server didn't accept the key on this computer."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Sign in with GitHub in GitEase and use the project's https:// address instead, or ask for help setting up an SSH key."),
     {"permission denied (publickey", "host key verification failed", "no matching host key", "load key"},
     "ssh key publickey"},
    {"GE-405", Kind::SignInFailed, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Sign-in didn't work"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The server didn't accept your sign-in for this project."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Sign in with GitHub again (Account → Sign in). If you are signed in, check that your account has access to this project."),
     {"authentication failed", "could not read username", "could not read password", "terminal prompts disabled",
      "returned error: 401", "invalid username or password", "bad credentials", "support for password authentication was removed"},
     "login password token sign in account 401"},
    {"GE-421", Kind::NoPermission, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitHub blocked the upload because it contains a secret"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitHub found something that looks like a password or access key in your snapshots and refused the upload to protect you."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Remove the secret from the file, save a new snapshot and ask someone who knows Git to help remove it from older snapshots. The details name the file."),
     {"gh013", "push protection", "secret scanning", "repository rule violations"}, "secret password key token blocked rules"},
    {"GE-409", Kind::NoPermission, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This version is protected online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The project's owners don't allow uploading directly to this version."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Start a new version, publish that, and ask the owners to bring it in."),
     {"protected branch", "gh006", "branch is protected", "cannot force-push to this protected branch"},
     "protected branch rules main"},
    {"GE-406", Kind::NoPermission, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "You don't have permission"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "You're signed in, but your account isn't allowed to change this online project."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Ask the project's owner to add you as a collaborator, or sign in with a different account."),
     {"returned error: 403", "permission to ", "access denied", "you are not allowed", "write access to repository not granted",
      "the requested url returned error: 403"},
     "permission forbidden access collaborator 403"},
    {"GE-404", Kind::RemoteNotFound, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The online project wasn't found"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "There's no project at this address, or it's private and your account can't see it."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Check the address for typos. If the project is private, sign in with an account that has access."),
     {"repository not found", "returned error: 404", "does not appear to be a git repository", "project not found"},
     "not found missing address url private 404"},
    {"GE-408", Kind::PushRejected, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Someone uploaded first"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The online copy has new snapshots you don't have yet, so yours can't be uploaded on top of an old state. Nothing was overwritten."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Click Sync: GitEase gets their changes first, puts your snapshots after them and then uploads."),
     {"[rejected]", "non-fast-forward", "fetch first", "updates were rejected", "tip of your current branch is behind",
      "failed to push some refs", "stale info"},
     "rejected push upload behind conflict someone else"},
    {"GE-411", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Large files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A file is too big for GitHub"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitHub doesn't accept single files larger than 100 MB in normal snapshots."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Turn on large file support (Git LFS) for this kind of file, or keep the file outside the project. The details name the file."),
     {"gh001", "exceeds github's file size limit", "large files detected", "this exceeds", "file size limit"},
     "big large file 100mb size lfs"},
    {"GE-412", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Large files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Large file support is missing"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This project stores big files with Git LFS, but Git LFS isn't installed on this computer."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Install Git LFS from git-lfs.com (or reinstall GitEase, which includes it), then try again."),
     {"git-lfs' was not found", "git-lfs: command not found", "git: 'lfs' is not a git command", "git-lfs filter-process: git-lfs: command not found"},
     "lfs large files install"},
    {"GE-422", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Large files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This computer can't store big files separately yet"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Storing big files (photos, videos, 3D scenes) separately needs Git LFS, and it isn't installed on this computer."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Install Git LFS from git-lfs.com (or reinstall GitEase, which includes it), then try again."),
     {}, "lfs large files install big photos video setup"},
    {"GE-413", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Large files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The online storage for large files is full"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The account that owns this project has used up its storage or bandwidth for large files."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Ask the project's owner to buy more storage on GitHub, or remove large files you no longer need."),
     {"over its data quota", "exceeded its lfs budget", "lfs quota", "bandwidth limit"}, "quota storage lfs budget full"},
    {"GE-414", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Large files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Someone else reserved a file you changed"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A teammate reserved one of the files you changed, so it can't be uploaded yet. Nothing of yours was lost."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Ask them to give it back when they're done, then sync again. The details name the file."),
     {"cannot update locked files", "locked by", "lock exists", "already locked"},
     "lock locked reserved reserve teammate"},
    {"GE-402", Kind::NetworkUnavailable, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A security certificate problem"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The connection to the server couldn't be verified as safe. This often happens on company or school networks, or when the computer's date is wrong."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Check that your computer's date and time are correct. On a company network, ask IT for help."),
     {"ssl certificate problem", "server certificate verification failed", "unable to get local issuer certificate",
      "certificate verify failed", "schannel", "ssl_connect", "self signed certificate"},
     "ssl certificate https security date time company network"},
    {"GE-403", Kind::NetworkUnavailable, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A proxy is blocking the connection"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Your network sends connections through a proxy, and it didn't let GitEase through."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Try another network, or ask your IT department to allow github.com."),
     {"proxy", "received http code 407", "407 proxy authentication"}, "proxy firewall company network"},
    {"GE-418", Kind::NetworkUnavailable, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Too many requests right now"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The server asked GitEase to slow down."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Wait a few minutes and try again."),
     {"rate limit", "too many requests", "returned error: 429", "secondary rate limit"}, "rate limit slow wait 429"},
    {"GE-410", Kind::NetworkUnavailable, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The connection broke off"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The connection to the server stopped in the middle, often because of a slow or unstable network or a very large upload."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Try again. On a slow connection, upload fewer or smaller files at a time."),
     {"the remote end hung up unexpectedly", "rpc failed", "early eof", "unexpected disconnect", "returned error: 500",
      "returned error: 502", "returned error: 503", "returned error: 504", "http/2 stream", "curl 18", "curl 56",
      "connection reset", "broken pipe", "operation too slow"},
     "hung up disconnected slow unstable timeout server"},
    {"GE-401", Kind::NetworkUnavailable, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The server took too long to answer"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase waited for the server, but it didn't answer in time."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Check your internet connection and try again in a moment."),
     {"connection timed out", "timed out", "operation timed out"}, "timeout slow waiting"},
    {"GE-400", Kind::NetworkUnavailable, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Can't reach the server"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase couldn't connect to the place where this project is shared."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Check your internet connection and try again."),
     {"could not resolve host", "failed to connect", "network is unreachable", "could not read from remote repository",
      "couldn't connect to server", "no route to host", "name or service not known", "temporary failure in name resolution",
      "unable to access"},
     "offline internet wifi network connection"},
    {"GE-415", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This project already has an online copy"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase tried to connect the project to an online copy, but it's already connected to one."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Use Sync to upload to the existing online copy."),
     {"remote origin already exists", "remote already exists"}, "remote origin already connected"},
    {"GE-416", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This project isn't online yet"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "There's no online copy to upload to or download from."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Click \"Publish to GitHub\" to put the project online."),
     {"no configured push destination", "no such remote", "does not have a remote", "'origin' does not appear"},
     "remote publish online origin"},
    {"GE-417", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This version isn't online yet"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The version you're on hasn't been published, so there's nothing to get for it."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Click Sync to publish this version."),
     {"has no upstream branch", "no tracking information", "there is no tracking information", "couldn't find remote ref"},
     "upstream tracking published version"},
    {"GE-420", Kind::GitProblem, QT_TRANSLATE_NOOP("ErrorCatalog", "Online"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The folder isn't empty"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase can only download a project into a new, empty folder."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Pick a different folder, or a new folder name."),
     {"already exists and is not an empty directory"}, "clone download folder exists"},

    // ---- Snapshots, versions and bringing changes together (3xx) ----
    {"GE-300", Kind::IdentityMissing, QT_TRANSLATE_NOOP("ErrorCatalog", "Snapshots"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Tell GitEase who you are"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Each snapshot records who made it, but your name and email aren't set yet."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Enter your name and email, then save the snapshot again."),
     {"author identity unknown", "please tell me who you are", "empty ident name", "unable to auto-detect email address",
      "committer identity unknown"},
     "name email identity who author"},
    {"GE-310", Kind::Conflicts, QT_TRANSLATE_NOOP("ErrorCatalog", "Bringing changes together"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Two people changed the same file"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some files were changed in both places, and GitEase needs you to decide what to keep. Nothing is lost."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Go to \"Changed files\" and decide for each file marked \"Both changed\", then click Finish."),
     {"automatic merge failed", "conflict (", "could not apply", "resolve all conflicts", "merge conflict",
      "after resolving the conflicts"},
     "conflict both changed merge same file"},
    {"GE-306", Kind::Conflicts, QT_TRANSLATE_NOOP("ErrorCatalog", "Bringing changes together"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some decisions are still open"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "There are files changed in two places that still need a decision."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Decide what to keep for every file marked \"Both changed\" first."),
     {"you need to resolve your current index first", "unmerged files", "needs merge", "is unmerged",
      "because you have unmerged files"},
     "unmerged decide conflict open"},
    {"GE-308", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Bringing changes together"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "These projects have nothing in common"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The online copy and your project started separately, so Git won't mix them automatically."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Download the online project into a new folder and copy your files into it, or ask for help."),
     {"refusing to merge unrelated histories", "unrelated histories"}, "unrelated history different project"},
    {"GE-203", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Unsaved changes are in the way"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some files you changed would be replaced by this action."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Save a snapshot or put your work aside first, then try again."),
     {"would be overwritten by", "your local changes to the following files", "please commit your changes or stash them",
      "cannot pull with rebase: you have unstaged changes", "you have unstaged changes", "your index contains uncommitted changes"},
     "overwritten local changes unsaved stash put aside"},
    {"GE-204", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "New files are in the way"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some new files in your folder have the same names as files this action would create."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Save them in a snapshot, put your work aside, or rename them, then try again."),
     {"untracked working tree files would be", "untracked files would be overwritten", "would be removed by"},
     "untracked new files overwritten"},
    {"GE-313", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Put aside"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Kept work couldn't be brought back"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some files in your folder are in the way of the kept work."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Save or put aside what you're working on now, then bring it back again."),
     {"could not restore untracked files from stash", "already exists, no checkout", "conflicts in index"},
     "stash put aside bring back"},
    {"GE-312", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Snapshots"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "There are no snapshots yet"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "This needs at least one saved snapshot."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Save your first snapshot in \"Changed files\"."),
     {"does not have any commits yet", "your current branch appears to be broken", "bad default revision 'head'"},
     "empty first snapshot no commits"},
    {"GE-302", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Versions"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "That version name can't be used"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Version names can't contain spaces at the ends or some special characters."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Use letters, numbers and dashes, for example \"new-cover\"."),
     {"is not a valid branch name", "not a valid ref name", "invalid branch name"}, "version name branch invalid"},
    {"GE-303", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Versions"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A version with that name already exists"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Every version needs its own name."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Pick a different name."),
     {"already exists"}, "version name exists duplicate"},
    {"GE-304", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Versions"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "That version still has work that isn't anywhere else"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Deleting it would lose snapshots that aren't part of any other version."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Bring it into another version first; then it can be deleted safely."),
     {"is not fully merged"}, "delete version unmerged lose"},
    {"GE-305", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Versions"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "You can't delete the version you're on"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The version you're working on can't be deleted."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Switch to a different version first."),
     {"cannot delete branch", "checked out at"}, "delete current version"},
    {"GE-311", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Versions"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "That version or snapshot doesn't exist"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase couldn't find what this action refers to. It may have been renamed or deleted in the meantime."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Refresh (switch tabs or reopen the project) and try again."),
     {"unknown revision", "ambiguous argument", "invalid reference", "not a valid object name", "did not match any file(s) known to git",
      "bad revision", "no such ref"},
     "missing version snapshot not found reference"},
    {"GE-301", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Snapshots"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Nothing new to save"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The files you picked are exactly the same as in the last snapshot."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Change something first, or tick the files you changed."),
     {"nothing to commit", "no changes added to commit", "nothing added to commit"}, "nothing save commit empty"},

    // ---- Files (2xx) ----
    {"GE-205", Kind::NotAllowed, QT_TRANSLATE_NOOP("ErrorCatalog", "Files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A file name isn't allowed on this computer"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "The project contains a file whose name this operating system doesn't allow (for example CON, AUX, names ending with a dot, or characters like : * ? on Windows)."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Ask the person who added the file to rename it on their computer and save a snapshot."),
     {"invalid path", "invalid filename", "is not a valid filename", "cannot create directory"},
     "file name invalid windows characters"},
    {"GE-201", Kind::PathTooLong, QT_TRANSLATE_NOOP("ErrorCatalog", "Files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A file path is too long"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Some files are inside very deeply nested folders, and Windows can't handle paths that long by default."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Move the project to a shorter folder path (for example closer to your drive's root), or turn on long path support when GitEase offers it."),
     {"filename too long", "path too long", "file name too long"}, "long path windows 260"},
    {"GE-200", Kind::FileInUse, QT_TRANSLATE_NOOP("ErrorCatalog", "Files"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "A file is in use"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Another program has a file from this project open, so it can't be changed."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Close the program using this file and try again."),
     {"used by another process", "device or resource busy", "unable to unlink", "permission denied", "invalid argument",
      "sharing violation", "deletion of directory", "resource temporarily unavailable"},
     "in use open program locked photoshop"},

    // ---- Not matched from output: used directly by GitEase (1xx / 9xx) ----
    {"GE-100", Kind::GitNotRunnable, QT_TRANSLATE_NOOP("ErrorCatalog", "Project"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase couldn't run Git"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Git didn't start or stopped unexpectedly."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Try again. If this keeps happening, reinstall GitEase (it includes Git) and restart your computer."),
     {}, "git start crash install antivirus"},
    {"GE-900", Kind::UnexpectedOutput, QT_TRANSLATE_NOOP("ErrorCatalog", "Other"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "GitEase didn't understand Git's answer"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Git worked, but replied in a way GitEase doesn't expect. Your files were not changed."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Make sure Git is up to date, then try again."),
     {}, "unexpected answer version outdated"},
    {"GE-999", Kind::Unknown, QT_TRANSLATE_NOOP("ErrorCatalog", "Other"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Something went wrong"),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Git reported a problem GitEase doesn't recognize yet."),
     QT_TRANSLATE_NOOP("ErrorCatalog", "Try again. If it keeps happening, copy the details (they include the exact message) and search for it online or ask for help."),
     {}, "unknown other unrecognized"},
};

QString translated(const char *text)
{
    return QCoreApplication::translate("ErrorCatalog", text);
}

} // namespace

const QList<ErrorEntry> &ErrorCatalog::entries()
{
    // Built on first use so the texts are translated with the language active by then.
    static const QList<ErrorEntry> all = [] {
        QList<ErrorEntry> list;
        for (const RawEntry &raw : kEntries) {
            ErrorEntry entry;
            entry.code = QString::fromLatin1(raw.code);
            entry.kind = raw.kind;
            entry.topic = translated(raw.topic);
            entry.title = translated(raw.title);
            entry.message = translated(raw.message);
            entry.suggestion = translated(raw.suggestion);
            for (const char *phrase : raw.phrases)
                entry.phrases.append(QString::fromLatin1(phrase));
            entry.keywords = QString::fromLatin1(raw.keywords).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            list.append(entry);
        }
        return list;
    }();
    return all;
}

const ErrorEntry *ErrorCatalog::match(const QString &output)
{
    if (output.trimmed().isEmpty())
        return nullptr;
    const QString text = output.toLower();
    for (const ErrorEntry &entry : entries()) {
        for (const QString &phrase : entry.phrases) {
            if (text.contains(phrase))
                return &entry;
        }
    }
    return nullptr;
}

const ErrorEntry *ErrorCatalog::find(const QString &code)
{
    for (const ErrorEntry &entry : entries()) {
        if (entry.code.compare(code.trimmed(), Qt::CaseInsensitive) == 0)
            return &entry;
    }
    return nullptr;
}

QList<const ErrorEntry *> ErrorCatalog::search(const QString &query)
{
    const QStringList words = query.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QList<const ErrorEntry *> found;
    for (const ErrorEntry &entry : entries()) {
        const QString haystack = QStringList{entry.code, entry.topic, entry.title, entry.message, entry.suggestion,
                                             entry.phrases.join(QLatin1Char(' ')), entry.keywords.join(QLatin1Char(' '))}
                                     .join(QLatin1Char('\n'))
                                     .toLower();
        if (std::all_of(words.cbegin(), words.cend(), [&](const QString &word) { return haystack.contains(word); }))
            found.append(&entry);
    }
    return found;
}

UserFacingError ErrorCatalog::toError(const ErrorEntry &entry)
{
    UserFacingError error;
    error.kind = entry.kind;
    error.title = entry.title;
    error.message = entry.message;
    error.suggestion = entry.suggestion;
    error.code = entry.code;
    return error;
}

} // namespace gitease::core
