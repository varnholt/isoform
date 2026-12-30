// @node array_loop
// @name Loop Array
// @category Repeat
// @icon circular_array
// @param count float count 40 min=1 max=2000 label="Copies"
// @param radius1 float length 15 min=0.01 label="Radius left"
// @param radius2 float length 15 min=0.01 label="Radius right"
// @param axle_distance float length 50 min=0 label="Distance"
// @param roundness float scalar 0 min=0 max=1 label="Roundness"
// @param gap float length 0 min=0 label="Gap"
// @param travel float length 0 label="Travel"
// @param narrowing float scalar 0 min=0 max=0.9 label="Narrowing"
// @param bend bool scalar 0 label="Bend copies"
// Repeats the shape round a closed loop: tank tracks, chains, conveyor and drive belts, bracelets, straps. The loop stands
// in the XZ plane, round two wheels a distance apart, with the ends of the array at its top. The shape's X runs along the
// loop, its Z points outwards, and it sits on the loop with z = 0.
//   Roundness: 0 runs straight from wheel to wheel, 1 makes one round ring, in between an oval.
//   Gap: how much of the loop stays empty at the ends, for a watch case or a buckle.
//   Travel: moves everything along the loop, so an animated belt runs.
//   Narrowing: how much narrower (Y) the copies get towards the far side.
//   Bend copies: the copies follow the curve instead of staying stiff. One long copy then makes a belt or a strap.

// The upper half of the loop: an arc round each wheel and a run between them, which is part of a large circle or straight.
// ends: the radii left and right; run: middle of the large circle, its radius (0: straight), half the distance;
// normals: the outward directions where the run meets the left arc (xy) and the right arc (zw).
void array_loop_shape(float radius1, float radius2, float axleDistance, float roundness, out vec4 run, out vec4 normals)
{
   float span = max(axleDistance, abs(radius1 - radius2) + 1e-3 * (radius1 + radius2));
   run = vec4(0.0, 0.0, 0.0, 0.5 * span);
   if (roundness < 0.01)
   {
      float lean = (radius1 - radius2) / span;
      normals = vec2(lean, sqrt(1.0 - lean * lean)).xyxy;
      return;
   }
   float large = 0.5 * (span + radius1 + radius2) / min(roundness, 0.999);
   vec2 reach = vec2(large - radius1, large - radius2);
   run.x = (reach.x * reach.x - reach.y * reach.y) / (2.0 * span);
   run.y = -sqrt(max(reach.x * reach.x - (run.x + run.w) * (run.x + run.w), 0.0));
   run.z = large;
   normals = vec4((vec2(-run.w, 0.0) - run.xy) / reach.x, (vec2(run.w, 0.0) - run.xy) / reach.y);
}

// the lengths of the left arc, the run and the right arc
vec3 array_loop_lengths(vec4 run, vec4 normals, float radius1, float radius2)
{
   float middle = (run.z > 0.0)
      ? run.z * (atan(normals.z, normals.w) - atan(normals.x, normals.y))
      : length(vec2(2.0 * run.w, 0.0) + normals.zw * (radius2 - radius1));
   return vec3(radius1 * atan(normals.y, -normals.x), middle, radius2 * atan(normals.w, normals.z));
}

// how far the nearest place on the upper half lies from the loop's left end, and the height above it
vec2 array_loop_nearest(vec2 q, vec4 run, vec4 normals, vec3 lengths, float radius1, float radius2)
{
   vec2 left = q + vec2(run.w, 0.0);
   vec2 right = q - vec2(run.w, 0.0);
   if (left.x * normals.y < left.y * normals.x)
   {
      return vec2(radius1 * atan(left.y, -left.x), length(left) - radius1);
   }
   if (right.x * normals.w > right.y * normals.z)
   {
      return vec2(lengths.x + lengths.y + lengths.z - radius2 * atan(right.y, right.x), length(right) - radius2);
   }
   if (run.z > 0.0)
   {
      vec2 outward = q - run.xy;
      return vec2(lengths.x + run.z * (atan(outward.x, outward.y) - atan(normals.x, normals.y)), length(outward) - run.z);
   }
   return vec2(lengths.x + dot(left, vec2(normals.y, -normals.x)), dot(left, normals.xy) - radius1);
}

