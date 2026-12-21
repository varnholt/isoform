// @node steam_deck_shell
// @name Steam Deck Shell
// @category Showcase
// @order 1000
// Shell of the Steam Deck, measured from Valve's reference STL (millimetres).
// Local frame: origin at the centre of the front face, x right, y towards the top edge, z out of the screen.
// The cover glass, trackpads, sticks, D-pad, A/B/X/Y, pills, volume rockers, LED and USB-C tongue are separate objects
// that sit in the pockets cut here.
const float DSH_XH = 149.15;
const float DSH_YTOP = 58.37;
const float DSH_YBOT = -58.45;
const float DSH_ZB = -19.03;

float dsh_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float dsh_sdCross2(vec2 p, float L, float W, float r)
{
   return min(dsh_sdRoundBox2(p, vec2(L, W), r), dsh_sdRoundBox2(p, vec2(W, L), r));
}

float dsh_sdEllipsoid(vec3 p, vec3 r)
{
   float k0 = length(p / r);
   float k1 = length(p / (r * r));
   return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

// extrudes a 2D distance d2 between a0 and a1 along w, with edge rounding r
float dsh_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float dsh_smin(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - h * h * k * 0.25;
}

float dsh_smax(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + h * h * k * 0.25;
}

float dsh_outline2(vec2 p)
{
   float cy = 0.5 * (DSH_YTOP + DSH_YBOT);
   float hy = 0.5 * (DSH_YTOP - DSH_YBOT);
   float r = (p.y > cy) ? 21.4 : 30.8;
   vec2 q = abs(p) - vec2(DSH_XH - r, hy - r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

// Valve's shell rolls its flat front face into the side edges. The roll is measured from the STL
// row by row: it is 11 mm in and 12 mm deep beside the buttons, widens toward the grips to 45 mm
// in and 20 mm deep, and narrows to 6 mm in and 3.5 mm deep at the top corners.
float dsh_sideRollWidth(float y)
{
   float t = clamp((y + 46.0) / 51.0 - 1.0, -1.0, 1.0);
   float w = 107.0707;
   w = w * t + 47.8365;
   w = w * t - 207.0214;
   w = w * t - 88.696;
   w = w * t + 130.2711;
   w = w * t + 41.861;
   w = w * t - 41.6572;
   w = w * t - 2.7613;
   w = w * t + 22.6651;
   w = w * t - 17.2063;
   return w * t + 14.7537;
}

float dsh_sideRollDepth(float y)
{
   float t = clamp((y + 46.0) / 51.0 - 1.0, -1.0, 1.0);
   float d = 69.681;
   d = d * t + 37.5028;
   d = d * t - 111.656;
   d = d * t - 51.3845;
   d = d * t + 37.5286;
   d = d * t + 19.966;
   d = d * t - 3.0363;
   d = d * t - 11.3183;
   d = d * t + 7.9719;
   d = d * t - 2.3829;
   return d * t + 12.239;
}

// the roll follows the plan outline, so it turns with the corners of the shell:
// a quarter ellipse of width rh and depth rv, negative inside, zero on the flat front face
float dsh_frontRoll(vec3 p)
{
   // the roll belongs to the side edges; the top and bottom edges only turn over 2.5 mm
   const float e = 0.5;
   vec2 g = vec2(dsh_outline2(p.xy + vec2(e, 0.0)) - dsh_outline2(p.xy - vec2(e, 0.0)),
                 dsh_outline2(p.xy + vec2(0.0, e)) - dsh_outline2(p.xy - vec2(0.0, e)));
   float side = smoothstep(0.05, 0.55, abs(g.x) / max(length(g), 1e-6));
   float rh = mix(2.5, dsh_sideRollWidth(p.y), side);
   float rv = mix(2.5, dsh_sideRollDepth(p.y), side);
   vec2 q = vec2(max(dsh_outline2(p.xy) + rh, 0.0) / rh, max(p.z + rv, 0.0) / rv);
   return (length(q) - 1.0) * min(rh, rv);
}

// the top and bottom edges turn from the flat face to the side with a chamfer, measured at x = 60:
// the top is 3.02 mm wide and deep, the bottom 3.15 mm wide at a slope of 1.08; joins are rounded
float dsh_frontEdge(vec3 p)
{
   float top = (p.z - (DSH_YTOP - p.y) + 3.02) * 0.70710678;
   float bottom = (p.z - 1.08 * ((p.y - DSH_YBOT) - 3.15)) * 0.67936554;
   return max(dsh_smax(p.z, top, 0.4), dsh_smax(p.z, bottom, 0.4));
}

float dsh_backSlab(vec3 p)
{
   // The edge rounding matches the rolled front, so the slab never clips the flat front face.
   vec3 q = abs(p - vec3(0.0, 0.5 * (DSH_YTOP + DSH_YBOT), 0.5 * DSH_ZB)) -
            vec3(DSH_XH, 0.5 * (DSH_YTOP - DSH_YBOT), 0.5 * -DSH_ZB) + 4.0;
   return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - 4.0;
}

float dsh_grip(vec3 p)
{
   // the long lower lobe, and the short upper lobe that ends under the shoulder buttons
   vec3 a = vec3(abs(p.x) - 129.7, p.y + 19.02, p.z + 25.82);
   vec3 b = vec3(abs(p.x) - 130.55, p.y - 38.88, p.z + 28.04);
   float e1 = dsh_sdEllipsoid(a, vec3(15.1, 36.39, 11.61));
   float e2 = dsh_sdEllipsoid(b, vec3(13.5, 10.81, 8.0));
   return dsh_smin(e1, e2, 25.0);
}

float dsh_back(vec3 p)
{
   return dsh_smin(dsh_backSlab(p), dsh_grip(p), 16.43);
}

vec2 dsh_abxyOffset(int i)
{
   if (i == 0) return vec2(0.0, -8.75);
   if (i == 1) return vec2(8.75, 0.0);
   if (i == 2) return vec2(-8.75, 0.0);
   return vec2(0.0, 8.75);
}

float sdf(vec3 p)
{
   float x = p.x, y = p.y, z = p.z;
   float ax = abs(x);

   // ---------------- base shell ----------------
   // the roll and the edge profile are both zero on the flat front face, so the tighter one wins
   float body = max(dsh_outline2(p.xy), max(dsh_frontRoll(p), dsh_frontEdge(p)));
   body = max(body, dsh_back(p));

   // ---------------- pockets for the separate parts ----------------
   // cover glass
   body = max(body, -dsh_extrude(dsh_sdRoundBox2(p.xy, vec2(87.05, 53.5), 4.05), z, -1.0, 1.0, 0.04));
   // trackpads
   float pad2 = dsh_sdRoundBox2(vec2(ax - 105.85, y - 0.1), vec2(16.62, 16.62), 3.5);
   body = max(body, -dsh_extrude(pad2, z, -1.0, 1.0, 0.04));
   // D-pad cross pocket
   vec2 dp = p.xy - vec2(-131.7, 39.55);
   body = max(body, -dsh_extrude(dsh_sdCross2(dp, 11.2, 5.15, 0.9), z, -4.0, 1.0, 0.04));
   // A/B/X/Y wells
   for (int i = 0; i < 4; i++)
   {
      vec2 q = p.xy - vec2(131.7, 39.6) - dsh_abxyOffset(i);
      body = max(body, -dsh_extrude(length(q) - 4.7, z, -3.0, 1.0, 0.04));
   }
   // view / menu pills
   float vm2 = dsh_sdRoundBox2(vec2(ax - 115.15, y - 51.9), vec2(5.15, 2.55), 2.55);
   body = max(body, -dsh_extrude(vm2, z, -3.0, 1.0, 0.04));
   // steam / quick access pills
   float sq2 = dsh_sdRoundBox2(vec2(ax - 97.65, y + 24.0), vec2(9.0, 4.2), 4.2);
   body = max(body, -dsh_extrude(sq2, z, -1.0, 1.0, 0.04));

   // speaker slots (mirrored through the left side)
   vec2 sp = vec2(-ax, y);
   float spk = 1e9;
   float hl = 1.69;
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-100.19, -40.44), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-95.81, -40.44), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-91.31, -40.44), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-102.44, -37.19), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-97.94, -37.19), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-92.44, -37.19), vec2(2.81, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-104.69, -34.06), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-100.19, -34.06), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-95.81, -34.06), vec2(hl, 0.56), 0.56));
   spk = min(spk, dsh_sdRoundBox2(sp - vec2(-91.31, -34.06), vec2(hl, 0.56), 0.56));
   body = max(body, -dsh_extrude(spk, z, -1.5, 1.0, 0.05));

   // ---------------- top edge ----------------
   // volume rocker bezels
   for (int i = 0; i < 2; i++)
   {
      vec2 c = (i == 0) ? vec2(-82.45, -8.7) : vec2(-71.45, -8.7);
      vec2 q = p.xz - c;
      body = max(body, -dsh_extrude(dsh_sdRoundBox2(q, vec2(3.65, 3.65), 1.75), y, 56.0, 62.0, 0.05));
   }
   // power button well
   body = max(body, -dsh_extrude(length(p.xz - vec2(-51.1, -8.6)) - 3.05, y, 56.87, 62.0, 0.45));
   // USB-C slot
   body = max(body, -dsh_extrude(dsh_sdRoundBox2(p.xz - vec2(51.2, -8.6), vec2(4.45, 1.45), 1.2), y, 56.87, 62.0, 0.2));
   // LED window
   body = max(body, -dsh_extrude(dsh_sdRoundBox2(p.xz - vec2(64.6, -8.5), vec2(0.875, 0.75), 0.55), y, 56.87, 62.0, 0.12));
   // headphone jack
   body = max(body, -dsh_extrude(length(p.xz - vec2(76.75, -8.6)) - 3.4, y, 56.0, 62.0, 0.1));
   // top exhaust vents
   for (int i = 0; i < 11; i++)
   {
      vec2 q = p.xz - vec2(-24.85 + 5.0 * float(i), -8.6);
      body = max(body, -dsh_extrude(dsh_sdRoundBox2(q, vec2(1.75, 4.0), 1.5), y, 56.87, 62.0, 0.15));
   }

   // ---------------- bottom edge: microSD slot ----------------
   body = max(body, -dsh_extrude(dsh_sdRoundBox2(p.xz - vec2(73.9, -9.2), vec2(6.15, 1.15), 1.1), y, -60.0, -55.86, 0.12));

   // ---------------- back ----------------
   for (int i = 0; i < 6; i++)
   {
      vec2 q = p.xy - vec2(34.4 + 9.5 * float(i), -24.85);
      body = max(body, -dsh_extrude(dsh_sdRoundBox2(q, vec2(3.5, 11.95), 3.4), z, -25.0, -17.53, 0.15));
   }
   body = max(body, -dsh_extrude(dsh_sdRoundBox2(p.xy, vec2(16.5, 5.5), 0.8), z, -25.0, -18.78, 0.08));
   float padL4 = dsh_sdRoundBox2(vec2(ax - 109.5, y - 1.5), vec2(10.0, 10.0), 3.5);
   float padL5 = dsh_sdRoundBox2(vec2(ax - 109.5, y + 23.5), vec2(10.0, 10.5), 3.5);
   body = max(body, -dsh_extrude(abs(padL4) - 0.3, z, -40.0, -14.0, 0.04));
   body = max(body, -dsh_extrude(abs(padL5) - 0.3, z, -40.0, -14.0, 0.04));

   // back grip buttons: the shell surface pushed out by 0.9 mm inside the button outline
   {
      vec3 ps = vec3(p.x, p.y, p.z + 0.9);
      float raised = dsh_back(ps);
      body = min(body, max(raised, padL4));
      body = min(body, max(raised, padL5));
   }
   // back screw bosses
   {
      vec3 ps = vec3(p.x, p.y, p.z + 0.12);
      float raised = dsh_back(ps);
      float screw = 1e9;
      screw = min(screw, length(p.xy - vec2(97.0, 52.0)) - 1.4);
      screw = min(screw, length(p.xy - vec2(-97.0, 52.0)) - 1.4);
      screw = min(screw, length(p.xy - vec2(27.0, 40.0)) - 1.4);
      screw = min(screw, length(p.xy - vec2(-27.0, 40.0)) - 1.4);
      screw = min(screw, length(p.xy - vec2(108.0, -48.5)) - 1.4);
      screw = min(screw, length(p.xy - vec2(-108.0, -48.5)) - 1.4);
      screw = min(screw, length(p.xy - vec2(28.0, -51.0)) - 1.4);
      screw = min(screw, length(p.xy - vec2(-28.0, -51.0)) - 1.4);
      body = min(body, max(raised, screw));
   }

   return body;
}
