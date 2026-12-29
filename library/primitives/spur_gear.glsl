// @node spur_gear
// @name Spur Gear
// @category Turning
// @tags cog, toothed wheel, gearbox, involute, pinion, DIN 867
// @order 2450
// @param teeth float count 20 min=6 max=200 label="Teeth"
// @param gear_module float length 1 min=0.2 label="Module"
// @param thickness float length 6 min=0.1 label="Thickness"
// @param bore_diameter float length 5 min=0 label="Bore diameter"

// half the angular tooth width at radius r for an involute flank (20 degree pressure angle):
// theta(r) = theta(pitch) + inv(20 deg) - inv(alpha(r)), inv(a) = tan(a) - a, cos(alpha) = base / r
float spur_gear_half_tooth(float r, float baseRadius, float halfPitchAngle)
{
   float tanAlpha = sqrt(max(r * r - baseRadius * baseRadius, 0.0)) / baseRadius;
   // inv(20 deg) = 0.0149044; below the base circle the flank runs radially
   return halfPitchAngle + 0.0149044 - (tanAlpha - atan(tanAlpha));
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
   float halfTooth = spur_gear_half_tooth(min(r, outerRadius), baseRadius, 0.25 * sector);
   // arc-length distance to the flank; its gradient is 1 tangentially and
   // (a - theta + tan(alpha)) radially, bounded by sector/2 + tan(alpha at the tip),
   // so dividing by that Lipschitz constant gives a lower bound
   float flank = r * (a - halfTooth);
   float tanTip = sqrt(max(outerRadius * outerRadius - baseRadius * baseRadius, 0.0)) / baseRadius;
   float slope = 0.5 * sector + tanTip;
   float tooth = max(flank / sqrt(1.0 + slope * slope), r - outerRadius);

   float profile = min(tooth, r - rootRadius);
   profile = max(profile, 0.5 * bore_diameter - r);

   // exact extrusion of the (bounded) 2D profile (iq opExtrusion)
   vec2 w = vec2(profile, abs(p.z) - 0.5 * thickness);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
