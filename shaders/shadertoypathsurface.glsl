// What pathtrace.glsl asks of the scene, for the path traced Shadertoy (exportPathTracedShadertoy in shadertoyexport.cpp).
float marchDistance(vec3 p)
{
   return map(p);
}

// the first turn finds which shape is nearest, the second its material
Surface mapSurface(vec3 p)
{
   surface_world = p;
   float d = 0.0;
   for (int i = 0; i < 2; i++)
   {
      recordSurface(i == 1);
      d = map(p);
   }
   Surface surface = trackedSurface(d);
   recordSurface(false);
   return surface;
}
