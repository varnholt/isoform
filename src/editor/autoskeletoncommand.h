#ifndef AUTOSKELETONCOMMAND_H
#define AUTOSKELETONCOMMAND_H

class EditorExtensions;

/// \brief Tools > Convert to skeleton (also a toolbar button): fits a Skeleton shape to the selected part or group
/// (core/autoskeleton.h), so it can be posed ball by ball.
namespace autoskeletoncommand
{
/// \brief adds the menu item and its toolbar button.
void addConvertToSkeleton(EditorExtensions& extensions);
}  // namespace autoskeletoncommand

#endif  // AUTOSKELETONCOMMAND_H
