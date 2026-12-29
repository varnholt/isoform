// @node day_sky
// @name Day Sky
// @category Materials
// @order 22
// @param zenith vec3 color 0.055 0.155 0.39 min=0 max=1 label="Overhead"
// @param horizon vec3 color 0.24 0.40 0.60 min=0 max=1 label="Horizon"
// @param strength float scalar 1 min=0 max=20 label="Brightness"
// @param clouds float scalar 0.3 min=0 max=1 label="Clouds"
// @param haze float scalar 0.35 min=0.02 max=1 label="Haze height"
// A clear sky that lights the scene. Put it on a large sphere around everything (with a Shell modifier, so the camera can be
// inside); the horizon is at the height of the sphere's middle. A Directional light shines through it like the sun (path traced
// pictures).
Look material(SurfaceInfo info)
{
   vec3 dir = normalize(info.local);
   float up = clamp(dir.z, 0.0, 1.0);
   vec3 c = mix(horizon, zenith, 1.0 - exp(-up / haze));
   // thin streaks of high cloud, denser towards the horizon
   vec2 sheet = dir.xy / (up + 0.12);
   float veil = fbm(vec3(sheet * vec2(0.9, 2.4), 2.0) + 1.5 * fbm(vec3(sheet * 0.7, 7.0)));
   float puff = smoothstep(0.50, 0.80, veil) * smoothstep(0.01, 0.10, up);
   c = mix(c, vec3(0.92, 0.95, 1.0), clouds * puff);
   return Look(vec3(0.0), 1.0, 0.0, strength * c, 1.0);  // see-through: a sun outside shines in
}
