int ballListLinkCount(int list)
{
   return int(SOURCE[list] + 0.5);
}

void ballListLink(int list, int i, out vec4 a, out vec4 b, out vec4 bound)
{
   int k = list + 1 + 14 * i;
   a = vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2], SOURCE[k + 3]);
   b = vec4(SOURCE[k + 4], SOURCE[k + 5], SOURCE[k + 6], SOURCE[k + 7]);
   bound = vec4(SOURCE[k + 8], SOURCE[k + 9], SOURCE[k + 10], SOURCE[k + 11]);
}

// the links that hang from the ball at link i's second end: the first one and how many
ivec2 ballListChildren(int list, int i)
{
   int k = list + 1 + 14 * i;
   return ivec2(int(SOURCE[k + 12] + 0.5), int(SOURCE[k + 13] + 0.5));
}

