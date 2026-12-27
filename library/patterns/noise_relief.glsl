// @node noise_relief
// @name Noise
// @category Patterns
// @order 10
// @param scale float length 2 min=0.05 label="Scale"
// @param detail float count 4 min=1 max=4 label="Detail"

// A soft, even bumpiness: value noise in the layer's space. Scale is the size of one bump in mm; each step of detail
// adds bumps half the size, for cast metal, leather or plaster.

float pattern(SurfaceInfo info)
{
   vec3 p = info.local / scale;
   float sum = 0.0;
   float amplitude = 0.5;
   float total = 0.0;
   for (int i = 0; i < 4; i++)
   {
      if (float(i) >= detail)
      {
         break;
      }
      sum += amplitude * noise(p);
      total += amplitude;
      p = p * 2.03 + vec3(1.7, 9.2, 3.1);
      amplitude *= 0.5;
   }
   return sum / total;
}
