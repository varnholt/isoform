// @node text
// @name Text
// @category 2D
// @param text text scalar "Isoform" label="Text"
// @param size float length 10 min=0.1 label="Letter height (capitals)"
// @param spacing float scalar 0 min=-0.5 max=2 label="Extra spacing"
// @param align float count 1 choices=Left|Centre|Right label="Alignment"
// Text in the font Inter Bold (SIL OFL 1.1). The capitals of the first line are centred on y = 0; more lines (a new
// line in the text) go down. src/core/textoutline.cpp turns the letters into the line and arc pieces the Outline
// profile measures, all letters in one list: inside is decided by counting crossings, so letters with holes work.
// Spacing and alignment are applied there; the size scales the pieces here, so changing it needs no new pieces.

float sdf2d(vec2 p)
{
   if (pointListPieceCount(text) == 0)
   {
      return 1e9;
   }
   return pointListDistance(text, p / size) * size;
}
