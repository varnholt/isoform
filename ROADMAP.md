# Roadmap

## Stage 1 - modeling core (done)

- Scene tree with ordered booleans (add, subtract, intersect) and blend styles (sharp, smooth, chamfer)
- Non-destructive modifier stack on shapes and groups
- Primitive, modifier and blend library as GLSL files, user nodes from a folder
- Raymarched viewport, 3ds Max navigation, gizmos, cursor-key nudging, undo
- Shadertoy export, STL export in millimetres (marching tetrahedra, watertight check)

## Stage 2 - library and modeling tools (mostly done)

Done: 2D profiles with extrude, revolve and helix sweep; drawn outlines with editable points,
smooth points and rounded corners; profile plane choice and centred extrude; gear, metric bolt, nut, spring, tube,
enclosure; slice and radial symmetry; drag creation with live dimensions; measure tool; per-object
bounds (faster rendering, correct sizes); editor extension point for modules and plugins.
Still open from the list below: tangent handles on outline points, text, the remaining
modifiers and blends, snapping to face normals, print checks.

- 2D profiles (circle, rectangle, polygon, spline) with extrude, revolve (lathe) and sweep along a path
- Compound shapes: gear, thread, bolt, nut, pipe, spring, text
- More modifiers: slice/clip, lattice-free field deform with box or sphere falloff, radial symmetry,
  polar/linear repeat with per-copy variation, displace by noise
- Click-and-drag creation on the ground plane or on a surface, snapping to faces
- Measure tool, dimensions in the viewport, print checks (wall thickness, overhangs)
- Bounding volumes per object so large scenes stay fast

## Stage 3 - asset creation (not started; editor extension point is ready)

- Mesh pipeline: high-detail mesh, [quad-dominant retopology](docs/retopology.md), automatic UV unwrap
- Dual contouring (sharp edges for hard-surface parts)
- Bake maps: color, normal, roughness/metallic, ambient occlusion, curvature
- Procedural materials with edge wear and cavity grime from the distance field
- Texture painting with layers, masks and stencils
- Export glTF, FBX, OBJ with textures

## Stage 4 - voxels and plugins (contracts in place: core/voxelvolume.h, gpu/volumetextures.h)

- Voxel nodes: bake any subtree into a sampled grid (the volume sampler already produces it) and use it
  as a node in the tree; sculpt brushes work on voxel nodes only. Voxel nodes cannot go to Shadertoy.
- Compiled plugins (DLL) for exporters, tools and panels, next to the GLSL node plugins
