#ifndef PROGRAMBINARYCACHE_H
#define PROGRAMBINARYCACHE_H

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

/// \brief keeps linked GL programs on disk so a later start skips the shader compile.
///
/// The driver keeps its own shader cache, but per executable: every new or updated Isoform compiled every program
/// from scratch, which made the first start several times slower than the next. This cache is keyed by the shader
/// sources and the driver, so it survives an update and is dropped by a driver update. A binary the driver rejects
/// is ignored and the program is built from source as before. Off until open() is called; never used on the OpenGL
/// 4.1 path or in a browser.
namespace programbinarycache
{
/// \brief identifies one program: its stages and their source parts. Empty when the cache is off.
struct Key
{
   std::uint64_t first = 0;
   std::uint64_t second = 0;

   bool isEmpty() const;
};

/// \brief returns the user's own cache folder for programs (never the program folder, which may be read-only), or
/// an empty path when there is none
std::filesystem::path userFolder();

/// \brief turns the cache on with folder as its home; needs a current context and loads the GL functions if needed. The folder is created
/// when needed; an empty folder leaves the cache off, and a folder that cannot be written only means nothing is kept.
void open(const std::filesystem::path& folder);

/// \brief returns true when the cache is on and held no program when it was opened: the first start on this computer,
/// when every program is built from its source and the graphics driver has nothing of its own kept either
bool startedEmpty();

/// \brief starts a key; returns an empty key when the cache is off
Key start();

/// \brief adds one stage's type and source parts to key
void addStage(Key& key, unsigned int type, const std::vector<std::string_view>& parts);

/// \brief adds the names of captured vertex outputs to key
void addFeedback(Key& key, const std::vector<const char*>& feedback);

/// \brief returns a linked program restored from a kept binary, or 0 when there is none or the driver rejects it
unsigned int load(const Key& key);

/// \brief asks the driver to keep the binary of program retrievable; call before linking
void prepare(const Key& key, unsigned int program);

/// \brief keeps the binary of the linked program under key
void store(const Key& key, unsigned int program);
}  // namespace programbinarycache

#endif  // PROGRAMBINARYCACHE_H
