# Agent instructions

Notes for AI coding tools that work in this repository.

## Commits

- Write commit messages in the plain imperative style used in the history: a short
  subject line, a blank line, then a few sentences that say why the change is needed.
- Do not add AI attribution of any kind. No "Generated with ..." line, no
  `Co-Authored-By:` trailer for a tool or an assistant, no emoji footer.
- Commit only the files that belong to the change. Do not commit build output,
  `build/` helpers or local snapshots.

## Code

- C++23, 4-space indent, formatted with `clang-format` 18 using `_clang-format`.
- Shaders in `shaders/` are embedded at build time: rebuild the target after you
  change one.
- Run `python tools/build.py --target core_tests --test` and
  `python tools/check_glsl.py` before you push.
- After changing an interactive tool (sculpting, drag creation, curve tools, Fix surface, gizmo drags,
  retopology), run `python tools/check_editor_tools.py`. It plays one scripted stroke per tool in the
  editor and checks that it exits cleanly and changes the picture. It needs a GPU, so it is a local
  check and not part of CI; a full run takes a few minutes.
- After changing retopology or Quad Remesh, run `python tools/quad_flow_score.py --check`. It exports the proof
  models (the crochet bear and the Game Boy SP) and fails when one got clearly worse than the baseline in
  `tools/quad_flow_baseline.json`. It needs a GPU, so it is a local check; it takes about 20 seconds. Without
  `--check` it scores every example and draws wireframe pictures with the poles marked, see "Quad flow score" in
  `docs/retopology.md`. When a change makes the proof models better, record the new numbers with
  `--write-baseline` and update the table there.
  Proof pictures for a quad change come from `--compare <old cli> <new cli> --out <folder>`: both builds at low
  budgets, one table and side-by-side wireframes per model.

- After changing Auto Unwrap, run `ctest --test-dir build -R cli_asset_uv_layout`. It exports every example as a
  game asset and fails when a texture layout has a mirrored or overlapping triangle or the export warns about it. It
  needs a GPU, so it is a local check; it takes two to three minutes.

## Releases

- Follow the checklist in `docs/releasing.md`, including the itch.io page notes.

## Pull requests

- Keep a PR in draft until the author asks for a review.
- Do not merge. Do not push to `main`.
