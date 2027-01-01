#ifndef LAYERTABLE_H
#define LAYERTABLE_H

#include <cstddef>
#include <map>
#include <string>
#include <vector>

/// \brief The upper material layers of a Shadertoy's looks as rows of a table that one loop goes through. Written out one
/// by one, every layer brings its own copy of its pattern, and Direct3D takes minutes to build that.
class LayerTable
{
public:
   struct Layer
   {
      std::string mask;      //!< the call of the mask with the point as `info`, its values as literals; empty without a mask
      std::string material;  //!< the call of the material, in the same form
      std::string amount;    //!< a literal
      bool inverted = false;
      bool has_relief = false;  //!< its relief is the one of the look, otherwise it is smooth

      bool operator==(const Layer&) const = default;
   };

   /// \brief adds a look's layers, bottom to top.
   /// \return the number of the first one
   std::size_t add(const std::vector<Layer>& layers);

   bool empty() const;

   /// \brief returns the table and `Look withLayers(Look look)`, which lays the layers that a look function chose with
   /// layers_first and layers_count over its look.
   std::string code() const;

   /// \brief returns the variables a look function sets for withLayers().
   static std::string variables();

private:
   using Kinds = std::map<std::string, int>;  //!< calls with their numbers taken out

   struct Row
   {
      int mask = 0;
      int material = 0;
      Layer layer;
      std::vector<std::string> numbers;  //!< of the mask, then of the material

      bool operator==(const Row&) const = default;
   };

   static int kindOf(Kinds& kinds, const std::string& call, std::vector<std::string>& numbers);
   static std::string choice(const char* type, const char* name, const Kinds& kinds, const char* otherwise);

   Kinds _masks;
   Kinds _materials;
   std::vector<Row> _rows;
};

#endif  // LAYERTABLE_H
