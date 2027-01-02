# Changelog

## 0.8.0

Ropes and chains you draw where you need them, screws and parts with sizes of your own, and a place to keep the parts you
build yourself.

### Parts

- Save as part: right-click an object or group and keep it as a part of your own. It shows in the Parts panel under My
  Parts, drawn in the chosen icon style; a click or drag puts a copy into any scene, and a right-click on its tile renames,
  replaces or deletes it. Not in the browser version, which could not keep the parts.
- Save as part: right-click an object or group and keep it as a part of your own. It shows in the Parts panel under My Parts,
  drawn in the chosen icon style; a click or drag puts a copy into any scene, and a right-click on its tile renames, replaces
  or deletes it. Not in the browser version, which could not keep the parts.
- Fine relief stays visible when the camera stands far away and zooms in, in the view and in high quality pictures. Before,
  it was smoothed over, such as the fibres of wood seen from three metres.
- Twisted and bent objects are drawn wherever they stand. Before, one that stood about a metre from the middle of the scene,
  or a long one that stood nearer, could stay invisible.
- Ropes and chains are drawn from start to end: click Rope or Chain in the Parts panel, press where it starts and drag to
  where it ends, on a model or on the floor. The rope gets the length for it, the chain the number of links. A plain click
  places one of the usual length.
- New ropes and chains are straight; Hang bends them. Saved scenes keep theirs.
- A new part or shape shows its main values on a small card beside it, such as the length and diameter of a rope or the
  size and length of a screw, so nothing has to be scaled to size. The rest is under Properties as before.
- Screws, nuts, washers, rivets, threaded inserts and standoffs can have sizes of their own, such as the width and height
  of a screw's head or the hole of a washer. The field shows "standard" until you set a size, and 0 goes back to it. The
  exported mesh follows.
- The same goes for ball bearings (bore, outside, width), pointer knobs (base and grip), toggle switches (lever, thread,
  body), push buttons and indicator lamps (bezel, cap or lens, body), T-slot profiles (slot, lip, bore), cooling fans
  (width, screw holes, hub), the solder legs of USB-C ports, rocker switches (bezel, body), cable glands (wrench width,
  thread), round connectors (shell, contacts, solder pins) and the ridges of knurled knobs.
- Clearance, slotted, counterbore and countersunk holes can have a width of their own, and the last two a pocket or head
  size to match a screw whose head you changed.
- A click on a pattern, hole, recess or seam always shows something, and never changes an object without asking. With an
  object selected you choose between it and a new sample; with nothing selected you get a sample, beside the model when
  there is one. Before, a pattern went onto whatever was still selected, such as the rope just added.
- Patterns are no longer put on ropes, chains and springs from the Parts panel: they only cut them up. The panel says so
  and offers a sample.
- A hole that is clicked starts on top of the selected object, and one that is dropped cuts the object under the mouse.
  Before, it went to the middle of the view, or missed the object when another one was selected.

### Editor

- Every tile of the Create and Parts panels is drawn in the icon style chosen in the View menu, with its colours and dark
  outline: shapes, 2D profiles, lights, parts, holes, patterns and your own shapes. Before, shaded pictures replaced the
  icons one after the other. The Creator shows the shape you work on in the same style.
- The pictures of everything that comes with Isoform are built in, so nothing is drawn at the first start. Your own shapes
  are drawn once and kept until you change them.
- The shapes and materials on the left are smaller, so more of them fit, and a Size slider above them sets how large they
  are. Ctrl+mouse wheel over them does the same. The size is remembered.
- A selected object keeps its own colours: only its outline shows that it is selected. Before, it turned orange, which hid
  the material being edited.

### Examples

- Three swords, made entirely in Isoform: Eclipse, Thorn and Raven. Eclipse is an example scene; the other two are large,
  so all three are a download of their own beside the release.

### Fixed

- Twisted and bent objects are drawn wherever they stand. Before, one that stood about a metre from the middle of the
  scene, or a long one that stood nearer, could stay invisible.
- Fine relief stays visible when the camera stands far away and zooms in, in the view and in high quality pictures. Before,
  it was smoothed over, such as the fibres of wood seen from three metres.
- High quality pictures of large scenes no longer show faint grainy patches on plain surfaces when noise removal is on.
- Countersunk screws sit flush in a countersunk hole of their size. The cone of the hole was a little too narrow for the
  head, by 0.07 mm for M2 up to 0.28 mm for M12. Holes in saved scenes get the wider cone too; at the surface they are as
  wide as before.
- The fibres of a rope meet where two strands touch.

### Command line and agents

- `save-part` keeps objects of a scene as a part of your own, with modifiers, materials, paint and sculpts. `parts` lists
  it and `add-part` copies it into other scenes.
- `isoform_cli add-part` and the `add_part` agent tool take the two ends of a rope or chain.
- `isoform_cli retopology` and `export-asset` refuse options that do not fit together, such as `--weld` with `--merged`,
  and say why. Before, they were ignored without a word.
- The `retopologize_part` agent tool sizes objects by `tolerance` when only that is given. Before, the default budget
  always won.
