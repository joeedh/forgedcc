/* render.Image and `render.image.open` (C4b stage 1, docs/plans/2026-12-20-c4b-image-textures.md §1). The kit reads no
 * files: a host reads the image when it draws, and reports one it can't read. */
#include "renderkit/renderkit.h"

#include "fields.h"
#include "kit_parts.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <cstddef>
#include <cstring>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kType = TypeId::of(kImageType);
const StructId kStruct = StructId::of(kImageStruct);

detail::Fields imageFields()
{
  using detail::FieldType;
  detail::Fields f;
  f.append({PropertyDef::stringProp("path")
                .subtype(PropSubtype::FilePath)
                .defaultValue(PropValue::ofString(""))
                .uiName("File")
                .description("The image file: PNG, JPEG, BMP or Radiance .hdr. A relative path starts at the folder the "
                             "render is given."),
            FieldType::String, offsetof(Image, path)});
  f.append({PropertyDef::enumProp("colorSpace")
                .item("srgb", int64_t(ImageColorSpace::Srgb), "sRGB", "A color picture, as cameras and paint programs save it.")
                .item("linear", int64_t(ImageColorSpace::Linear), "Linear", "Colors stored without a curve, as in .hdr files.")
                .item("data", int64_t(ImageColorSpace::Data), "Not a Color",
                      "Numbers such as roughness or metallic, used as they are.")
                .defaultValue(PropValue::ofEnum(int64_t(ImageColorSpace::Srgb)))
                .uiName("Color Space")
                .description("What the file's numbers mean. Set it to Not a Color for roughness and other data."),
            FieldType::Enum, offsetof(Image, colorSpace)});
  return f;
}

/* Whether @p path ends in .hdr, in any case. */
bool isHdrPath(const char *path)
{
  const size_t n = strlen(path);
  if (n < 4) {
    return false;
  }
  const char *e = path + n - 4;
  return e[0] == '.' && (e[1] | 32) == 'h' && (e[2] | 32) == 'd' && (e[3] | 32) == 'r';
}

struct ImageProvider {
  void *data(const Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const Datablock &b, RefVisitor &v) const
  {
    if (Image *m = static_cast<Image *>(b.clientData())) {
      for (BlockEntry &e : m->unread) {
        for (RefCell &cell : e.refs) {
          v.visit(cell);
        }
      }
    }
  }
  void destroy(const Datablock &b)
  {
    litestl::alloc::Delete(static_cast<Image *>(b.clientData()));
  }
  Status serialize(const Datablock &b, BlockWriter &out) const
  {
    const Image *m = static_cast<const Image *>(b.clientData());
    detail::writeFields(imageFields(), m, out, m->unread);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    Image *m = litestl::alloc::New<Image>("renderkit::Image");
    in.setData(m);
    detail::readFields(imageFields(), m, in, m->unread);
    return Status();
  }
  Status duplicate(const Datablock &src, BlockCopy &out)
  {
    out.setData(litestl::alloc::New<Image>("renderkit::Image", *static_cast<const Image *>(src.clientData())));
    return Status();
  }
  static lbt::Struct<ImageProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<ImageProvider>("renderkit::ImageProvider", sizeof(ImageProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    return st;
  }
};

/* `render.image.open`: an image block, kept (FakeUser) until it is deleted, so a purge leaves one not used yet. */
struct OpenImage {
  LibraryRef lib;
  CreatedBlocks created;

