// @node spur_gear
// @name Spur Gear
// @category Turning
// @tags cog, toothed wheel, gearbox, involute, pinion, DIN 867
// @order 2450
// @param teeth float count 20 min=6 max=200 label="Teeth"
// @param gear_module float length 1 min=0.02 label="Module"
// @param thickness float length 6 min=0.1 label="Thickness"
// @param bore_diameter float length 5 min=0 label="Bore diameter"
// @param backlash float length 0 min=0 label="Backlash"
// @param spokes float count 0 min=0 max=12 label="Spokes"
// @param rim float scalar 0.16 min=0.02 max=0.9 label="Rim width"
// @param hub float scalar 0.26 min=0 max=0.9 label="Hub size"
// @param spoke_width float scalar 0.11 min=0.01 max=0.5 label="Spoke width"
// @param bevel float length 0 min=0 label="Bevel"
// Gears of the same module run in each other: turn one with Turned by in the Properties panel. Backlash is the play between
// the teeth of two such gears; 0 for pictures, 0.1 to 0.2 mm for printed gears.
// Spokes cuts windows between the rim and the hub, 0 leaves the disc whole. Rim, hub and spokes are shares of the radius at
// the foot of the teeth, so they suit any tooth count. Bevel cuts all edges of both faces at 45 degrees.

// half the angular tooth width at radius r for an involute flank (20 degree pressure angle):
// theta(r) = theta(pitch) + inv(20 deg) - inv(alpha(r)), inv(a) = tan(a) - a, cos(alpha) = base / r
float spur_gear_half_tooth(float r, float baseRadius, float halfPitchAngle)
{
   float tanAlpha = sqrt(max(r * r - baseRadius * baseRadius, 0.0)) / baseRadius;
   // inv(20 deg) = 0.0149044; below the base circle the flank runs radially
   return halfPitchAngle + 0.0149044 - (tanAlpha - atan(tanAlpha));
}

// the space the tips of a mating gear sweep free at the foot of a small gear's teeth (undercut), as half the angle of the
// gap at radius r: the path of a rack's tooth corner, one module deep, that rolls on the pitch circle
float spur_gear_half_gap(float r, float pitchRadius, float m)
{
   float depth = pitchRadius - m;
   float reach = sqrt(max(r * r - depth * depth, 0.0));
   // half a rack tooth at its tip: pi / 4 - tan(20 deg)
   return (0.4214279 * m - reach) / pitchRadius + atan(reach, depth);
}

// the disc of a gear with windows between rim, hub and spokes, which flow into each other
float spur_gear_web(vec2 p, float r, float count, float rimRadius, float hubRadius, float halfSpoke)
{
   float sector = 6.28318530718 / count;
   float turn = abs(mod(atan(p.y, p.x) + 0.5 * sector, sector) - 0.5 * sector);
   float spoke = r * sin(min(turn, 1.5707963)) - halfSpoke;
   float fillet = 2.0 * halfSpoke;
   float ring = rimRadius - r;
   float h = max(fillet - abs(ring - spoke), 0.0) / fillet;
   float web = min(ring, spoke) - 0.25 * fillet * h * h;
   float disc = r - hubRadius;
   h = max(fillet - abs(web - disc), 0.0) / fillet;
   return min(web, disc) - 0.25 * fillet * h * h;
}

float sdf(vec3 p)
{
   // axis Z, standing on z = 0; standard proportions: addendum = module, dedendum = 1.25 module
   p.z -= 0.5 * thickness;
   float n = max(floor(teeth + 0.5), 3.0);
   float m = max(gear_module, 1e-5);
   float pitchRadius = 0.5 * m * n;
   float outerRadius = pitchRadius + m;
   float rootRadius = pitchRadius - 1.25 * m;
   float baseRadius = pitchRadius * 0.9396926;
   float sector = 6.28318530718 / n;

   float r = length(p.xy);
   float a = abs(mod(atan(p.y, p.x) + 0.5 * sector, sector) - 0.5 * sector);
   float halfTooth = spur_gear_half_tooth(min(r, outerRadius), baseRadius, 0.25 * sector) - 0.25 * backlash / pitchRadius;
   if (n < 17.1)
   {
      halfTooth = min(halfTooth, 0.5 * sector - spur_gear_half_gap(min(r, outerRadius), pitchRadius, m));
   }
   // arc-length distance to the flank; its gradient is 1 tangentially and
   // (a - theta + tan(alpha)) radially, bounded by sector/2 + tan(alpha at the tip),
   // so dividing by that Lipschitz constant gives a lower bound
   float flank = r * (a - halfTooth);
   float tanTip = sqrt(max(outerRadius * outerRadius - baseRadius * baseRadius, 0.0)) / baseRadius;
   float slope = 0.5 * sector + tanTip;
   float tooth = max(flank / sqrt(1.0 + slope * slope), r - outerRadius);

   float profile = min(tooth, r - rootRadius);
   float spokeCount = floor(spokes + 0.5);
   if (spokeCount > 0.5)
   {
      float hubRadius = max(hub * rootRadius, 0.5 * bore_diameter + 0.5 * spoke_width * rootRadius);
      profile = max(profile, spur_gear_web(p.xy, r, spokeCount, (1.0 - rim) * rootRadius, hubRadius, 0.5 * spoke_width * rootRadius));
   }
   profile = max(profile, 0.5 * bore_diameter - r);

   // exact extrusion of the (bounded) 2D profile (iq opExtrusion)
   vec2 w = vec2(profile, abs(p.z) - 0.5 * thickness);
   float solid = min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
   return (bevel > 0.0) ? max(solid, 0.70710678 * (w.x + w.y + bevel)) : solid;
}
