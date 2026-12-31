// The ball list as the Shadertoy export stores it (skeleton::shortLinks): a row holds one ball, the row of the ball
// that its link comes from, and which links hang from it. Row i belongs to link i.
vec4 ballListBall(int list, int row)
{
   int k = list + 1 + 7 * row;
   return vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2], SOURCE[k + 3]);
}

int ballListLinkCount(int list)
{
   return int(SOURCE[list] + 0.5);
}

void ballListLink(int list, int i, out vec4 a, out vec4 b, out vec4 bound)
{
   b = ballListBall(list, i);
   a = ballListBall(list, int(SOURCE[list + 1 + 7 * i + 4] + 0.5));
   bound = vec4(0.5 * (a.xyz + b.xyz), 0.5 * length(b.xyz - a.xyz) + max(a.w, b.w));
}

// the links that hang from the ball at link i's second end: the first one and how many
ivec2 ballListChildren(int list, int i)
{
   int k = list + 1 + 7 * i;
   return ivec2(int(SOURCE[k + 5] + 0.5), int(SOURCE[k + 6] + 0.5));
}