  Status canRun(Context &ctx) const
  {
    return ctx.library() ? Status() : Status::error(StatusCode::FailedPrecondition, "There is no document open.");
  }
  Status exec(Context &ctx)
  {
    Library &l = *ctx.library();
    lib = l.ref();
    const PropertyBag &in = *ctx.inputs();
    const litestl::util::string path = in.get("path")->asString();
    if (path.size() == 0) {
      return Status::error(StatusCode::InvalidArgument, "render.image.open needs the path of an image file.");
    }
    Image *m = litestl::alloc::New<Image>("renderkit::Image");
    m->path = path;
    const int64_t space = in.get("colorSpace")->asEnum();
    m->colorSpace = space != kFromName      ? int32_t(space)
                    : isHdrPath(path.c_str()) ? int32_t(ImageColorSpace::Linear)
                                              : int32_t(ImageColorSpace::Srgb);
    litestl::util::string name = in.get("name")->asString();
    Result<BlockHandle> h = l.create(kType, name.size() == 0 ? fileName(path).c_str() : name.c_str(), m);
    if (!h.ok()) {
      litestl::alloc::Delete(m);
      return h.status();
    }
    l.setFlag(*h, BlockFlags::FakeUser, true);
    created.add(l, *h);
    return ctx.outputs()->set("image", coredcc::detail::pointerTo(l, *h));
  }
  void undo(Context &ctx)
  {
    created.undo(*ctx.library());
  }
  Status redo(Context &ctx)
  {
    return created.redo(*ctx.library());
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + created.byteSize();
  }
  void discard()
  {
    if (Library *l = lib.get()) {
      created.discard(*l);
    }
  }
  static lbt::Struct<OpenImage> *defineBindings()
  {
    auto *st = new lbt::Struct<OpenImage>("renderkit::OpenImage", sizeof(OpenImage));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }

  /* The command's extra choice of color space: by the file's name. A block never holds it. */
  static constexpr int64_t kFromName = -1;

  /* What follows the last slash, cut to a block name's 63 bytes between characters. */
  static litestl::util::string fileName(const litestl::util::string &path)
  {
    const char *p = path.c_str(), *from = p;
    for (const char *c = p; *c; c++) {
      from = *c == '/' || *c == '\\' ? c + 1 : from;
    }
    char text[64];
    size_t n = strlen(from);
    if (n > 63) {
      n = 63;
      while (n > 0 && (uint8_t(from[n]) & 0xc0) == 0x80) {
        n--;
      }
    }
    memcpy(text, from, n);
    text[n] = '\0';
    return litestl::util::string(n == 0 ? "Image" : text);
  }
};

} // namespace

const Image *imageOf(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == kType && b->state() == BlockState::Live ? static_cast<const Image *>(b->clientData())
                                                                     : nullptr;
}

namespace detail {

Status registerImage(Runtime &rt)
{
  const char *impl = "render.Image#provider";
  CDCC_TRY((registerImpl<BlockProvider, ImageProvider>(rt, impl)));
  Result<Owned<BlockProvider>> p =
      own<BlockProvider>(rt, impl, litestl::alloc::New<ImageProvider>("renderkit::ImageProvider"));
  CDCC_TRY(p.status());
  BlockTypeInfo info;
  info.name = kImageType;
  info.client = ClientId::of(kClient);
  info.dataStruct = kStruct;
  info.payloadVersion = 1;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kImageStruct);
  s.uiName("Image").description("An image file that materials can use. The document keeps the path, not the picture.");
  CDCC_TRY(addNameMember(s));
  const Fields fields = imageFields();
  s.addField(fields[0].def, &Image::path);
  s.addField(fields[1].def, &Image::colorSpace);
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kOpenImageCommand);
  cmd.uiName("Open Image")
      .description("Adds an image file for materials to use. It is kept until you delete it. The file is read when "
                   "something is rendered, so a missing file is reported then.")
      .input(PropertyDef::stringProp("path")
                 .subtype(PropSubtype::FilePath)
                 .uiName("File")
                 .description("PNG, JPEG, BMP or Radiance .hdr.")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::enumProp("colorSpace")
                 .item("fromName", OpenImage::kFromName, "From the File Name", "Linear for .hdr, sRGB for the others.")
                 .item("srgb", int64_t(ImageColorSpace::Srgb), "sRGB", "A color picture.")
                 .item("linear", int64_t(ImageColorSpace::Linear), "Linear", "Colors stored without a curve.")
                 .item("data", int64_t(ImageColorSpace::Data), "Not a Color", "Numbers such as roughness or metallic.")
                 .defaultValue(PropValue::ofEnum(OpenImage::kFromName))
                 .uiName("Color Space")
                 .description("Choose Not a Color for roughness and other data: the file doesn't say which it is.")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::stringProp("name")
                 .defaultValue(PropValue::ofString(""))
                 .uiName("Name")
                 .description("Empty means the file's name.")
                 .access(PropAccess::NotRemembered))
      .output(PropertyDef::pointerProp("image", StructId()).uiName("Image"));
  return addNativeCommand<OpenImage>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