- Nodes: `zero=standard` in a `@param` line makes the field show that word instead of 0.

## 0.7.0

Much easier to find your way, a library of ready-made mechanical parts, outdoor scenes with sky and water, gears and
clocks that run, and your own shapes and materials made inside the editor.

### Finding your way

- Easier to find your way. The toolbar has words on it and only what is needed all the time; the rest is in its Tools,
  Display and Export lists. The panel on the right is called Properties and has three pages: Shape, Modifiers and
  Material. Sky, water and the final picture's settings are listed under Surroundings in the Scene list. The Create
  panel is split into Shapes, 2D profiles and Lights. The Timeline stays closed until Animate opens it. Retopology,
  Drop to ground and the conversions to a sculpt or skeleton are in the Tools menu.
- Show me how (Help menu, or the button in the Properties panel while nothing is selected): a page of things you may
  want to do, such as cut a hole, make a material or position the camera. Pick one and a small card walks you through
  it in your own scene, with the control to use outlined. Newcomers can build a first model step by step.
- Find (Ctrl+F): type what you want to do; it runs any command, tool, shape, modifier or material and shows where it
  lives.
- The Scene list follows the selection: click an object in the view and its groups open and its row scrolls into sight.
- A new shape on Subtract goes right through the middle of the selected object, sized to fit, so one click makes a clean
  hole. The next one goes beside it. Before, it cut into whatever surface was in the middle of the view.
- A new light is placed near the model, in front and above, and aimed at it. Before, it hung half a metre above and left
  the sides of small models dark. It also no longer comes between a shape and its hole in the Scene list.
- The shapes and 2D profiles in the Create panel are shaded clay pictures of what they make, in place of symbols. Your
  own shapes get one too.
- New icons, made in Isoform itself. View > Appearance has them in four colourings: Porcelain, Melt, Clay and Pearl.
  Plain brings back the flat ones. Every shape and modifier now has an icon that shows what it does.
- About window with the version, credits and the details a bug report needs (Help > About Isoform).
- MatCap shading is on Shift+M: M switched both Measure and the MatCap.

### Parts library

- A new Parts panel shows the parts as pictures, with a search field, groups,
  favourites, recently used parts and a slider for the picture size. Click a part or drag it into the scene.
  The old Bolt and Hex Nut left the menus; scenes that use them still load.
- Ready-made metric parts: socket head, countersunk, button head, pan head and
  thumb screws, hex bolt, hex, lock and cap nuts, washer, threaded insert for plastic, standoff and dome
  rivet, from M2 to M12 with ISO and DIN sizes where a standard exists. Threads are real or
  plain, with a clearance for printing. They export as clean quad meshes.
- Matching holes: clearance, counterbore, countersunk, tapped, insert
  and slotted hole, sized after ISO 273 and DIN 974 so the screws of the
  same size fit. Adding one cuts the selected object.
- Turning parts: ball bearings (623 to 6202, open or shielded) and
  compression spring; the spur gear joins them and
  exports as clean quads.
- Controls: knurled knob, pointer knob, push button with flat, domed or mushroom
  cap for 12 to 22 mm holes, and toggle switch. A button's housing and cap can be
  shown as two objects, to colour or light the cap.
- Structure: mounting plate with a grid of plain or countersunk holes, L and U
  bracket, pipe clamp, hinge that opens from 0 to 180 degrees with a clearance for
  printing, and pull handle. Their holes fit the library's screws, and they export as
  clean quads, holes included.
- Beams: T-slot profile (20, 30 and 40 mm) and I-beam, at any
  length.
- Pipes: elbow from 10 to 180 degrees, tee or cross, and flange with a bolt
  circle. Panels: vent plate and access hatch with hinges and a latch. All of
  them export as clean quads.
- Switches and electrics: rocker switch, indicator lamp, round connector with pins
  or sockets, USB-C port, cable gland (M12 to M32), heat sink with fins or pins, and
  cooling fan (40 to 140 mm). Housing, lens, contacts and rotor can be shown as
  objects of their own, and all of them export as clean quads.
- Chain and Rope, straight or hanging. They export as clean quads.
- For dials, gauges and scales: Dial Marks, Dial Numbers (any words round a circle or part of one) and Clock Hand in
  seven styles, all as 2D shapes to extrude.
