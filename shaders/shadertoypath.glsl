const float ENOUGH_PATHS = 2000.0;  // after that the picture no longer changes and the graphics card may rest

// One random path per pixel and frame. rgb: the light of all paths so far, a: how many there were, plus 1 / 4096 for each
// that met metal or a relief first.
void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
   vec4 before = texelFetch(iChannel0, ivec2(fragCoord), 0);
   bool restarts = (iFrame == 0) || (ORBIT_WITH_MOUSE && (iMouse.z > 0.0));
   if (!restarts && (before.a >= ENOUGH_PATHS))
   {
      fragColor = before;
      return;
   }
   PLACE_SCENE
   startPath(uvec2(fragCoord), iFrame, 0u);
   vec3 ro = cameraPosition();
   vec3 forward = normalize(CAMERA_TARGET - ro);
   vec3 right = normalize(cross(forward, vec3(0.0, 0.0, 1.0)));
   vec3 up = cross(right, forward);
   vec2 position = floor(fragCoord) + evenPair(FOR_PIXEL);
   vec2 uv = (2.0 * position - iResolution.xy) / iResolution.y;
   vec3 rd = normalize(uv.x * right + uv.y * up + LENS_ZOOM * forward);
   vec3 in_focus = ro + rd * (FOCUS / dot(rd, forward));
   vec2 opening = evenPair(FOR_LENS);
   float angle = 6.2831853 * opening.x;
   ro += (right * cos(angle) + up * sin(angle)) * sqrt(opening.y) * LENS_RADIUS;
   rd = normalize(in_focus - ro);
   vec3 light = followPath(ro, rd, RAY_LENGTH);
#ifdef SCENE_HAS_SKY
   light = min(light, vec3(u_firefly_limit)) + min(sun_seen, vec3(BRIGHTEST_GLINT));
#else
   light = min(light, vec3(u_firefly_limit));
#endif
   // a broken path (NaN or infinite) is left out instead of spoiling the pixel for good
   bool sound = !any(isnan(light)) && !any(isinf(light));
   vec4 found = sound ? vec4(light, 1.0 + (path_fine ? (1.0 / 4096.0) : 0.0)) : vec4(0.0);
   fragColor = restarts ? found : (before + found);
}
