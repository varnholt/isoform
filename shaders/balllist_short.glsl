// The ball list as the Shadertoy export stores it (skeleton::shortLinks), four numbers to an entry, which drivers read
// at once: an entry with the number of links, then two for each ball. The first is the ball, the second the row of the
// ball its link comes from, which links hang from it, and the radius of the sphere round the link. Row i belongs to
// link i.
int ballListLinkCount(int list)
{
   return int(ball_rows[list].x + 0.5);
}

void ballListLink(int list, int i, out vec4 a, out vec4 b, out vec4 bound)
{
   int k = list + 1 + 2 * i;
   vec4 link = ball_rows[k + 1];
   b = ball_rows[k];
   a = ball_rows[list + 1 + 2 * int(link.x + 0.5)];
   bound = vec4(0.5 * (a.xyz + b.xyz), link.w);
}

// the links that hang from the ball at link i's second end: the first one and how many
ivec2 ballListChildren(int list, int i)
{
   return ivec2(ball_rows[list + 2 + 2 * i].yz + 0.5);
}
