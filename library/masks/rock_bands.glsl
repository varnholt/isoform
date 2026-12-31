// @node rock_bands
// @name Rock Bands
// @category Masks
// @order 60
// @param thickness float length 9 min=0.05 label="Thickness"
// @param coverage float scalar 0.45 min=0 max=1
// @param softness float scalar 0.35 min=0 max=1
// @param unevenness float scalar 0.5 min=0 max=1 label="Unevenness"
// @param tilt float angle 8 min=-90 max=90 label="Tilt"
// @param direction float angle 30 min=-180 max=180 label="Tilt direction"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Some of the layers a Rock Layers modifier with the same values cuts, each with finer bands of its own.
float mask(SurfaceInfo info)
{
   float height = rockLayerHeight(info.local, thickness, rockLayerAxis(tilt, direction), unevenness, seed);
   float layer = rockHash(vec3(rockCells(vec3(height), rock_layer_spread, seed).x, 9.0, 2.0), seed).x;
   vec3 along = info.local / thickness;
   float fine = rockNoises(vec3(4.0 * height, 0.15 * along.xy), seed + 31.0).x + 0.5 * rockNoises(vec3(11.0 * height, 0.3 * along.xy), seed + 32.0).x;
   float edge = 0.02 + 0.5 * softness;
   return smoothstep(-edge, edge, coverage - layer + 0.3 * softness * fine);
}
