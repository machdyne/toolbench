# Releasing

1. Set `TBN_VERSION` in `CMakeLists.txt` and add a `## M.mm (YYYY-MM)`
   section at the top of `CHANGELOG.md` (it becomes the release notes).
2. Commit and push; wait for CI to pass.
3. Either Actions > ci > Run workflow with `vM.mm`, or
   `git tag vM.mm && git push origin vM.mm`.

CI builds every tool for every board, runs the tests, and publishes the
release with the `.uf2` files and `SHA256SUMS`. A version that doesn't
match `TBN_VERSION` stops the release before anything is published.

The `toolbelt` submodule is pinned to a Toolbelt release; to move it:
`cd toolbelt && git fetch --tags && git checkout vX.Y && cd .. && git add toolbelt`.