- Cuts and raised details for hard surface modeling, in the Parts panel's Panels group: Panel Recess (pockets, slots, notches and
  stepped cuts), Panel Seam (a groove along a panel's outline) and Raised Panel, with rounded or angled corners and a bevel.
- Outline Recess, Outline Seam and Raised Outline in the parts library: the same cuts and plate along an outline you draw
  with Edit points. Agents set it with `add-part --set "points=x,y,rounding;..."`.
  The cuts work on the selected object, as the matching holes do.
  Raised Outline exports as a planned mesh: quads only, few of them, with straight walls and a clean bevel.
- Patterns for surfaces: diamond and straight knurl, ribs, honeycomb, round holes,
  vent slots, tread plate, rivet rows, panel lines and weave. A click in the Parts panel
  puts one on the selected object as real relief, round a cylinder or flat on a
  plate; deeper than the plate, the holes go through. Only the side a pattern faces
  moves, so a plate keeps its width (Covers in the Properties panel changes that). They also work as a
  material's bump.
- Insert Hole in the parts library: the hole for a threaded insert, sized to match it.
- The parts can be searched by name, tag, group and size, and added from the
  command line (`parts`, `add-part`) and by agents (`find_parts`, `add_part`).
- The menus leave out shapes, materials and masks made for one example scene (car, road tunnel, watch, Steam Deck and toy
  plane), and Spring, which Compression Spring replaces. Scenes that use them open as before.

### Shapes, modifiers and materials

- The Creator: make your own shapes and materials inside the editor, with a form, a code field with suggestions and
  errors at their lines, and a picture you can turn. `isoform_cli validate` checks node files too, and the command line
  tool reads the `nodes` folder next to it.
- Rock from any shape: Broken Faces, Rock Layers, Rock Cracks and Weathered Pits are modifiers that only take material
  away and can be stacked; one size sets each of them, from pebbles to cliffs. The Rock Bands mask colours the layers.
  Limit to Area keeps the ones after it to a part of the shape, with a soft edge and in patches if wanted.
  Even sizes packs the pits of Weathered Pits like a honeycomb.
- Add wear, on the Material page of the Properties panel, makes any shape look used: worn edges and patches, scratches, dirt
  in hollows, streaks, dust, sand and snow, one by one or as a ready-made set. They are normal material layers with
  amount, size in mm, unevenness and seed. Also `isoform_cli wear` and the `add_wear` agent tool.
- Heaped, a new Blend for added objects: sand, snow or soil rises around the object in a soft slope with an uneven edge,
  with its height and width in mm. The object keeps its shape and both keep their material. In a heaped group every
  object gets a heap that suits its size, never higher than a quarter of how far it sticks out, and heaps that meet flow
  into each other.
- Growing Spiral, a modifier for 2D profiles: winds the profile into a coil that grows with each turn, for sea shells,
  snails, horns and fern tips. Turns, growth, climb, pointed start, wall thickness, a rounded lip,
  a flared opening and a curved one, whose sides reach further round than its outer edge.
  Line the inside, on the Material page of the Properties panel, gives a hollow coil another material inside, such as pearl
  (the mask Inside).
- Loop Array, a new modifier: repeats a part round a closed loop. One link makes a tank track, a chain or a watch
  bracelet, one long bent copy a belt or a strap. The loop runs round two wheels, straight or as an oval; it can leave a
  gap, get narrower and run in an animation.
- Extrude has a Bevel that cuts both rims at 45 degrees, as on machined parts.
- Stripes, a mask for irregular stripes that follow a shape's own surface: flames on a shell, tiger and zebra stripes,
  bands in agate or wood. Count, width, waviness, tapering ends, branching, breaking up and where they begin and end.
- Material layers have a new Space, Along the surface: any pattern then follows a coil, a ball or a limb.
- Mother of Pearl, a material whose soft colours change with the angle it is
  seen from, with the relief Nacre Waves. Own materials can read that angle from
  `surface_ray`.
- Sunburst, a relief for brushed metal.
- Every object has a Turn about its own axis, which can be animated.

### Outdoor scenes

- Sky and sun for outdoor scenes: sun direction and height, brightness, haze and clouds, under Surroundings in
  the Scene list. The sky lights the live view and path traced pictures, with sharp sun shadows and real glints on
  water and metal. Also `isoform_cli sky` and the `set_sky` agent tool. Off by default.
- The sky has other clouds for every cloud variation, heaped or stretched to long bands in any direction, a separate bank
  of clouds low over the horizon, and settings for how deep the blue is and whether it stays blue down to the horizon.
- Water for outdoor scenes: fills the scene up to a level, with waves, a colour
  that deepens with distance, bent light, foam round whatever it touches and wet
  surfaces near the waterline. The waves can be stretched into long flat swell,
  break in white lines along the shore, and deep water can have a colour of its
  own. Listed under Surroundings in the Scene list,
  `isoform_cli water` and the `set_water` agent tool. Off by default.
- Drop to ground: selected objects fall until they touch what lies below them, uneven ground included, with an optional
  sink depth. Scatter: spreads copies of the selected objects over another one, by number or density, with a size range,
  random turn, spacing and a seed, evenly or in loose patches. The copies stay ordinary objects. Also `isoform_cli drop` and `scatter`, and the
  `drop_to_ground` and `scatter_parts` agent tools.
- Scatter as one field: thousands of copies made by formula (the new Scatter Field modifier) that draw fast and stay
  small in a Shadertoy export. They lie on uneven ground as measured when the field is made. Both ways of scattering can
  keep the copies in a rectangle or circle with a soft edge, and vary the colour of each copy a little.

### Gears and clocks

- Gears that run: "Turned by" in the Properties panel ties a gear to another one, teeth in teeth, or anything to a wheel's
  axle. Distance, module, ratio and tooth position follow by themselves, also after a tooth count changes. Turn the first
  wheel by hand or in the timeline and the whole train turns, in films and in the Shadertoy export too. Also
  `isoform_cli drive` and the `connect_gears` agent tool.
- Clocks that show the time: the time of day can turn any object, once in 12 hours, an hour, a minute or any other time,
  evenly or in ticks, and gears driven by it follow. The Shadertoy export shows the viewer's own time, pictures and films
  a time you set. The example wristwatch does it. Also `isoform_cli drive --clock` and `--time-of-day`.
- Clocks that tick: set an Escape Anchor on an Escape Wheel and the whole gear train runs in ticks. The anchor swings a
  pendulum or a Balance Wheel, which winds a Hairspring. All four are new parts, also in `isoform_cli drive` (`--as
  escapement`, `--as swing`) and the `connect_gears` agent tool.
- Spur gears can have spokes, with settings for rim, hub and spoke width, and bevelled edges.
- Spur gears have a Backlash setting, and gears with fewer than 18 teeth are undercut, so they run in big gears.
- Spur gears can be as fine as in a watch: the module now goes down to 0.02 mm.

### Pictures and camera

- High quality pictures get clean with fewer passes. Dark metal gains most, such as a blue
  watch dial with fine brushed lines: its grain used to hide them. Finished pictures look the same as before.
- Cleaner path traced drafts: `isoform_cli render --path-trace 32 --denoise on` removes most of the grain and keeps edges,
  texture and reflections. "Remove grain" under Final picture in the Scene list stores it with the scene, and the
  `render_scene` agent tool can now path trace, with `path_trace` and `denoise`. Off by default.
- Path traced pictures let light glow through thin, rough see-through surfaces
  such as shell, paper, leaves or milk glass (new Thin Shell material). Clear
  glass with a roughness up to 0.35 looks as before.
- Light Panel, a soft box for path traced pictures, in the Create panel's new
  Lighting category.
- Camera guides (View > Display > Camera guides): golden ratio lines, golden spirals, thirds, and a 1 m ruler or a hand that shows
  how large things are. "Place selected object" moves the camera so the object sits on a golden ratio crossing and the
  horizon on a line; no object moves. "Use this view" stores the view as the camera of path traced pictures. Also
  `isoform_cli place-camera`, `render --guides` and `--size-reference` (drawn on a copy of the picture), and the
  `place_on_golden_ratio` agent tool.

### Shadertoy export

- Path traced Shadertoys: the export can follow light as the high quality pictures do, with soft boxes, lens blur and
  exposure. The picture gets cleaner while it runs. It makes two tabs, Buffer A and Image. In the Shadertoy window,
  `isoform_cli shadertoy --path-trace` and the `export_shadertoy` agent tool; not for scenes with water.
- Exported Shadertoys build much faster in the graphics driver: the scene stands in the shader's drawing loop only once.
  The picture stays the same.
- Exported Shadertoys with many similar parts, heaped ground or the Streaks mask build several times faster, with the same
  picture, and large scenes no longer exceed the number tables of NVIDIA drivers.
- Exported Shadertoys with outlines start much faster on Windows: the outlines' numbers are read in rows of four. The
  sand and rocks of the Australian beach need 74 instead of 263 seconds, and the picture is the same.
- Exported Shadertoys with many material layers start faster on Windows: one loop goes through a table of the layers,
  instead of each layer being written out. The Australian beach with sand, large rocks and water needs about 135 instead
  of 185 seconds.
- Exported Shadertoys of large scenes are shorter, so browsers accept them: a skeleton stores each ball once, and a very
  long shader leaves out comments and spacing. No detail of the scene is lost.
- Exported Shadertoys show objects far behind the camera target, such as rocks in the background. Before, they were cut off.
- The Shadertoy export starts from the scene's saved picture camera, when it has one.
- The Shadertoy export carries small pictures, such as decals. Before, a decal was lost but its layer still covered what
  lies below it.
- Texts in the Shadertoy export take far less code and are quicker to draw.
- Exported Shadertoys name the Isoform page on GitHub.

### Meshes and game assets

- Retopology and game asset exports now write one mesh per object, named
  like the scene object (an OBJ object, a glTF node), instead of one merged
  skin. Shapes blended into each other stay one mesh. One merged mesh is still a choice in the
  panel (`--merged`, `merged` for agents), and objects that share a material
  can be combined into one mesh for fewer draw calls (`--combine-materials`).
  Buttons and feet keep their exact rings at low budgets (eight segments
  instead of a crushed remesh), and every object gets a floor of quads. An
  object that cannot be meshed cleanly is named in the error. A thin panel with
  a window cut into it (a screen frame) keeps a clean ring of quads round the
  window instead of failing or breaking into slivers.
- Retopology can size each object by a tolerance instead of a triangle budget
  (budget 0 in the panel, or `--tolerance` without `--budget`): quads are
  added until the mesh stays within the tolerance of the true surface (default
  1 % of the object's size), so flat parts get few quads and detailed parts
  more. Sized this way, thin plates (windows, splitters, fins) are meshed as
  panes with a clean rim instead of collapsing; turned parts (wheels, pulleys,
  knobs, bottles) become rings of quads, with round holes drilled along their
  axis cut in as quads; parts under mirrors, radial symmetry and arrays are
  meshed once and copied, so every copy is identical; and quad corners settle
  onto hard edges. The default stays the 8,000 triangle budget shared by the
  objects, unchanged.
- Retopology with a triangle budget no longer leaves scraps floating beside a
  model. Thin parts the quads used to tear apart (a car's wing, mirrors and
  splitter, a display panel) are rebuilt as whole parts instead.
- Retopology with a triangle budget is faster on models with many hairline gaps or thin
  parts, such as the Game Boy. The meshes stay the same.

### Agents and command line

- Agents reach more of the surface tools. The CLI and the MCP server can now
  move, resize, swap and remove a decal (`edit_decal`), lay an image out in
  space with repeat, place the Surface Map gizmo by hand, do what the Fix
  surface tool's click and seam drag do at a point, and tell which surface
  part lies under a point. `export_asset` takes the retopology options.
- Agents can write colours as a colour picker shows them: `"#ff8800"` or
  `{"srgb": [255, 136, 0]}` in a scene file, `"#ff8800"` or `"srgb:255,136,0"`
  in the tools. Plain numbers stay linear, so existing scenes look the same.
  `validate_scene` lists every colour with its hex code.
- Tools that overwrite a scene file keep the last 10 versions in a
  `.isoform-history` folder next to it; `undo_scene` (CLI `undo`) puts one back.

### Examples

- A new example scene, `examples/australian_beach.isoform`: a shell on a beach with rocks, water and sky, made with
  the ordinary tools only.
- The example wristwatch is new: made of ordinary parts only, with a running gear train behind the dial and a steel
  bracelet.
- The earlier wristwatch with the leather strap stays as `examples/wristwatch_leather.isoform`.

### Fixes

- Heavy scenes no longer make Windows reset the graphics driver: live
  pictures, stored distances and exports split their work into short
  pieces, start with a small one and size the next by the time it took.
- High quality pictures are drawn in small tiles sized by how long they take,
  with short rests, so a long render no longer keeps the graphics card so busy
  that Windows may reset its driver.
- Shadows of thin walls no longer have holes in the live view when the shape is small beside the whole scene, such as a
  shell on a large sand plane, or seen from close up.
- Surface Noise no longer leaves a black ring where a smooth blend meets a noisy surface, and very rough noise keeps its
  sharp outline in path traced pictures. Its distances are closer to the real ones; the shape itself is unchanged.
- Exported Shadertoys with scattered pebbles no longer tint other objects, such as stones and seaweed, with the color of a
  nearby pebble.
- Pictures with a given frame box (`isoform_cli render --frame`) no longer show a black hole where the model reaches out
  of the box towards the camera.
- `isoform_cli render --path-trace` writes a picture under its final name only when tracing is finished. The quick live
  picture before it is called `..._live_preview.png` and is deleted at the end.
- Objects more than a meter from the origin are skipped where a ray does not come near them. Before, they slowed down every pixel.
- Shadertoy exports with much text, such as a speedometer dial, no longer stay blank on Intel graphics. Texts take far less
  room, and the export notes when they are still too long.
- Groups with many detailed parts export as a textured game asset again: the
  program that bakes the maps could grow past the graphics driver's size limit
  ("too many instructions"). Scenes with many separate objects reach the same
  limit much later when they are rendered.
- Auto Unwrap no longer mirrors or smears the texture on round parts that
  have no surface coordinates of their own, like the Steam Deck's sticks and
  D-pad: no triangle lies mirrored or on another one in the texture sheet any
  more, in any example. When a layout would still show mirrored or smeared,
  the export says so in the editor's status and log, and the command line
  prints a warning and exits with 1 instead of reporting success.
- Exporting a textured game asset with Separate pieces no longer fails with
  "the retopology has no faces".
- An export no longer waits forever, in rare cases, while making quads.
- Objects in OBJ files carry their plain scene name ("Hex bolt" instead of
  "2_Hex_bolt"). A repeated name gets a number.

## 0.6.2

### Features

- The Surface Map has a new mapping, Box (by surface). It picks the box side
  a surface faces, so on a long shape like the sports car the bonnet maps
  from the top and the doors from the sides, without stretched patterns.
  Surfaces inside the box keep their nearest side. The CLI and the MCP
  server call it `box_by_surface`. Scenes that use Box render as before.

### Fixes

- The first start on a new computer no longer looks like a hang. The window
  shows "Starting Isoform..." right away, and while the shaders are prepared
  for the graphics card the viewport says so, with the step it is on.
- On Windows, closing the editor soon after a first start no longer takes
  half a minute.
- Opening the crochet bear or the decal car no longer builds a scene shader
  that fails and has to be built again, so the first picture comes sooner.
- Drag creation of a box settles while it waits for the height click, so the
  viewport finishes sharpening its picture. Moving the mouse out of the
  viewport no longer gives the box an invalid size.
- Two Skeleton balls at the same spot no longer split a limb into a separate
  part.
- Auto Unwrap no longer leaves a chart mirrored when one of its corners only
  touches triangles without area.
- A Fix surface click that changes nothing no longer adds an empty entry to
  the Surface Map.

### Build

- The macOS build runs every night when main has changed, on release tags
  and on manual runs. A real macOS failure now shows up and stops a release.

### Documentation

- The README shows the decal car next to the material layers text.
- A local check plays each interactive editor tool once
  (`tools/check_editor_tools.py`).

## 0.6.1

### Fixes

- Texture export and Auto Unwrap no longer crash, hang or write stale files
  in the recent unwrap, decal and surface work, and they check their input
  first.

### Speed

- Measuring object boxes is faster: the boxes are measured side by side.
- Textured asset export needs much less memory and encodes its maps in
  parallel.
- Compiled shader programs are kept on disk in the user's cache folder and
  survive updates, so the editor starts faster after an install.
- Retopology is about 4x faster: the quad remesher runs its solvers on
  several threads.

### Changes

- The Steam Deck is one entry in the Create menu and is made in one step.

### Documentation

- The README is shorter.
- The MCP server's README lists every tool again (`repeat_along_curve`,
  `export_asset`, `export_mesh` and `list_plugins` were missing), and
  `isoform_cli --help` mentions `revolve-obj` and `--gl 41`.

## 0.6.0

### Features

- Auto Unwrap, the 3ds Max Unwrap UVW / pelt flow in one button: the
  Retopology panel's Auto Unwrap cuts one texture chart per part (Skeleton
  limbs, body, head, each shape), puts the seams where they are least seen
  (back, underside, hidden places; seams set with a Surface Map stay), relaxes
  the charts and packs them with one texel density with our own packer. A UV
  layout view shows the charts coloured by stretch, and the textured export
  bakes into that layout. `isoform_cli export-asset --auto-unwrap` (with
  `--padding`, `--mirror-uvs`, `--uv-layout`) and the MCP tool `export_asset`
  do the same and print the fill and each chart's stretch.
