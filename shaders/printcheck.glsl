// Print checks in the viewport: colours the surfaces a 3D printer would struggle with. Comes after shading.glsl.
// Red: an overhang, a surface facing down more steeply than the limit (measured from the vertical) that does not rest
// on the build plate. Blue: a thin wall, where a ray going straight into the model leaves it again within the minimum
// wall thickness. src/core/printcheck.cpp applies the same rules to the exported mesh (isoform_cli print-check).

uniform int u_print_check;          // 1: colour overhangs and thin walls
uniform float u_print_min_wall;     // millimetres
uniform float u_print_overhang;     // degrees from the vertical; a wall is 0, a ceiling 90
uniform float u_print_plate_z;      // the build plate's height: the model's lowest point
uniform float u_print_plate_margin; // millimetres above the plate that still count as resting on it

const vec3 PRINT_OVERHANG_COLOR = vec3(1.0, 0.18, 0.08);
const vec3 PRINT_THIN_COLOR = vec3(0.15, 0.45, 1.0);
const float PRINT_TINT = 0.65;
const int PRINT_ENTER_STEPS = 8;   // from the hit point, which lies just outside, to just inside
const int PRINT_WALL_STEPS = 32;
const float PRINT_GRAZE = 0.05;  // shorter wall measurements, as a share of the minimum, count as grazing an edge

// how far a ray from the surface point p straight into the model (against its normal n) runs before it leaves the
// model again; limit when it is still inside after limit millimetres
float printWallThickness(vec3 p, vec3 n, float limit)
{
   float min_step = limit / float(PRINT_WALL_STEPS);
   float s = 0.0;
   for (int i = 0; i < PRINT_ENTER_STEPS; i++)
   {
      float d = map(p - n * s);
      if (d < 0.0)
      {
         break;
      }
      s += max(d, 0.1 * min_step);
   }
   float entered = s;
   for (int i = 0; i < PRINT_WALL_STEPS; i++)
   {
      // inside, -d is the distance to the nearest surface, so a step that long cannot cross the far side
      float d = map(p - n * s);
      if (d >= 0.0)
      {
         return s - entered;
      }
      if (s - entered >= limit)
      {
         break;
      }
      s += max(-d, min_step);
   }
   return limit;
}

// returns the display colour of a surface point with the print checks' colours mixed in
vec3 printCheckColor(vec3 color, vec3 p, vec3 n)
{
   if (u_print_check == 0)
   {
      return color;
   }
   bool overhang = (-n.z > sin(radians(u_print_overhang))) && (p.z > u_print_plate_z + u_print_plate_margin);
   // a ray that leaves again at once grazed along an edge
   float wall = printWallThickness(p, n, u_print_min_wall);
   bool thin = (wall < u_print_min_wall) && (wall > PRINT_GRAZE * u_print_min_wall);
   if (overhang)
   {
      color = mix(color, PRINT_OVERHANG_COLOR, PRINT_TINT);
   }
   if (thin)
   {
      color = mix(color, PRINT_THIN_COLOR, PRINT_TINT);
   }
   return color;
}
