// @node pattern_displacement
// @name Pattern Displacement
// @category Surface
// @icon noise
// @param strength float length 1.5 label="Strength"
// @param detail float length 1 min=0.05 label="Smallest detail"

// Moves the surface out by a pattern (a node from the Patterns library, picked in this modifier, the same ones a
// material layer's bump uses), as the Displacement slot in 3ds Max does: where the pattern is 1 the surface comes out
// by strength, where it is 0 it stays. A negative strength pushes it in. Unlike a bump this changes the shape, so
// the relief shows on the outline and casts real shadows. The pattern is read in the object's own space; it gets no
// surface direction, so patterns that follow one lie flat here, but it does get how the shape is built
// (SurfaceCoordinates), so rows of stitches follow the shape as the bump's do.
//
// A pattern can change faster than one millimetre per millimetre, which would let rays step through the surface. Near
// the surface the result is divided by how steep the pattern can be: strength over the smallest detail, the shortest
// distance in which the pattern goes from 0 to 1. A smaller detail is safer and slower. Further away than twice the
// strength the pattern cannot reach, it is not read, and the plain distance less the strength is used.

bool near(float d)
{
   return abs(d) <= 2.0 * abs(strength);
}

float adjust(float d, vec3 p, float height)
{
   float reach = abs(strength);
   if (abs(d) > 2.0 * reach)
   {
      // too far for the pattern to matter: a safe bound
      return d - sign(d) * reach;
   }
   float lipschitz = 1.0 + reach / max(detail, 0.05);
   return (d - strength * height) / lipschitz;
}
