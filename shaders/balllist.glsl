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


// A ball list written with surfaces (src/core/skeletonsurface.h) follows each link's 14 values with 15 that say where
// the link lies in its crocheted part.
const int ball_list_surface_stride = 14 + 15;

void ballListSurfaceLink(int list, int i, out vec4 a, out vec4 b)
{
   int k = list + 1 + ball_list_surface_stride * i;
   a = vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2], SOURCE[k + 3]);
   b = vec4(SOURCE[k + 4], SOURCE[k + 5], SOURCE[k + 6], SOURCE[k + 7]);
}

// the link's record: x part, y along at its near ball, z the part's length, w 1 when the part runs from b to a
vec4 ballListSurfacePart(int list, int i)
{
   int k = list + 1 + ball_list_surface_stride * i + 14;
   return vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2], SOURCE[k + 3]);
}

// the axis from near to far as the balls stood, and the seam across it
void ballListSurfaceFrame(int list, int i, out vec3 axis, out vec3 seam)
{
   int k = list + 1 + ball_list_surface_stride * i + 18;
   axis = vec3(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2]);
   seam = vec3(SOURCE[k + 3], SOURCE[k + 4], SOURCE[k + 5]);
}

// x 1 when mirrored, y the link before, z the link after (-1: none), w 1 when the far ball belongs to another part
vec4 ballListSurfaceLinks(int list, int i)
{
   int k = list + 1 + ball_list_surface_stride * i + 24;
   return vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2], SOURCE[k + 3]);
}

// the link whose surface this one continues: itself, or the piece that holds the parent of a bulge
int ballListSurfaceHost(int list, int i)
{
   return int(SOURCE[list + 1 + ball_list_surface_stride * i + 28] + 0.5);
}
