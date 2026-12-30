// @node limit_area
// @name Limit to Area
// @category Rock
// @icon limit_area
// @param position vec3 length 0 0 0 label="Middle of the area"
// @param size vec3 length 60 60 60 min=0.1 label="Size of the area"
// @param edge float length 10 min=0.05 label="Soft edge"
// @param roundness float scalar 1 min=0 max=1 label="Roundness"
// @param outside bool scalar 0 label="Outside instead"
// @param coverage float scalar 1 min=0 max=1 label="Covered by patches"
// @param patch_size float length 20 min=0.1 label="Patch size"
// @param rows float scalar 0 min=0 max=1 label="Patches in rows"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Keeps the rock modifiers after it (Broken Faces, Rock Layers, Rock Cracks, Weathered Pits) to one part of the shape:
// a box, rounded up to a ball or capsule, whose effect fades out over the soft edge. It counts until the next Limit to
// Area; two in a row work where both do. Below 1, covered by patches also leaves places inside the area whole; in rows
// makes those patches wide and low. An edge much narrower than a cut is deep makes the picture slower to draw.

// how much of the cuts to keep at p, 0..1; steepness grows by the most that can change per mm
float cutShare(vec3 p, inout float steepness)
{
   vec3 half_size = 0.5 * size;
   float radius = roundness * min(half_size.x, min(half_size.y, half_size.z));
   vec3 q = abs(p - position) - half_size + radius;
   float away = length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - radius;
   float share = smoothstep(-0.5, 0.5, -away / edge);
   share = (outside != 0) ? 1.0 - share : share;
   steepness += (abs(away) < 0.5 * edge) ? 1.5 / edge : 0.0;
   if ((coverage < 1.0) && (share > 0.0))
   {
      const float softness = 0.3;
      float flatter = 1.0 + 3.0 * rows;
      vec3 noises = rockNoises(p * vec3(1.0, 1.0, flatter) / patch_size, seed + 21.0);
      float level = 0.5 + 0.7 * (0.7 * noises.x + 0.3 * noises.y);
      float patches = smoothstep(-0.5, 0.5, (coverage * (1.0 + softness) - 0.5 * softness - level) / softness);
      share *= patches;
      steepness += ((patches > 0.0) && (patches < 1.0)) ? 1.5 * 0.7 * rock_noise_slope * flatter / (softness * patch_size) : 0.0;
   }
   return share;
}
