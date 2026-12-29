// @node rock_layers
// @name Rock Layers
// @category Rock
// @icon rock_layers
// @param thickness float length 9 min=0.05 label="Thickness"
// @param depth float scalar 0.5 min=0 max=2 label="Step depth"
// @param broken float scalar 0.6 min=0 max=1 label="Broken ledges"
// @param unevenness float scalar 0.5 min=0 max=1 label="Unevenness"
// @param wear float scalar 0.3 min=0 max=1 label="Worn edges"
// @param tilt float angle 8 min=-90 max=90 label="Tilt"
// @param direction float angle 30 min=-180 max=180 label="Tilt direction"
// @param seed float count 0 min=0 max=9999 label="Seed"

// Splits the shape into layers of unequal thickness, like sandstone or slate: some layers stand out, others have worn
// back, and dark joints run between them. It only takes material away. Step depth is how far a layer can sit back, as
// a part of the thickness; broken ledges makes that differ along each layer, as if blocks had fallen off. Tilt leans the
// layers, unevenness makes them wavy. The Rock Bands mask colours the same layers when it has the same values.

float adjust(float d, vec3 p)
{
   float reach = depth * (0.5 + 0.7 * broken) + 0.1;
   float core = reach + 0.15;
   if (d > core * thickness)
   {
      return d;
   }
   if (d < -core * thickness)
   {
      return d + core * thickness;
   }
   // from here on lengths are in layer thicknesses
   float outside = d / thickness;
   vec3 q = p / thickness;
   float height = rockLayerHeight(p, thickness, rockLayerAxis(tilt, direction), unevenness, seed);
   float middle = rockCell(height, rock_layer_spread, seed).x;
   // thin sheets within each layer: fine lines along the broken edges
   float sheets = 0.05 * (1.0 + rockNoise(vec3(4.0 * height, 0.13 * q.xy), seed + 23.0));
   float rounding = 0.35 * wear;
   float solid = outside + core;
   for (float i = middle - 1.0; i < middle + 1.5; i += 1.0)
   {
      float bottom = rockBorder(i, rock_layer_spread, seed);
      float top = rockBorder(i + 1.0, rock_layer_spread, seed);
      vec3 layer = rockHash(vec3(i, 3.0, 71.0), seed);
      // some joints are open, others closed
      float joint = 0.12 * (layer.y - 0.5);
      float slab = max(bottom - height, height - top) + joint;
      float setback = 0.5 * depth * layer.x * layer.x;
      if (broken > 0.0)
      {
         float block = rockFacets(vec3(q.xy, q.z) / 3.0 + 31.0 * layer, 0.5 * wear, seed + 5.0).x;
         setback += 0.7 * depth * broken * max(block - 0.35, 0.0) / 0.65;
      }
      solid = min(solid, rockSmoothMax(slab, outside + setback + sheets, rounding));
   }
   // the layers beyond these three are not computed, so a step must not go further than to them
   float next = min(height - rockBorder(middle - 1.0, rock_layer_spread, seed), rockBorder(middle + 2.0, rock_layer_spread, seed) - height);
   solid = min(solid, next - 0.06);
   float height_slope = 1.0 + 0.8 * unevenness * rock_noise_slope / 5.0;
   float setback_slope = 1.0 + 0.7 * depth * broken * rock_facets_slope / (3.0 * 0.65) + 0.05 * rock_noise_slope * (4.0 * height_slope + 0.13);
   // nothing is added, so the plain distance is always a safe step as well
   return max(d, thickness * solid / max(height_slope, setback_slope));
}
