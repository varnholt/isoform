Four new example scenes that show what Isoform's path tracer can do, and the features they needed.

![Nautilus](https://github.com/varnholt/isoform/raw/example/nautilus/docs/images/showcase_nautilus.jpg)

![Watch movement](https://github.com/varnholt/isoform/raw/example/nautilus/docs/images/showcase_watch_movement.jpg)

![Succulent](https://github.com/varnholt/isoform/raw/example/nautilus/docs/images/showcase_succulent.jpg)

![Wristwatch](https://github.com/varnholt/isoform/raw/example/nautilus/docs/images/showcase_wristwatch.jpg)

## Scenes

- **Nautilus**: a halved shell that glows from behind, and a whole striped one. The spiral, chamber count and living chamber were measured on a photo of a real halved shell.
- **Watch movement**: about 60 parts. It is a made-up movement, not a copy of a real one.
- **Succulent**: a rosette with its leaves placed by the golden angle.
- **Wristwatch**: a steel case, blue dial, hands and leather strap, all from new library parts.

Each scene brings its own camera, lights and exposure.

## New in the app

- Light glows through thin, rough see-through surfaces (shell, paper, leaves, milk glass) in path traced pictures.
- Materials can change with the angle they are seen from. Mother of Pearl uses it.
- Light Panel: a soft box that path traced pictures aim for directly, so soft light has little grain.
- Extrude has a Bevel.
- Path traced pictures are drawn in small tiles sized by the time they take, with short rests. Before, a long render could keep the graphics card busy long enough for Windows to reset its driver, which happened while making these pictures.
- Watch parts, the Nautilus Shell and Succulent shapes, and the Geneva Stripes, Sunburst, Perlage and Nacre Waves reliefs.

## Good to know

- The glow only shows in path traced pictures. In the live view the shells and leaves look solid.
- The live view and Shadertoy have no soft light from Light Panels; it only appears in path traced pictures.
- Retopology does not build bevelled extrusions from their outline; they are meshed from the sampled surface instead.

## Known problem, not from this PR

- The texture layout check fails for `autobahn_tunnel`, because the tunnel never ends and cannot be exported. It fails the same way on main.

## Checked

- All 18 existing examples look pixel for pixel the same as on main in the live view. Their exported Shadertoy code gains a few helper lines.
- A glass demo picture path traced with the old strips and with the new tiles is identical in every pixel.
- Unit tests, the shader check, the command line tests and the texture layout check for the four new scenes pass.
