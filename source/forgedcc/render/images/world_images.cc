#include "forgedcc/render/images/world_images.h"

namespace forgedcc::render::images {

using litestl::util::string;
using litestl::util::Vector;

void loadWorldImages(ImageFiles &files, const char *folder, const DecodeLimits &limits, RenderWorld *world,
                     Vector<string> *warnings)
{
  Vector<string> said;
  auto warn = [&](const string &key, const string &text) {
    for (const string &s : said) {
      if (s == key) {
        return;
      }
    }
    said.append(key);
    warnings->append(text);
  };
  for (RenderShader &shader : world->shaders) {
    for (RenderImage &image : shader.images) {
      image.pixels = nullptr;
      image.generation = 0;
      if (image.path.size() == 0) {
        warn(string(), string("An Image Texture node's image was deleted, so it gives magenta."));
      }
      else {
        const coredcc::Result<const LoadedImage *> loaded =
            files.load(image.path.c_str(), folder, ColorSpace(image.colorSpace), limits);
        if (loaded.ok()) {
          image.pixels = &(*loaded)->image;
          image.generation = (*loaded)->generation;
        }
        else {
          warn(image.path, string("The image '") + image.path + "' couldn't be read, so it gives magenta: " +
                               loaded.status().message());
        }
      }
      if (image.flagsAt + 1 < shader.values.size()) {
        shader.values[image.flagsAt] = image.pixels != nullptr ? 1.0f : 0.0f;
        shader.values[image.flagsAt + 1] = image.pixels != nullptr && image.pixels->premultiplied ? 1.0f : 0.0f;
      }
    }
  }
}

} // namespace forgedcc::render::images
