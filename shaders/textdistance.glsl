
// the distance to a text, whose pieces lie in a list of points
float textDistance(int text, vec2 x)
{
   return (pointListPieceCount(text) == 0) ? 1e9 : pointListDistance(text, x);
}