- Decals: the image texture of a material layer has a new projection,
  Surface (decal), that places the picture on the surface like a sticker,
  by the shape's surface coordinates, on every part or on one (one side of a
  Box map, one Skeleton limb). `isoform_cli decal` and the MCP tool
  `add_decal` put one on a part.
- New example `examples/decal_car.isoform`: the sports car in a made-up rally
  livery (number roundels on both doors, a name on the roof) on a Box
  Surface Map.
- Planar and Box Surface Maps now run round the same way as the round
  shapes, so patterns and decals read the same way on every kind of map.
- New Surface Map modifier, like 3ds Max's UVW Map: From shape, Planar, Box,
  Cylinder, Sphere, Along curve and Along skeleton limb, with tile, offset and
  rotation, and a gizmo the Move, Rotate and Scale tools drag while the
  pattern follows. Shapes written as code, such as the sports car, get
  coordinates this way. `isoform_cli surface-map` and the MCP tool
  `set_surface_map` set it up.
- New Fix surface tool: click a part to start its rows there, drag across it
  to set their direction, drag a seam line to move the seam out of sight,
  with the checker following live. The fixes are kept per part on the
  Surface Map; `isoform_cli surface-map --fix-part` and the MCP tools
  `set_surface_map` and `get_surface_map` read and set them.
