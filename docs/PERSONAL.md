# Personal FluidWin repository

`nadeemdevapps/FluidWin` is the personal copy of FluidWin. It is not a mirror of the
upstream repository and it does not need to stay in sync with it.

## Branch policy

- `main` is the personal branch. All personal features, fixes, experiments and
  documentation are committed **directly to `main`** and pushed to `origin/main`.
- `personal/*` branches are optional testing branches. After testing, the work is
  merged or fast-forwarded into `main`.
- `feat/*` and `contrib/*` branches exist only for upstream pull requests. They are
  based on `upstream/main`, stay separate from personal work, and are not part of
  `main` unless the upstream PR is merged or the work is deliberately brought back.

## Remotes

- `origin` = `https://github.com/nadeemdevapps/FluidWin.git` (this repository; push).
- `upstream` = `https://github.com/clooudfn/FluidWin.git` (fetch only).

`upstream` is used only when we want a new upstream release. Conflicts are resolved
on a branch and then merged into `main`.

## Ownership

- The repository is personal: only the owner can push. There are no collaborators.
- Commits are authored by the owner (`Nadeem <nadeem.devapps@gmail.com>`), so GitHub
  links them to the `nadeemdevapps` account.
- Upstream pull requests are optional. If the upstream owner merges them, great; if
  not, the personal app continues from `main`.
- Features that only make sense with specific hardware are not kept. The Logitech
  G HUB widget was removed because there is no Logitech hardware here.

`WORKLOG.md` is the local work log (ignored by git); it records each change and how
it was verified. This file is the tracked policy note.
