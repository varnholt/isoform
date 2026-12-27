// Only in scenes where a Surface Map fixes parts by hand (NodeInstance::part_fixes): the generator adds this after
// shaders/surface_coordinates.glsl, so scenes without fixes keep exactly the code they had before.

// one part's fix on the coordinates the map gives; other parts pass through. The flags are 0 or 1, the turn radians.
SurfaceCoordinates surfaceFixPart(SurfaceCoordinates c, float part, float from_other_end, float reversed, float seam_turn)
{
   if (abs(c.part - part) > 0.5)
   {
      return c;
   }
   if (from_other_end > 0.5)
   {
      // seen from the other end the rows also go round the other way, so the pattern is not mirrored
      c.along = c.part_length - c.along;
      c.ring_growth = -c.ring_growth;
      c.around = 1.0 - c.around;
   }
   if (reversed > 0.5)
   {
      c.around = 1.0 - c.around;
   }
   c.around = fract(c.around + seam_turn / surface_tau);
   return c;
}
