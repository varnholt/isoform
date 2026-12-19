// @node steam_deck_volume
// @name Deck Volume Rocker
// @category Showcase
// @order 1009
// @param plus bool scalar 0 label="Plus sign"
// Volume button for the top edge (6 mm square, 1.25 mm high, engraved - or + 0.31 mm deep).
// Local frame: origin at the button centre on the well floor, x along the edge, y up, z out of the screen.
float vl_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float vl_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   vec2 q = p.xz;
   float d2 = vl_sdRoundBox2(q, vec2(2.95, 2.95), 1.25);
   float body = vl_extrude(d2, p.y, -0.4, 3.62, 0.45);
   vec2 eq = q - vec2(0.25, 0.2);
   float mark = vl_sdRoundBox2(eq, vec2(1.25, 0.25), 0.25);
   if (plus != 0)
   {
      mark = min(mark, vl_sdRoundBox2(eq, vec2(0.25, 1.25), 0.25));
   }
   return max(body, -vl_extrude(mark, p.y, 3.31, 4.5, 0.04));
}
