#ifndef REFERENCEIMAGES_H
#define REFERENCEIMAGES_H

#include <glm/vec2.hpp>
#include <memory>
#include <string>
#include <vector>

class Scene;
struct EditorContext;
struct OrbitCamera;
struct ImageReference;

class ReferenceImages
{
public:
   ~ReferenceImages();
   void controls(EditorContext& context, OrbitCamera& camera, float viewport_aspect);
   void draw(const Scene& scene, const OrbitCamera& camera, glm::vec2 origin, glm::vec2 size);

private:
   struct Texture
   {
      std::shared_ptr<const std::string> bytes;
      unsigned id = 0;
      float aspect = 1;
   };
   const Texture& texture(const ImageReference& ref);
   std::vector<Texture> _textures;
   int _selected = 0;
   int _generation = -1;
   std::string _path;
   std::string _error;
};

#endif
