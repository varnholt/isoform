#ifndef TILEPICTURE_H
#define TILEPICTURE_H

#include <imgui.h>

#include "core/iconpicture.h"

/// \brief one picture shown in the icon style chosen in the View menu, drawn for the size it is shown at so its lines
/// stay crisp. Another style or theme only colours it again.
class TilePicture
{
public:
   TilePicture() = default;
   ~TilePicture();
   TilePicture(TilePicture&& other) noexcept;
   TilePicture& operator=(TilePicture&& other) noexcept;
   TilePicture(const TilePicture&) = delete;
   TilePicture& operator=(const TilePicture&) = delete;

   void set(iconpicture::Picture picture);

   /// \brief forgets the picture.
   void clear();

   bool isEmpty() const;

   /// \brief draws it into a square; nothing while it is empty.
   /// \param may_refine false keeps the lines of another size, scaled, when there are any
   /// \return false when it was shown scaled
   bool draw(ImDrawList* target, const ImVec2& min, float side, bool may_refine = true);

private:
   iconpicture::Picture _picture;
   iconpicture::Coverage _coverage;
   iconpicture::Style _style;
   unsigned int _texture = 0;
   int _texture_size = 0;
   bool _changed = false;
};

#endif  // TILEPICTURE_H
