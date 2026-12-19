// @node steam_deck
// @name Steam Deck
// @category Showcase
// @order 500
// Hard-surface model of the Steam Deck handheld, measured from Valve's reference STL (millimetres).
// Scene axes: x right, y towards the top edge, z out of the screen (front face at z = 0, back at z = -19).
const float DECK_XH = 149.15;
const float DECK_YTOP = 58.37;
const float DECK_YBOT = -58.45;
const float DECK_ZB = -19.03;

float deck_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float deck_sdCross2(vec2 p, float L, float W, float r)
{
   return min(deck_sdRoundBox2(p, vec2(L, W), r), deck_sdRoundBox2(p, vec2(W, L), r));
}

float deck_sdEllipsoid(vec3 p, vec3 r)
{
   float k0 = length(p / r);
   float k1 = length(p / (r * r));
   return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

// extrudes a 2D distance d2 between a0 and a1 along the third axis, with edge rounding r
float deck_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float deck_smin(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - h * h * k * 0.25;
}

// plan outline: rounded rectangle, bigger radius at the bottom corners
float deck_outline2(vec2 p)
{
   float cy = 0.5 * (DECK_YTOP + DECK_YBOT);
   float hy = 0.5 * (DECK_YTOP - DECK_YBOT);
   float r = (p.y > cy) ? 21.4 : 30.8;
   vec2 q = abs(p) - vec2(DECK_XH - r, hy - r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

// front side: flat face up to |x| = 132.15, then an elliptical roll to the side wall at z = -12
float deck_frontSide(float ax, float z)
{
   if (ax <= 132.15)
   {
      return z;
   }
   if (z <= -12.0)
   {
      return ax - DECK_XH;
   }
   float w = (ax - 132.15) * (12.0 / 17.0);
   return length(vec2(w, z + 12.0)) - 12.0;
}

// front/top and front/bottom edge: flat face, 45 degree chamfer, top (or bottom) face
float deck_frontTB(float y, float z)
{
   float top = max(max(y - DECK_YTOP, z), (y + z - 55.35) * 0.70710678);
   float bot = max(max(DECK_YBOT - y, z), (z - 1.06 * y - 58.6) / 1.457);
   return max(top, bot);
}

// back slab with rounded back edges
float deck_backSlab(vec3 p)
{
   vec3 q = abs(p - vec3(0.0, 0.5 * (DECK_YTOP + DECK_YBOT), 0.5 * DECK_ZB)) -
            vec3(DECK_XH, 0.5 * (DECK_YTOP - DECK_YBOT), 0.5 * -DECK_ZB) + 8.0;
   return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - 8.0;
}

// back grips: two ellipsoids per side, blended into the back slab
float deck_grip(vec3 p)
{
   vec3 a = vec3(abs(p.x) - 129.7, p.y + 19.02, p.z + 20.0);
   vec3 b = vec3(abs(p.x) - 130.55, p.y - 38.88, p.z + 22.0);
   float e1 = deck_sdEllipsoid(a, vec3(14.2, 36.39, 8.0));
   float e2 = deck_sdEllipsoid(b, vec3(13.5, 10.81, 6.0));
   return deck_smin(e1, e2, 25.0);
}

float deck_back(vec3 p)
{
   return deck_smin(deck_backSlab(p), deck_grip(p), 16.43);
}

// cap top profile of a thumbstick (radial distance r)
float deck_stickTop(float r)
{
   if (r <= 6.5)
   {
      float t = r / 6.5;
      return 11.50 + 0.66 * t * t;
   }
   float t = clamp((r - 6.5) / 1.65, 0.0, 1.0);
   return 8.56 + 3.6 * sqrt(max(1.0 - t * t, 0.0));
}

// cross-shaped pocket of the D-pad and the four round A/B/X/Y wells
float deck_dpadWell(vec2 q)
{
   return deck_sdCross2(q, 11.2, 5.15, 0.9);
}

vec2 deck_abxyOffset(int i)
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
   float body = max(deck_outline2(p.xy), max(deck_frontSide(ax, z), deck_frontTB(y, z)));
   body = max(body, deck_back(p));

   // ---------------- grooves and pockets ----------------
   // screen cover glass
   body = max(body, -deck_extrude(abs(deck_sdRoundBox2(p.xy, vec2(87.0, 53.45), 4.0)) - 0.45, z, -1.0, 1.0, 0.06));
   // trackpads
   vec2 tp = vec2(ax - 105.85, y - 0.1);
   float pad2 = deck_sdRoundBox2(tp, vec2(16.15, 16.15), 3.2);
   body = max(body, -deck_extrude(abs(pad2 - 0.72) - 0.54, z, -1.0, 1.0, 0.05));
   // D-pad cross pocket
   vec2 dp = p.xy - vec2(-131.7, 39.55);
   body = max(body, -deck_extrude(deck_dpadWell(dp), z, -4.0, 1.0, 0.06));
   // A/B/X/Y wells
   for (int i = 0; i < 4; i++)
   {
      vec2 q = p.xy - vec2(131.7, 39.6) - deck_abxyOffset(i);
      float r = length(q);
      body = max(body, -deck_extrude(abs(r - 4.78) - 0.44, z, -3.0, 1.0, 0.05));
   }
   // view / menu pills
   vec2 vm = vec2(ax - 115.15, y - 51.9);
   float vm2 = deck_sdRoundBox2(vm, vec2(4.3, 1.7), 1.7);
   body = max(body, -deck_extrude(abs(vm2 - 0.43) - 0.43, z, -3.0, 1.0, 0.05));
   // steam / quick access pills
   vec2 sq = vec2(ax - 97.65, y + 24.0);
   float sq2 = deck_sdRoundBox2(sq, vec2(8.02, 3.2), 3.2);
   body = max(body, -deck_extrude(abs(sq2 - 0.45) - 0.45, z, -1.0, 1.0, 0.05));

   // speaker slots (mirrored through the left side)
   vec2 sp = vec2(-ax, y);
   float spk = 1e9;
   float hl = 1.69;
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-100.19, -40.44), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-95.81, -40.44), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-91.31, -40.44), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-102.44, -37.19), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-97.94, -37.19), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-92.44, -37.19), vec2(2.81, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-104.69, -34.06), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-100.19, -34.06), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-95.81, -34.06), vec2(hl, 0.56), 0.56));
   spk = min(spk, deck_sdRoundBox2(sp - vec2(-91.31, -34.06), vec2(hl, 0.56), 0.56));
   body = max(body, -deck_extrude(spk, z, -1.5, 1.0, 0.05));

   // ---------------- top edge ----------------
   // L1/R1 bumpers and L2/R2 triggers sit as four separate controls on the shoulder edge.
   for (int i = 0; i < 2; i++)
   {
      float sx = (i == 0) ? -133.0 : 133.0;
      vec2 bumper = p.xz - vec2(sx, -2.6);
      float bumperWell = deck_sdRoundBox2(bumper, vec2(7.0, 3.2), 1.8);
      body = max(body, -deck_extrude(abs(bumperWell - 0.55) - 0.38, y, 56.5, 62.0, 0.06));
      vec2 trigger = p.xz - vec2(sx, -11.2);
      float triggerWell = deck_sdRoundBox2(trigger, vec2(8.1, 3.8), 2.0);
      body = max(body, -deck_extrude(abs(triggerWell - 0.65) - 0.42, y, 56.0, 62.0, 0.06));
   }

   // volume rockers: bezel groove, engraving of - and +
   for (int i = 0; i < 2; i++)
   {
      vec2 c = (i == 0) ? vec2(-82.45, -8.7) : vec2(-71.45, -8.7);
      vec2 q = p.xz - c;
      body = max(body, -deck_extrude(abs(deck_sdRoundBox2(q, vec2(3.3, 3.3), 1.4)) - 0.4, y, 56.0, 62.0, 0.05));
   }
   // power button well
   {
      vec2 q = p.xz - vec2(-51.1, -8.6);
      body = max(body, -deck_extrude(length(q) - 3.05, y, 56.87, 62.0, 0.45));
   }
   // USB-C slot
   {
      vec2 q = p.xz - vec2(51.2, -8.6);
      body = max(body, -deck_extrude(deck_sdRoundBox2(q, vec2(4.45, 1.45), 1.2), y, 56.87, 62.0, 0.2));
   }
   // LED window
   {
      vec2 q = p.xz - vec2(64.6, -8.5);
      body = max(body, -deck_extrude(deck_sdRoundBox2(q, vec2(0.875, 0.75), 0.6), y, 56.87, 62.0, 0.15));
   }
   // headphone jack
   {
      vec2 q = p.xz - vec2(76.75, -8.6);
      body = max(body, -deck_extrude(length(q) - 3.4, y, 56.0, 62.0, 0.1));
   }
   // top exhaust vents
   for (int i = 0; i < 11; i++)
   {
      vec2 q = p.xz - vec2(-24.85 + 5.0 * float(i), -8.6);
      body = max(body, -deck_extrude(deck_sdRoundBox2(q, vec2(1.75, 4.0), 1.5), y, 56.87, 62.0, 0.15));
   }

   // ---------------- bottom edge: microSD slot ----------------
   {
      vec2 q = p.xz - vec2(73.9, -9.2);
      body = max(body, -deck_extrude(deck_sdRoundBox2(q, vec2(6.15, 1.15), 1.1), y, -60.0, -55.86, 0.12));
   }

   // ---------------- back ----------------
   // mould split around the removable rear shell
   float rearSeam = abs(deck_outline2(p.xy) + 10.0) - 0.55;
   body = max(body, -deck_extrude(rearSeam, z, -20.5, -18.2, 0.06));

   // exhaust slots
   for (int i = 0; i < 6; i++)
   {
      vec2 q = p.xy - vec2(34.4 + 9.5 * float(i), -24.85);
      body = max(body, -deck_extrude(deck_sdRoundBox2(q, vec2(3.5, 11.95), 3.4), z, -25.0, -17.53, 0.15));
   }
   // logo recess
   body = max(body, -deck_extrude(deck_sdRoundBox2(p.xy, vec2(16.5, 5.5), 0.8), z, -25.0, -18.78, 0.08));
   // grip button seams
   float padL4 = deck_sdRoundBox2(vec2(ax - 109.5, y - 1.5), vec2(10.0, 10.0), 3.5);
   float padL5 = deck_sdRoundBox2(vec2(ax - 109.5, y + 23.5), vec2(10.0, 10.5), 3.5);
   body = max(body, -deck_extrude(abs(padL4) - 0.3, z, -40.0, -14.0, 0.04));
   body = max(body, -deck_extrude(abs(padL5) - 0.3, z, -40.0, -14.0, 0.04));

   // ---------------- raised parts ----------------
   // shoulder controls: gently domed buttons separated by a narrow moulded gap
   for (int i = 0; i < 2; i++)
   {
      float sx = (i == 0) ? -133.0 : 133.0;
      vec2 bumper = p.xz - vec2(sx, -2.6);
      body = min(body, deck_extrude(deck_sdRoundBox2(bumper, vec2(6.7, 2.95), 1.65), y, 57.1, 59.4, 0.7));
      vec2 trigger = p.xz - vec2(sx, -11.2);
      body = min(body, deck_extrude(deck_sdRoundBox2(trigger, vec2(7.8, 3.5), 1.85), y, 56.8, 59.1, 0.75));
   }

   // trackpad plates
   body = min(body, deck_extrude(pad2, z, -3.0, 0.8, 0.22));

   // thumbsticks
   {
      float r = length(vec2(ax - 102.8, y - 34.5));
      float base = deck_extrude(r - 9.4, z, -1.0, 3.58, 0.05);
      float topCol = 4.5 * (1.0 - smoothstep(0.0, 1.0, (r - 9.2) / 5.2));
      float collar = max(max(r - 14.45, 8.95 - r), max((z - topCol) * 0.45, -1.5 - z));
      float cap = max(max(r - 8.15, (z - deck_stickTop(r)) * 0.45), 3.3 - z);
      body = min(body, min(base, min(collar, cap)));
   }

   // D-pad button
   {
      float dlen = length(dp);
      float dpTop = 1.74 + 0.062 * dlen + 0.0013 * dot(dp, dp);
      float dpad = max(deck_sdCross2(dp, 11.05, 4.35, 0.9), max((z - dpTop) * 0.6, -4.0 - z));
      body = min(body, dpad);
   }

   // A/B/X/Y buttons
   for (int i = 0; i < 4; i++)
   {
      vec2 q = p.xy - vec2(131.7, 39.6) - deck_abxyOffset(i);
      float r = length(q);
      float btn = max(deck_sdEllipsoid(vec3(q, z), vec3(5.0, 5.0, 2.5)), max(r - 4.35, -3.0 - z));
      body = min(body, btn);
   }

   // view / menu pills
   body = min(body, deck_extrude(vm2, z, -3.5, 1.24, 0.35));
   // steam / quick access pills
   body = min(body, deck_extrude(sq2, z, -1.5, 0.40, 0.15));

   // volume rockers with engraved - and +
   {
      for (int i = 0; i < 2; i++)
      {
         vec2 c = (i == 0) ? vec2(-82.45, -8.7) : vec2(-71.45, -8.7);
         vec2 q = p.xz - c;
         float btn = deck_extrude(deck_sdRoundBox2(q, vec2(2.95, 2.95), 1.25), y, 56.0, 59.62, 0.45);
         vec2 eq = p.xz - vec2(c.x + 0.25, -8.5);
         float mark = deck_sdRoundBox2(eq, vec2(1.25, 0.25), 0.25);
         if (i == 1)
         {
            mark = min(mark, deck_sdRoundBox2(eq, vec2(0.25, 1.25), 0.25));
         }
         btn = max(btn, -deck_extrude(mark, y, 59.31, 61.0, 0.04));
         body = min(body, btn);
      }
   }

   // USB-C tongue
   {
      vec2 q = p.xz - vec2(51.2, -8.6);
      body = min(body, deck_extrude(deck_sdRoundBox2(q, vec2(3.0, 0.35), 0.3), y, 56.0, 57.85, 0.1));
   }

   // back grip buttons: the shell surface pushed out by 0.9 mm inside the button outline
   {
      vec3 ps = vec3(p.x, p.y, p.z + 0.9);
      float raised = deck_back(ps);
      body = min(body, max(raised, padL4));
      body = min(body, max(raised, padL5));
   }

   // back screw bosses
   {
      vec3 ps = vec3(p.x, p.y, p.z + 0.12);
      float raised = deck_back(ps);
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

      float screwSlot = 1e9;
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(97.0, 52.0), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(-97.0, 52.0), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(27.0, 40.0), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(-27.0, 40.0), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(108.0, -48.5), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(-108.0, -48.5), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(28.0, -51.0), 0.85, 0.18, 0.16));
      screwSlot = min(screwSlot, deck_sdCross2(p.xy - vec2(-28.0, -51.0), 0.85, 0.18, 0.16));
      body = max(body, -deck_extrude(screwSlot, z, -20.2, -19.0, 0.03));
   }

   return body;
}
