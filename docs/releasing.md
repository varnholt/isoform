# Releasing

Follow these steps in order. A release is not done until the itch.io page shows the
new version and its notes. butler uploads the builds but does not touch the page text,
so step 7 is easy to forget.

## Before the tag

1. Open a PR "Prepare release X.Y.Z" that bumps the version in `CMakeLists.txt` and adds
   a `## X.Y.Z` section to `CHANGELOG.md`. Write the entries for users, in plain words.
2. On that branch, run the checks:
   - `python tools/build.py --target core_tests --test`
   - `python tools/check_glsl.py`
   - `python tools/check_editor_tools.py` (needs a GPU, so it only runs locally; takes a
     few minutes)
3. Merge the PR once CI is green.

## Tag and builds

4. Tag the merge commit on `main` and push the tag:
   `git tag vX.Y.Z && git push origin vX.Y.Z`.
   CI builds Windows and Linux, then publishes a GitHub release with
   `isoform-windows.zip` and `isoform-linux.zip`. Wait until that release exists.
5. Download both zips from the GitHub release.

## itch.io

6. Upload the builds with butler:

       butler push isoform-windows.zip midnight-machine/isoform:windows --userversion X.Y.Z
       butler push isoform-linux.zip midnight-machine/isoform:linux --userversion X.Y.Z

7. Update the notes on the page. butler does not do this, and itch.io has no API for it.
   - Print the notes: `python tools/itch_notes.py X.Y.Z`. It prints HTML with one short
     bullet per changelog entry and leaves out Build and Documentation entries. Read it
     and shorten or reword where needed.
   - Open https://itch.io/game/edit/5660424 and edit the description in its HTML view.
   - Patch release (X.Y.Z with Z > 0): add the bullets to the existing "New in X.Y"
     section. Minor or major release: add a new "New in X.Y" section above the previous
     one.
   - Save.
8. Minor or major release: write a devlog post on itch.io (Community > Devlog > New
   post) with the same notes, so followers get notified. Patch releases need no post.

## Check

9. Open https://midnight-machine.itch.io/isoform in a private window and check that:
   - the download list shows version X.Y.Z for Windows and Linux,
   - the description shows the new notes,
   - for a minor or major release, the devlog post is listed.
