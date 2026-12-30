// @node scratches
// @name Scratches
// @category Masks
// @order 64
// @param amount float scalar 0.4 min=0 max=1
// @param size float length 15 min=0.05 label="Longest"
// @param unevenness float scalar 0.7 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
// @param width float length 0.15 min=0.005 label="Width"
float mask(SurfaceInfo info)
{
   // long, middle and short scratches in every direction, thicker in some places than in others
   vec3 n = normalize(wearShapeNormal());
   float crowd = mix(1.0, 2.0 * wearNoise(wearPoint(info.local, 2.5 * size, seed)), unevenness);
   float share = clamp(2.0 * amount * crowd, 0.0, 1.0);
   // hardly any scratch is quite straight
   vec3 p = info.local + 0.015 * size * unevenness * (noise(wearPoint(info.local, 0.4 * size, seed)) - 0.5);
   float cover = wearScratches(p / size, n, width / size, share, unevenness, seed);
   cover = max(cover, 0.8 * wearScratches(p / (0.5 * size), n, 0.7 * width / (0.5 * size), share, unevenness, seed + 1.0));
   return max(cover, 0.6 * wearScratches(p / (0.22 * size), n, 0.5 * width / (0.22 * size), share, unevenness, seed + 2.0));
}
