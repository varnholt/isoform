// Sample explicit LOD because ray hits can diverge within a fragment quad.
vec4 imagePlane(sampler2D img, vec2 point, mat2 rotation, vec2 scale, vec2 offset, bool tile)
{
   vec2 uv = (rotation * (point - offset)) * scale + 0.5;
   if (!tile && any(greaterThan(abs(uv - 0.5), vec2(0.5)))) return vec4(0);
   if (!tile)
   {
      vec2 inset = 0.5 / vec2(textureSize(img, 0));
      uv = clamp(uv, inset, 1.0 - inset);
   }
   vec4 c = textureLod(img, uv, 0.0);
   return vec4(c.rgb * c.a, c.a);
}

vec4 mappedImage(sampler2D img, vec3 p, vec3 normal, int plane, float width, float angle, vec2 offset, bool tile)
{
   float a = radians(angle);
   mat2 rot = mat2(cos(a), -sin(a), sin(a), cos(a));
   vec2 size = vec2(textureSize(img, 0));
   vec2 scale = vec2(1.0, -size.x / size.y) / width;
   vec3 w = pow(abs(normalize(normal)), vec3(4.0));
   w /= max(dot(w, vec3(1)), 0.00001);
   vec4 c = vec4(0);
   if (plane == 0 || plane == 1) c += imagePlane(img, p.xz, rot, scale, offset, tile) * (plane == 0 ? w.y : 1.0);
   if (plane == 0 || plane == 2) c += imagePlane(img, p.yz, rot, scale, offset, tile) * (plane == 0 ? w.x : 1.0);
   if (plane == 0 || plane == 3) c += imagePlane(img, p.xy, rot, scale, offset, tile) * (plane == 0 ? w.z : 1.0);
   return vec4(c.rgb / max(c.a, 0.00001), c.a);
}

Look imageLook(Look base, vec3 color, float opacity)
{
   // the picture tints the glow too, so an image over an emissive look reads as a lit display;
   // where the image has no colour (alpha 0) the glow goes dark instead of showing the look's emission
   base.color = mix(base.color, color, opacity);
   base.emission *= color;
   return base;
}
