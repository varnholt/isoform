// @node nautilus
// @name Nautilus Shell
// @category Showcase
// @order 1110
// @param size float length 100 min=1 label="Size"
// @param growth float scalar 3 min=1.5 max=6 label="Growth per turn"
// @param chambers float count 17 min=4 max=40 label="Chambers per turn"
// @param living_chamber float angle 112 min=20 max=300 label="Living chamber"
// @param half_width float scalar 0.38 min=0.15 max=0.8 label="Width"
// @param wall float scalar 0.008 min=0.002 max=0.05 label="Wall"
// @param broken float scalar 0 min=0 max=1 label="Broken"
// @param seed float scalar 1 min=0 max=100 step=1 label="Break shape"
// A nautilus shell around the Z axis. Every turn is the last one, grown by the same factor; size is the distance from
// the axis to the lip. Broken, it is a shell the surf has knocked about: most of the living chamber has snapped off along
// a ragged edge, and a hole in the side that faces +Z shows the chambers. Proportions measured on a photo of a halved
// shell. The Part mask gives each part its own material: 1 inside, 2 outside, 3 the broken edges.
const int NAUTILUS_TURNS = 4;
const float NAUTILUS_LIP = 19.094;  // angle of the lip at the outer rim: three turns and 14 degrees

// distance to the tube's cross-section for an outer radius of 1: q is (distance from the axis, height)
float nautilusSection(vec2 q, float width)
{
   vec2 axes = vec2(0.5, width);
   q.x -= 0.5;
   float k = length(q / axes);
   return k * (k - 1.0) / max(length(q / (axes * axes)), 1e-4);
}

// how far a chamber wall runs ahead of its deepest point, radians, and the slopes along radius and height
vec3 nautilusSeptum(vec2 q, float width)
{
   float reach = (q.x < 0.55) ? 0.23 : 0.45;
   float x = clamp((q.x - 0.55) / reach, -1.6, 1.3);
   float y = clamp(q.y / width, 0.0, 1.2);
   return vec3(0.38 * x * x + 0.30 * y * y, 0.76 * x / reach, 0.60 * y / width);
}

float nautilusJoin(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - 0.25 * k * h * h;
}

// the ragged run of a break, about -1..1: points and shallow arcs, with small chips along them
float nautilusRagged(vec3 q)
{
   float arcs = abs(2.0 * noise(q * 5.0) - 1.0);
   float points = abs(2.0 * noise(q * 13.0 + 7.0) - 1.0);
   return 2.2 * arcs + 0.8 * points + 0.25 * noise(q * 45.0) - 1.1;
}

float sdf(vec3 p)
{
   float r = max(length(p.xy), 1e-4);
   float height = abs(p.z);
   float angle = atan(p.y, p.x);
   float rate = log(growth) / 6.28318530718;
   float spacing = 6.28318530718 / max(floor(chambers + 0.5), 1.0);
   float last = NAUTILUS_LIP - living_chamber;

   float scale = size * exp(rate * (angle - NAUTILUS_LIP));
   float inner = 1e5;  // the turn before, which this one grows over
   float d = length(p) - 0.5 * size * exp(-rate * (NAUTILUS_LIP + 2.6));
   float shell = 1e5;
   float outside = 1e5;
   float whole = 1e5;  // the same shell without the breaks
   vec3 place_on_shell = p / size + vec3(seed * 3.7, seed * 1.3, 0.0);
   float ragged = (broken > 0.0) ? nautilusRagged(place_on_shell) : 0.0;
   // the hole in the side: over the newest chambers, a little longer along the turn
   float hole_turn = NAUTILUS_LIP - living_chamber - 0.95;
   vec2 hole_middle = 0.60 * size * exp(rate * (hole_turn - NAUTILUS_LIP)) * vec2(cos(hole_turn), sin(hole_turn));
   vec2 hole_along = vec2(-sin(hole_turn), cos(hole_turn));
   vec2 from_hole = p.xy - hole_middle;
   float hole_reach = length(vec2(0.62 * dot(from_hole, hole_along), dot(from_hole, vec2(hole_along.y, -hole_along.x))));
   float hole = max(hole_reach - size * broken * (0.235 + 0.045 * ragged), -p.z);
   for (int i = 0; i < NAUTILUS_TURNS; i++)
   {
      float turn = angle + 6.28318530718 * float(i);
      vec2 q = vec2(r, height) / scale;
      float section = nautilusSection(q, half_width) * scale;
      float thickness = wall * scale;

      // the lip is not straight: its sides reach further than the rim
      float lip = NAUTILUS_LIP + 1.0 * clamp(q.x * (1.0 - q.x), 0.0, 0.25);
      // broken: snapped off a good part of the living chamber further back
      lip -= broken * (0.62 * living_chamber + 0.16 * ragged);
      float beyond = turn - lip;
      float clip = (beyond > 0.0) ? (2.0 * r * sin(0.5 * min(beyond, 3.14159265))) : (beyond * r);
      float open_end = max(clip, -0.5 * scale);

      float tube = max(max(abs(section + 0.5 * thickness) - 0.5 * thickness, open_end), -inner);
      if (broken > 0.0)
      {
         whole = min(whole, max(abs(section + 0.5 * thickness) - 0.5 * thickness, -inner));
         tube = max(tube, -hole);
      }

      vec3 septum = nautilusSeptum(q, half_width);
      float place = turn - septum.x;
      float index = min(floor((place - last) / spacing + 0.5), 0.0);
      float slope = length(vec3(1.0 / r, septum.yz / scale));
      float plate = abs(place - last - index * spacing) / slope - 0.30 * thickness;
      plate = max(max(plate, section), -inner);
      if (broken > 0.0)
      {
         // the walls in the hole have broken lower, each at its own height
         float own = fract(sin((index + seed) * 12.9898) * 43758.5453);
         float left = half_width * scale * (0.12 + 0.55 * own + 0.10 * ragged);
         plate = max(plate, min(height - left, -(hole - 0.03 * size)));
      }

      // the rounded joint stays inside the tube
      shell = min(shell, max(nautilusJoin(tube, plate, 1.2 * thickness), section));
      outside = min(outside, max(section, open_end));
      inner = min(inner, max(section, clip));
      scale *= growth;
   }
   d = min(d, shell);
   surface_part = (outside > -0.35 * wall * r) ? 2.0 : 1.0;
   if ((broken > 0.0) && (whole < -0.12 * wall * r))
   {
      surface_part = 3.0;  // inside the wall that used to be here
   }
   return ((broken > 0.0) ? 0.6 : 0.8) * d;
}