// the place s from the left end along the upper half (xy) and the outward direction there (zw)
vec4 array_loop_place(float s, vec4 run, vec4 normals, vec3 lengths, float radius1, float radius2)
{
   if (s < lengths.x)
   {
      float a = s / radius1;
      vec2 n = vec2(-cos(a), sin(a));
      return vec4(vec2(-run.w, 0.0) + radius1 * n, n);
   }
   float past = s - lengths.x - lengths.y;
   if (past > 0.0)
   {
      float a = (lengths.z - past) / radius2;
      vec2 n = vec2(cos(a), sin(a));
      return vec4(vec2(run.w, 0.0) + radius2 * n, n);
   }
   if (run.z > 0.0)
   {
      float a = (s - lengths.x) / run.z + atan(normals.x, normals.y);
      vec2 n = vec2(sin(a), cos(a));
      return vec4(run.xy + run.z * n, n);
   }
   vec2 from = vec2(-run.w, 0.0) + radius1 * normals.xy;
   return vec4(from + (s - lengths.x) * vec2(normals.y, -normals.x), normals.xy);
}

vec3 warp(vec3 p)
{
   vec4 run;
   vec4 normals;
   array_loop_shape(radius1, radius2, axle_distance, roundness, run, normals);
   vec3 lengths = array_loop_lengths(run, normals, radius1, radius2);
   float half_loop = lengths.x + lengths.y + lengths.z;
   vec2 nearest = array_loop_nearest(vec2(p.x, abs(p.z)), run, normals, lengths, radius1, radius2);

   // round the loop from the middle of its upper side: along the top to the right, back to the left along the bottom
   float top = 0.5 * half_loop;
   float around = (p.z >= 0.0) ? (nearest.x - top) : (2.0 * half_loop - nearest.x - top);
   around = mod(around - travel, 2.0 * half_loop);
   float used = max(2.0 * half_loop - gap, 1e-3);
   float pitch = used / max(floor(count + 0.5), 1.0);
   float middle = 0.5 * gap + pitch * (clamp(floor((around - 0.5 * gap) / pitch), 0.0, floor(count + 0.5) - 1.0) + 0.5);
   // the copies stay as wide as at the ends for the first tenth and then get narrower
   float far = 1.0 - abs(middle / half_loop - 1.0);
   float width = 1.0 - narrowing * smoothstep(0.1, 1.0, (bend != 0) ? (1.0 - abs(around / half_loop - 1.0)) : far);

   if (bend != 0)
   {
      return vec3(around - middle, p.y / width, nearest.y);
   }
   // stiff copies: the frame of the copy's own place on the loop
   float s = mod(middle + travel + top, 2.0 * half_loop);
   bool below = s > half_loop;
   vec4 place = array_loop_place(below ? (2.0 * half_loop - s) : s, run, normals, lengths, radius1, radius2);
   place.yw *= below ? -1.0 : 1.0;
   vec2 away = p.xz - place.xy;
   return vec3(dot(away, vec2(place.w, -place.z)), p.y / width, dot(away, place.zw));
}

float adjust(float d, vec3 p)
{
   float safe = d * (1.0 - narrowing);
   if (bend != 0)
   {
      // inside the curve the copies are squeezed: by the radius of the tightest bend over what is left of it there
      vec4 run;
      vec4 normals;
      array_loop_shape(radius1, radius2, axle_distance, roundness, run, normals);
      vec3 lengths = array_loop_lengths(run, normals, radius1, radius2);
      float height = array_loop_nearest(vec2(p.x, abs(p.z)), run, normals, lengths, radius1, radius2).y;
      float tightest = min(radius1, radius2);
      safe *= clamp((tightest + height) / tightest, 0.1, 1.0);
   }
   return safe;
}
