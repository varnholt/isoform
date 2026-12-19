// @node image
// @name Image Texture
// @category Materials
// @order 40
// @param image_index float scalar 0 min=0 max=7
// @param uv_scale vec2 scalar 0.01 0.01
// @param uv_offset vec2 scalar 0.5 0.5
// @param roughness float scalar 0.62 min=0 max=1
// @param emission float scalar 0 min=0 max=4 label="Emission"
Look material(SurfaceInfo info)
{
   vec4 texel = sampleMaterialImage(int(round(image_index)), info.local.xy * uv_scale + uv_offset);
   return Look(texel.rgb, roughness, 0.0, texel.rgb * emission, 0.0);
}
