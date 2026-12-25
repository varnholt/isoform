void poseLink(int k, vec3 a, float ra, vec3 b, float rb)
{
   point_lists[k] = a.x;
   point_lists[k + 1] = a.y;
   point_lists[k + 2] = a.z;
   point_lists[k + 3] = ra;
   point_lists[k + 4] = b.x;
   point_lists[k + 5] = b.y;
   point_lists[k + 6] = b.z;
   point_lists[k + 7] = rb;
   vec3 centre = 0.5 * (a + b);
   point_lists[k + 8] = centre.x;
   point_lists[k + 9] = centre.y;
   point_lists[k + 10] = centre.z;
   point_lists[k + 11] = 0.5 * length(b - a) + max(ra, rb);
}

