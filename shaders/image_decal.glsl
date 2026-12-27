// Only in scenes with a decal: an image texture laid out by the shape's surface coordinates (projection Surface), after
// shaders/image_mapping.glsl and shaders/surface_coordinates.glsl.
//
// The picture is placed in millimetres on the surface, the way a sticker is: across the row (around) from the front of
// the part and up it (along) from the part's middle. With a Surface Map that is the gizmo's middle for Planar, the
// middle of each side for Box and the front of the gizmo's height for Cylinder. part limits it to one part (one side of
// a Box map, one limb of a Skeleton); -1 puts it on every part.
vec4 decalImage(sampler2D img, SurfaceCoordinates c, float part, float width, float angle, vec2 offset, bool tile)
{
   if ((c.part < 0.0) || ((part >= 0.0) && (abs(c.part - part) > 0.5)))
   {
      return vec4(0.0);
   }
   // seen from outside with the rows running up, around grows to the left (see surfaceAround)
   vec2 point = vec2((0.5 - c.around) * c.ring, c.along - 0.5 * c.part_length);
   float a = radians(angle);
   mat2 rot = mat2(cos(a), -sin(a), sin(a), cos(a));
   vec2 size = vec2(textureSize(img, 0));
   vec2 scale = vec2(1.0, -size.x / size.y) / width;
   vec4 color = imagePlane(img, point, rot, scale, offset, tile);
   return vec4(color.rgb / max(color.a, 0.00001), color.a);
}
