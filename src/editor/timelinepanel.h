#ifndef TIMELINEPANEL_H
#define TIMELINEPANEL_H

class EditorExtensions;

/// \brief the Timeline panel below the viewport: play, scrub and set keys, like the time slider of 3ds Max.
///
/// The scene holds the values of the time the timeline shows: moving the time sets every animated value from its
/// keys, without an undo step. Changing a value and pressing Set key keys it at that time; without a key the change
/// is lost when the time moves, as in 3ds Max with Auto Key off.
namespace timelinepanel
{
/// \brief adds the Timeline panel to the bottom of the editor.
void addTimelinePanel(EditorExtensions& extensions);
}  // namespace timelinepanel

#endif  // TIMELINEPANEL_H
