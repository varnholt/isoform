// @node day_sky
// @name Day Sky
// @category Materials
// @order 22
// @param zenith vec3 color 0.055 0.155 0.39 min=0 max=1 label="Overhead"
// @param horizon vec3 color 0.24 0.40 0.60 min=0 max=1 label="Horizon"
// @param strength float scalar 1 min=0 max=20 label="Brightness"
// @param clouds float scalar 0.3 min=0 max=1 label="Clouds"
// @param haze float scalar 0.35 min=0.02 max=1 label="Haze height"
// @param sun_turn float angle 0 min=-360 max=360 label="Sun direction"
// @param sun_height float angle 30 min=0 max=90 label="Sun height"
// @param sun_glow float scalar 0 min=0 max=50 label="Sun glow"
// A clear sky that lights the scene. Put it on a large sphere around everything (with a Shell modifier, so the camera can be
// inside); the horizon is at the height of the sphere's middle. A Directional light shines through it like the sun (path traced
// pictures); Sun glow brightens the sky around it, which water and wet sand mirror.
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
   // heaped clouds far out over the horizon
   float around = atan(dir.y, dir.x) * 9.0;
   float bank = fbm(vec3(around, up * 34.0, 5.0)) + 0.35 * fbm(vec3(around * 3.7, up * 90.0, 8.0));
   float heap = smoothstep(0.66, 0.86, bank) * smoothstep(0.0, 0.012, up) * (1.0 - smoothstep(0.05, 0.16, up));
   c = mix(c, mix(vec3(0.50, 0.57, 0.66), vec3(0.95, 0.94, 0.92), smoothstep(0.7, 1.0, bank)), clouds * 1.6 * min(heap, 0.6));
   vec3 to_sun = vec3(cos(sun_height) * cos(sun_turn), cos(sun_height) * sin(sun_turn), sin(sun_height));
   float near_sun = max(dot(dir, to_sun), 0.0);
   c += sun_glow * vec3(1.0, 0.86, 0.66) * (pow(near_sun, 260.0) + 0.10 * pow(near_sun, 24.0));
   return Look(vec3(0.0), 1.0, 0.0, strength * c, 1.0);  // see-through: a sun outside shines in
}
