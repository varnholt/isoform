# Changelog

## Unreleased

### Features

- Retopology has a new default method, Quad Remesh: it rebuilds the model as
  evenly sized quads that follow its form and its hard edges, with edge loops
  around openings, instead of reducing the sampled triangles. A whole Game Boy
  at 8,000 triangles comes out about 95 % quads with almost no thin slivers,
  in about a second instead of several minutes. Also on the command line
  (`--method quads`) and for agents through the MCP server.
- Retopology can keep the parts of a group as separate pieces (Separate pieces
  in the panel, `--pieces` on the command line, `separate_pieces` for agents).
  Each button, foot, hinge and shell gets its own clean quads and its own
  object in the OBJ, so small parts keep their shape instead of melting into
  the case.
- View > Appearance: a Light theme next to the dark one, or Follow system to
  match Windows, Linux or the browser's preference, plus the interface size
  (85 % to 200 %) and the accent colour. The choice is remembered, also in the
  browser page. The viewport's backdrop and grid follow the theme; renders and
  exports (STL, glTF, OBJ, Shadertoy) look the same whatever the theme.

### Fixes

- The browser page shows the example after about 3 seconds instead of 12 or
  more. A quick draft of the scene is drawn while the full viewport shader is
  still being compiled, which takes about 10 seconds in Chrome on Windows
  once a scene has groups inside groups.
- The browser page no longer goes blank when you move a part so that it
  touches another (for example a tube into the example's box, or the ball
  upward). Measuring the moved part made Chrome drop the page's graphics. If
  the browser drops them anyway, the page now says so, keeps the scene and
  brings it back after a reload.
- The shader progress box shows its status and its note on separate lines,
  and only mentions "the last version" when a model is actually shown.
- The browser page waits for its service worker before it reloads itself on
  the first visit. Over a slow connection it could come back too early and
  never start.
- Big scenes build faster: the scene code is no longer repeated for the first
  part of every group. In the browser the viewport shades only the first
  surface a ray meets, so its graphics program no longer crashes the browser's
  GPU process, and the scene now shows in the viewport instead of a black area.
- The Modify panel's hint for a shape without material wraps instead of
  running past the panel edge, and the Print checks box lines up its two
  values and drops a note meant for developers.
- Every item in the main menu has an icon, including the shape types, units,
  tools and module items, and an action shows the same icon in the menu, the
  toolbar and the Create panel.

## 0.4.0 - 2026-12-24

### Fixes

- Dragging a part in a big scene no longer makes the graphics driver reset and
  close Isoform. Parts you are not moving are skipped while you drag, and a long
  Move drag stays whole.
- Sculpted detail is kept exactly when you save and reopen a scene, both for
  layered sculpts and for plain sculpts far from the surface.
- Skeleton fixes: a ball's ring follows the mouse when you size it, round ears
  stay round when a shape becomes a skeleton, and a skeleton is measured again
  after you change its pose.
- The Smooth brush now softens shapes about the size of the brush.
- Opening a scene shows progress while its objects are measured.
- The model stays in view while the Shadertoy window is open.
- Linux: open and save files through the desktop's own file dialog (zenity or
  kdialog).

### New

- Textured asset export: bake colour, normal and curvature maps and export a
  textured glTF or OBJ asset from the editor, with automatic UV unwrap.
- Repeat along curve: place copies of a part along a drawn stroke.
- Plugins: add your own exporters, commands and panels as compiled plugins.
- Print checks: see overhangs and thin walls in the viewport, or check a file
  from the command line.
- Surface snap: new and moved shapes can sit on the surface under the mouse.
- Outline handles: outline points have tangent handles for smooth curves.
- Text: build shapes from letters of an embedded open font.
- Animated lights and materials: keyframe lights, material values and
  switches; the Shadertoy export plays them too.
- Quad Flow remeshing makes cleaner quads with fewer thin triangles.
- A first browser version of the editor (open, save and example scenes).

### Speed

- Faster viewport: fewer waits on the graphics driver when measuring and
  shading, glass smoothing only where it is needed, and the first sharp image
  after the camera stops is drawn over several frames so the editor stays
  responsive.

### Known limits

- Not yet tried by hand on a Linux desktop; the Linux build passes its
  automated tests.
- macOS is not supported yet.
