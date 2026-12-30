// @node planks
// @name Planks
// @category Materials
// @order 41
// @param light vec3 color 0.4 0.24 0.12 min=0 max=1 label="Light colour"
// @param dark vec3 color 0.15 0.08 0.035 min=0 max=1 label="Dark colour"
// @param ring_spacing float length 2.2 min=0.05 label="Ring spacing"
// @param variation float scalar 0.5 min=0 max=1 label="Board to board"
// @param roughness float scalar 0.7 min=0 max=1

// Wood for shapes made of several boards that run along z, such as Boards and Staves: every board is cut from another
// place in the tree and has its own tone.
Look material(SurfaceInfo info)
{
   vec3 q = info.local;
   float board = surface_part;
   vec3 pick = vec3(surfaceHash(vec3(board, 1.7, 4.1)), surfaceHash(vec3(board, 8.3, 2.9)), surfaceHash(vec3(board, 5.9, 7.7)));
   // the middle of the tree lies beside the board and leans a little, so the rings run out in long arches
   float turn = 6.2831853 * pick.x;
   vec2 pith = ring_spacing * (4.0 + 9.0 * pick.y) * vec2(cos(turn), sin(turn));
   vec2 lean = 0.09 * vec2(pick.z - 0.5, pick.x - 0.5);
   vec3 slow = vec3(q.x, q.y, 0.18 * q.z) / ring_spacing + 31.0 * pick;
   float wobble = 1.6 * (fbm(0.22 * slow) - 0.5) + 0.25 * (noise(slow) - 0.5);
   float ring = fract(length(q.xy - pith - lean * q.z) / ring_spacing + wobble);
   float grain = smoothstep(0.0, 0.75, ring) * (1.0 - smoothstep(0.86, 1.0, ring));
   float fibres = noise(vec3(q.x, q.y, 0.05 * q.z) * (9.0 / ring_spacing) + 17.0 * pick);
   float worn = fbm(vec3(q.x, q.y, 0.3 * q.z) * (0.12 / ring_spacing) + 5.0 * pick);
   vec3 c = mix(light, dark, clamp(0.7 * grain + 0.35 * (fibres - 0.5) + 0.5 * (worn - 0.5), 0.0, 1.0));
   c *= 1.0 + variation * (pick.y - 0.5);
   return Look(c, clamp(roughness + 0.15 * (fibres - 0.5), 0.0, 1.0), 0.0, vec3(0.0), 0.0);
}
