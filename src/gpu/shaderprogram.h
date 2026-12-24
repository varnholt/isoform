#ifndef SHADERPROGRAM_H
#define SHADERPROGRAM_H

#include <string>
#include <string_view>
#include <vector>

/// \brief one linked GL program, either vertex plus fragment or compute. Owns the GL object; movable, not copyable.
class ShaderProgram
{
public:
   ShaderProgram() = default;
   ~ShaderProgram();
   ShaderProgram(const ShaderProgram&) = delete;
   ShaderProgram& operator=(const ShaderProgram&) = delete;
   ShaderProgram(ShaderProgram&& other) noexcept;
   ShaderProgram& operator=(ShaderProgram&& other) noexcept;

   /// \brief compiles and links a vertex and a fragment shader, waiting for the driver (ProgramBuild does not wait).
   /// Each stage is given as several source parts, which the compiler sees one after another (line numbers in the
   /// log are per part when parts use #line).
   /// \return false with the compiler or linker log; the program is then left empty
   bool buildGraphics(const std::vector<std::string_view>& vertex, const std::vector<std::string_view>& fragment, std::string& log);

   /// \brief compiles and links a compute shader from source parts; feedback as for ProgramBuild::startCompute.
   /// \return false with the compiler or linker log; the program is then left empty
   bool buildCompute(const std::vector<std::string_view>& compute, std::string& log, const std::vector<const char*>& feedback = {});

   /// \brief returns true once a build succeeded.
   bool isValid() const;

   /// \brief returns the GL program name, 0 when empty.
   unsigned int id() const;

   /// \brief returns the location of a uniform, -1 when the program does not use it.
   int uniformLocation(const char* name) const;

private:
   friend class ProgramBuild;

   /// \brief takes ownership of a linked GL program.
   explicit ShaderProgram(unsigned int program);

   void release();

   unsigned int _program = 0;
};

#endif  // SHADERPROGRAM_H
