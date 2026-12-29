#ifndef GEARTRAIN_H
#define GEARTRAIN_H

#include <optional>
#include <string>
#include <vector>

#include "core/escapement.h"

class NodeLibrary;
class Scene;
struct SceneObject;

/// \brief how one object is turned by another.
enum class DriveKind
{
   None,
   Mesh,        //!< a gear whose teeth run in the driver's teeth: it turns the other way, faster or slower by the tooth counts
   Axle,        //!< anything fixed to the driver's axle: it turns with the driver
   Clock,       //!< the time of day turns it, like a clock hand; it needs no driver and can drive others
   Escapement,  //!< an anchor that rocks on an escape wheel and lets it, with its whole train, through in ticks
   Swing,       //!< a balance wheel or anything else an anchor swings to and fro; it stays where it is
};

/// \brief the name of a drive kind in scene files, the command line and the MCP tools, and back.
const char* driveKindName(DriveKind kind);
std::optional<DriveKind> driveKindFromName(const std::string& name);

/// \brief the relation of a driven object to its driver. Place and turn of the driven object follow from it, so a train
/// stays right when a tooth count, a size or a place in it changes.
struct Drive
{
   DriveKind kind = DriveKind::None;
   int driver_id = 0;
   float angle_degrees = 0.0f;  //!< Mesh: where round the driver the gear sits; Axle: how the object points while the first wheel is at 0
   float offset = 0.0f;         //!< millimetres along the driver's axle
   bool flipped = false;        //!< the object faces the other way along the axle
   float period_seconds = 3600.0f;  //!< Clock: the time of one turn; clockwise seen from the end of the axle, or flipped
   float ticks_per_second = 0.0f;   //!< Clock: how often it steps on; 0 moves evenly
   float swing_degrees = 200.0f;    //!< Swing: how far it swings to each side
   bool placed_by_hand = false;     //!< not saved: the object was moved, so the next settle() reads the numbers above from it

   bool operator==(const Drive&) const = default;
};

/// \brief true when another object drives this one, so its place and turn follow from it.
bool hasDriver(const Drive& drive);

/// \brief true when the driver also decides where the object stands.
bool isPlacedByDriver(const Drive& drive);

/// \brief trains of gears and axles: which object turns which, and by how much.
///
/// Every object turns about its own Z axis by its transform's turn. A driven object takes its turn from its driver, and
/// the driver may be driven itself; the first object of the chain is the one to turn or to animate.
namespace geartrain
{
struct GearSize
{
   int teeth = 0;
   float module = 0.0f;  //!< millimetres in the object's own space
};

/// \brief the turn of an object from the turn of the first driver of its chain, in degrees.
struct TurnLaw
{
   int root_id = 0;
   double ratio = 1.0;  //!< degrees per degree of the first driver; negative: the other way round
   double offset_degrees = 0.0;
   double swing_degrees = 0.0;  //!< how far the ticks of the train swing it to each side
   bool snaps = false;          //!< it swings as the anchor does (escapement::swing)
};

/// \brief returns the teeth and module of a shape that has the parameters "teeth" and "gear_module", or nothing.
std::optional<GearSize> gearSize(const SceneObject& object, const NodeLibrary& library);

/// \brief returns an empty text when the object can be driven this way, else what is wrong.
std::string check(const Scene& scene, const NodeLibrary& library, int id, const Drive& drive);

/// \brief lets one object drive another and settles the train; drive.placed_by_hand puts it at the driver from where it
/// stands now. A drive of kind None sets the object free where it is.
/// \return an empty text, or what is wrong (the scene stays as it is then)
std::string connect(Scene& scene, const NodeLibrary& library, int id, const Drive& drive);

/// \brief copies an object next to its original and lets the original drive the copy.
/// \return the id of the copy, or 0 when that makes no sense for the object
int addDrivenCopy(Scene& scene, const NodeLibrary& library, int id, DriveKind kind);

/// \brief says in words how a driven object turns against its driver, e.g. "turns 3 times faster than Gear 1, the other way".
std::string describe(const Scene& scene, const NodeLibrary& library, int id);

/// \brief places every driven object at its driver and turns it; a meshing gear also takes the driver's module.
/// Relations that make no sense any more, e.g. because the driver is gone, are dropped.
/// \return true when anything changed
bool settle(Scene& scene, const NodeLibrary& library);

/// \brief true when the time of day turns any object.
bool hasClock(const Scene& scene);

/// \brief true when the objects that follow the clock would visibly move to show this time, in seconds since midnight.
bool clockMoved(const Scene& scene, double seconds);

/// \brief turns the objects that follow the clock to a time of day, in seconds since midnight, and then the trains.
void showTime(Scene& scene, const NodeLibrary& library, double seconds);

/// \brief returns the seconds since midnight, local time, on this computer.
double secondsSinceMidnight();

/// \brief returns the ids of all objects that something else turns, the clock included.
std::vector<int> turnedByOthers(const Scene& scene);

/// \brief returns how a driven object turns, or nothing when nothing drives it.
std::optional<TurnLaw> turnLaw(const Scene& scene, const NodeLibrary& library, int id);

/// \brief returns how any object turns: like turnLaw, or after itself when nothing drives it.
TurnLaw turnOf(const Scene& scene, const NodeLibrary& library, int id);

/// \brief returns the ticks of the train of a first wheel, or nothing when it has no escapement and runs evenly.
std::optional<escapement::Ticking> tickingOf(const Scene& scene, const NodeLibrary& library, int root_id);

/// \brief true for a shape that is wound by its driver instead of turned, such as a hairspring.
bool isWound(const SceneObject& object, const NodeLibrary& library);
}  // namespace geartrain

#endif  // GEARTRAIN_H