- New Surface checker shading (toolbar shading list, View > Surface checker):
  a checker laid out the way row patterns follow each shape, red where it is
  stretched, blue where squeezed, seams as thin yellow lines and a green dot
  where a part's rows start. Only the viewport changes; `isoform_cli render
  --checker` and the MCP `render_scene` tool draw it too.
- Material layers have a Bump section, empty by default. Pick a pattern and
  its relief catches the light and darkens in its low parts, like the bump
  map slot of a 3ds Max material, while the shape stays as it is. It shows in
  the viewport, the path tracer and Shadertoy exports.
- Patterns are a new kind of library node (`library/patterns`), shared by the
  bump and the new modifier. The first one is Noise, a soft even bumpiness.
- New Pattern Displacement modifier (Surface): moves the surface itself by a
  pattern, like the Displacement slot of a 3ds Max material. The relief shows
  on the outline, casts real shadows and ends up in mesh exports.
- Scenes without a bump or Pattern Displacement render exactly as before.
- New Crochet material and Crochet pattern: matte yarn with rows of V
  stitches in rings, as a crocheted toy is made. Picking the material fills
  the bump with the stitches; add Pattern Displacement with the same pattern
  for stitches that stand out on the outline.
- The bear example (`examples/skeleton_bear.isoform`) is a new crocheted
  teddy bear, built after a photo: one Skeleton shape for body, head, arms
  and legs, plus a muzzle, Cup ears, nose and eyes, all in Crochet with Pattern
  Displacement. It is still posable ball by ball.
- New Cup shape (More Shapes): a bowl cut from a hollow ball with a rolled
  rim, for crocheted ears, caps and shells. Row patterns run round it without
  stretching.

## 0.5.0

### Features

- High quality pictures and films: `isoform_cli render --path-trace 256`
  follows light from surface to surface, so glowing materials light their
  surroundings, paint and glass reflect the scene and shadows are soft. More
  passes remove more grain. `--exposure`, `--vignette`, `--haze` and
  `--camera` set up the picture; a scene can key its camera over time with
  cuts between shots, motion blur and lens flares, and `--film` renders it.
  The editor keeps these settings but does not edit them yet, and its
  viewport still draws the quick shading.
- New example `examples/autobahn_tunnel.isoform`: a sports car driving
  through a motorway tunnel with four camera shots, made for pictures and
  films. The car and the tunnel are one custom shape each, written as code.
  `examples/autobahn_tunnel_breakdown.isoform` is the same scene to take
  apart: 98 named objects and groups built from ordinary shapes (the body and
  windows stay custom shapes), with a short, cut-open piece of tunnel that
  the editor shows around the car.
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
- Retopology can weld the separate pieces where they run into each other (Weld
  where they touch in the panel, `--weld` on the command line, `weld_pieces`
  for agents): one closed mesh with a narrow strip of quads along each seam,
  so buttons and feet join the case without losing their own clean quads.
- Separate pieces closes the flat tops of buttons and feet with a quad grid
  instead of long strips across them.
- View > Appearance: a Light theme next to the dark one, or Follow system to
  match Windows, Linux or the browser's preference, plus the interface size
  (85 % to 200 %) and the accent colour. The choice is remembered, also in the
  browser page. The viewport's backdrop and grid follow the theme; renders and
  exports (STL, glTF, OBJ, Shadertoy) look the same whatever the theme.
- The render cost heat map is in the editor: pick Render cost in the toolbar's
  shading list or View > Render cost heat map. Every pixel is coloured by the
  work it takes, blue cheap to red expensive, and a box in the corner lists
  the parts that take the most of the graphics card's time. Agents get it
  through the MCP server (`render_scene` with `cost`, `set_editor_shading`).
- Surface Noise has a Roughness setting and up to eight octaves, for dense,
  rocky surfaces with fine grain on top of larger lumps. Scenes saved before
  keep their look (roughness 0.5). The noise example is now one rock with
  this kind of detail.
- More can be animated on the Timeline: a light's intensity, range, size
  and spot cone, and a material layer's amount and mask values. They play in
  the editor, in `isoform_cli render --time` and in the Shadertoy export, and
  agents key them with `isoform_cli key` or the MCP `set_keys` tool.
  `examples/stage_light.isoform` opens a spot light while rust creeps up a
  ball.
- The browser page keeps the open scene in the browser's storage a moment
  after every change and when the tab is closed. A reload or a later visit
  opens it again and says so; "Start over" forgets it.

### Fixes

- In the browser page, "Load image..." for an image texture and "Browse..."
  for reference images now load the picked picture. Before, only picked
  scenes arrived.
- In the browser page, Save on a scene that was opened from a file or an
  example now downloads it. Before, it was written into the page and never
  reached you. File > Open Recent is hidden in the browser, whose files are
  gone after a reload.
- The Help menu links to the online manual and to the browser version, and
  shows the version number.
- Opening a scene with lights frames the model, not the lights: the Game Boy,
  Steam Deck and toy plane examples open with the model filling the view
  instead of small and off to one side. Zoom extents still shows the lights,
  and "Bring back" frames the model.
- Edit > Select All (Ctrl+A) selects every visible top-level object, so the
  whole model can be moved, rotated or scaled at once without Ctrl+clicking
  each part.
- Large interface sizes no longer cut off buttons. When View > Appearance
  makes the interface bigger or smaller, the panels around the viewport grow
  or shrink with it (the viewport keeps a usable share). Add, Subtract and
  Intersect and the Place buttons wrap onto a second line in a narrow panel,
  and the timeline's controls wrap too, with the timeline growing to show
  every row. Length and Loop sit next to the time bar when there is room.
- Edit > Invert selection (Ctrl+I) selects the visible objects that were
  not selected. With parts of one group selected it swaps them for the other
  parts of that group; otherwise it works on the top-level objects.
- Panning works without a middle mouse button, for laptop touchpads: drag the
  round handle under the view cube, hold Shift and drag with the left button,
  swipe sideways with two fingers, or hold Shift and scroll.

### Fixes

- When a new viewport shader is not in the graphics driver's cache yet (the
  first start after a driver update, or a new kind of part), NVIDIA stops the
  editor for one to five seconds while it finishes the shader. The view now
  says "Finishing the shader..." for that wait instead of a compile timer that
  simply stops, and Windows no longer fades the window to "Not Responding"
  meanwhile.
- Menu items, panel headings and buttons use sentence case throughout, for
  example "Zoom extents" and "Standard primitives" instead of "Zoom Extents"
  and "Standard Primitives". Mixed spellings had crept in.
- The toolbar's view buttons are all icons now, in the same order as the View
  menu (Perspective, Top, Bottom, Front, Left); the name shows in the tooltip.
  Before, Perspective was an icon and the other four were words in a
  different order.
- Add, Subtract and Intersect look the same everywhere: the Create panel,
  the Modify panel and the Scene list all show the coloured badge with the
  plus, minus or arch sign. The base of a group shows an anchor in the Scene
  list instead of an empty square that looked like an unticked checkbox.
- On Linux the editor keeps its settings, window layout and own nodes next to
  the program, as on Windows, instead of in whichever folder it was started
  from. Settings saved in another folder before are not picked up.
- At a large interface size the toolbar wraps whole groups of buttons onto a
  second row instead of cutting off the ones on the right (at 150 % on a
  1600 pixel wide window everything after the shading picker was missing).
- The browser page shows the example after about 3 seconds instead of 12 or
  more. A quick draft of the scene is drawn while the full viewport shader is
  still being compiled, which takes about 10 seconds in Chrome on Windows
  once a scene has groups inside groups.
- The same thing has the same name everywhere: the Modify panel's list reads
  "Add modifier" (like "Add layer"), the STL and Shadertoy windows are titled
  like their Export menu items, View > MatCap shading matches the shading
  picker, and the Tools menu says "Create by dragging" and "Move onto
  surface" so neither is mistaken for the Create panel's Place choice.
- The browser page no longer goes blank when you move a part so that it
  touches another (for example a tube into the example's box, or the ball
  upward). Measuring the moved part made Chrome drop the page's graphics. If
  the browser drops them anyway, the page now says so, keeps the scene and
  brings it back after a reload.
- The bottom area opens on the Timeline instead of Plugins. Panels that
  plugins add sit next to the Plugins panel instead of beside Modify, and the
  example plugin's panel is called Object count so it is not mistaken for the
  Scene list. The Plugins list no longer repeats "on" next to its checkbox.
  The panel layout is reset once to the new default.
- Retopology works on big selections at the default settings. Instead of
  stopping with "Grid exceeds 8 million samples", it uses the finest cells
  that fit and says so: the whole Game Boy at 0.50 mm gets 0.51 mm cells.
  The quad overlay also shows on the model right away when a result arrives,
  instead of one frame later.
- The shader progress box shows its status and its note on separate lines,
  and only mentions "the last version" when a model is actually shown.
- Prepare print plates has its own icon (stacked boxes) instead of the
  printer that STL for 3D printing uses.
- The browser page waits for its service worker before it reloads itself on
  the first visit. Over a slow connection it could come back too early and
  never start.
- Dialogs open in the middle of the window the first time, with an icon in
  the title. Prepare print plates is laid out like the other dialogs:
  sections, labels on the left, lengths in the display unit, and the plate
  presets on a labelled row. Keyboard Shortcuts lists the action first and
  the keys after it, as the menus do.
- Big scenes build faster: the scene code is no longer repeated for the first
  part of every group. In the browser the viewport shades only the first
  surface a ray meets, so its graphics program no longer crashes the browser's
  GPU process, and the scene now shows in the viewport instead of a black area.
- The Timeline's hint no longer runs past the panel edge: when it does not
  fit it ends in "..." and shows in full when the mouse rests on it.
- The viewport's view menu (the [ Perspective ] label) uses the same words,
  icons and shortcuts as the View menu: "Grid" instead of "Show Grid", and
  Zoom Extents shows its Z shortcut.
- The Modify panel's hint for a shape without material wraps instead of
  running past the panel edge, and the Print checks box lines up its two
  values and drops a note meant for developers.
- Every item in the main menu has an icon, including the shape types, units,
  tools and module items, and an action shows the same icon in the menu, the
  toolbar and the Create panel.

### Speed

- A scene opened again shows much sooner. The editor remembers the box it
  measured for every object (in `measured_boxes.txt` next to the settings), so
  reopening the toy plane no longer builds and runs a measuring program for
  each of its 138 parts first: the model shows after about 1 s instead of
  5 s (Game Boy: 1 s instead of 3 s), and after 12 s instead of 26 s on the
  first start after a graphics driver update.
- Deleting a part no longer makes the viewport build a new shader when it was
  the last part of its kind. The editor keeps that kind's code until another
  scene is opened, so the picture updates at once instead of after several
  seconds (on the toy plane 19 of the 23 such deletions are now instant; the
  rest change the parts next to them or remove image layers).

### Removed

- The Quad Flow retopology method is gone. Quad Remesh, the default, gives
  cleaner and more even quads, and its separate and welded pieces cover what
  Quad Flow was used for. The command line now answers `--method quadflow`
  with a note to use `--method quads`. Fast, Shape Aware and Adaptive stay.
- The experimental option to measure object boxes in separate helper
  processes (`ISOFORM_MEASURE_PROCESSES`) is gone. It was off by default and
  made adding an object slower rather than faster (#137). Boxes are measured
  in the editor as before, and remembered between runs.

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
