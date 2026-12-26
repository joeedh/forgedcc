#include "forgedcc/host/materials.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/bind/foreign_command.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/render_geometry.h"
#include "coredcc/scene/render_instances.h"

#include "litestl/binding/manager.h"
#include "litestl/util/alloc.h"
#include "litestl/util/map.h"

#include <string_view>

namespace forgedcc {

using coredcc::BlockHandle;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;
namespace lbt = litestl::binding::types;

namespace {

std::string_view viewOf(const string &s)
{
  return std::string_view(s.c_str(), size_t(s.size()));
}

const char *stepName(renderkit::MaterialFrom from)
{
  switch (from) {
    case renderkit::MaterialFrom::ObjectPair:
      return "objectPair";
    case renderkit::MaterialFrom::DataPair:
      return "dataPair";
    case renderkit::MaterialFrom::Name:
      return "name";
    case renderkit::MaterialFrom::Object:
      return "object";
    case renderkit::MaterialFrom::Data:
      return "data";
    case renderkit::MaterialFrom::None:
      break;
  }
  return "none";
}

/* The object that @p text points to, and its data block, which may be null. */
Status objectAt(coredcc::Context &ctx, const string &text, BlockHandle *object, BlockHandle *data)
{
  const coredcc::Library &lib = *ctx.library();
  const coredcc::Result<coredcc::StableRef> ref = coredcc::parseRef(ctx.runtime(), viewOf(text));
  CDCC_TRY(ref.status());
  *object = lib.find(ref->owner.block);
  const coredcc::Transformable t = lib.query<coredcc::Transformable>(*object);
  if (!t) {
    return Status::error(StatusCode::NotFound, (string("objectMaterials: '") + text + "' isn't an object of the document").c_str());
  }
  coredcc::ObjectInfo info;
  coredcc::ChannelBlock channels;
  t.read(info, channels);
  *data = lib.find(info.data);
  return ctx.runtime().hasStickyError() ? ctx.runtime().takeStickyError() : Status();
}

/* What a block's list of copies says, read once in a call however many objects have the block. */
struct Copies {
  double count = -1.0;
  Vector<string> materials;
  string error;
};

Copies readCopies(coredcc::Runtime &rt, const coredcc::RenderInstances &instances)
{
  Copies out;
  coredcc::InstanceList list;
  Status read = instances.readInstances(list);
  if (rt.hasStickyError()) {
    read = rt.takeStickyError();
  }
  if (!read.ok()) {
    out.error = read.message();
    return out;
  }
  out.count = double(list.count());
  out.materials = std::move(list.materials);
  return out;
}

} // namespace

const ObjectMaterials::Entry &ObjectMaterials::at(int i) const
{
  static const Entry none;
  return i >= 0 && i < count() ? objects[i] : none;
}
string ObjectMaterials::error(int i) const
{
  return at(i).error;
}
Vector<string> ObjectMaterials::names(int i) const
{
  return at(i).names;
}
Vector<string> ObjectMaterials::materials(int i) const
{
  return at(i).materials;
}
Vector<string> ObjectMaterials::from(int i) const
{
  return at(i).from;
}
Vector<int> ObjectMaterials::several(int i) const
{
  return at(i).several;
}
double ObjectMaterials::instances(int i) const
{
  return at(i).instances;
}

ObjectMaterials objectMaterials(Host &h, const Vector<string> &objects)
{
  ObjectMaterials out;
  coredcc::Context &ctx = h.context();
  const auto fail = [&out](Status s) {
    out.objects.clear();
    out.status = std::move(s);
    return std::move(out);
  };
  if (Status open = coredcc::script::hostGate(ctx, "forgedcc::objectMaterials", coredcc::script::HostGate::Read); !open.ok()) {
    return fail(std::move(open));
  }
  /* One pending now is no object's. */
  if (ctx.runtime().hasStickyError()) {
    return fail(ctx.runtime().takeStickyError());
  }
  const coredcc::Library &lib = *ctx.library();
  const renderkit::MaterialsByName byName(lib);
  const uint64_t epoch = lib.epoch();
  litestl::util::Map<uint64_t, Copies> lists;
  for (const string &text : objects) {
    BlockHandle object, data;
    if (Status found = objectAt(ctx, text, &object, &data); !found.ok()) {
      return fail(std::move(found));
    }
    ObjectMaterials::Entry entry;
    coredcc::MaterialNames stated;
    if (const coredcc::GeometryOwner owner = coredcc::geometryOwner(lib, object)) {
      if (const Status named = coredcc::geometryMaterialNames(ctx.runtime(), owner.geometry, stated); !named.ok()) {
        entry.error = named.message();
      }
    }
    if (lib.epoch() != epoch) {
      return fail(Status::error(StatusCode::FailedPrecondition,
                                (string("The script of object '") + text +
                                 "' changed the document while naming its materials. renderGeometry must only read.")
                                    .c_str()));
    }
    Vector<string> names = stated.names();
    if (const coredcc::InstanceOwner owner = coredcc::instanceOwner(lib, object)) {
      const uint64_t key = owner.block.computeHash();
      if (lists.lookup_ptr(key) == nullptr) {
        lists.insert(key, readCopies(ctx.runtime(), owner.instances));
      }
      const Copies &copies = *lists.lookup_ptr(key);
      entry.instances = copies.count;
      entry.error = entry.error.size() > 0 ? entry.error : copies.error;
      for (const string &name : copies.materials) {
        names.append(name);
      }
    }
    litestl::util::Map<string, int> had;
    for (const string &name : names) {
      if (name.size() == 0 || had.lookup_ptr(name) != nullptr) {
        continue;
      }
      had.insert(name, 0);
      const renderkit::FoundMaterial found = renderkit::materialForName(lib, object, data, viewOf(name), byName);
      string material;
      if (found.material) {
        const coredcc::PropValue pointer = coredcc::detail::pointerTo(lib, found.material);
        const coredcc::StableRef *ref = pointer.tryPointer();
        if (ref == nullptr) {
          return fail(Status::error(StatusCode::NotFound,
                                    (string("objectMaterials: no reference can be made to the material that '") + name +
                                     "' means on '" + text + "'")
                                        .c_str()));
        }
        material = string(coredcc::formatRef(ctx.runtime(), *ref).c_str());
      }
      entry.names.append(name);
      entry.materials.append(std::move(material));
      entry.from.append(string(stepName(found.from)));
      entry.several.append(found.several ? 1 : 0);
    }
    out.objects.append(std::move(entry));
  }
  return out;
}

const lbt::Struct<ObjectMaterials> *ObjectMaterials::defineBindings()
{
  static lbt::Struct<ObjectMaterials> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new lbt::Struct<ObjectMaterials>("forgedcc::ObjectMaterials", sizeof(ObjectMaterials));
    BIND_STRUCT_COPY_CONSTRUCTOR(st);
    BIND_STRUCT_MEMBER(st, status);
    BIND_STRUCT_METHOD(st, count, MARGS());
    BIND_STRUCT_METHOD(st, error, MARGS("i"));
    BIND_STRUCT_METHOD(st, names, MARGS("i"));
    BIND_STRUCT_METHOD(st, materials, MARGS("i"));
    BIND_STRUCT_METHOD(st, from, MARGS("i"));
    BIND_STRUCT_METHOD(st, several, MARGS("i"));
    BIND_STRUCT_METHOD(st, instances, MARGS("i"));
  }
  return st;
}

void addMaterialBindings(litestl::binding::BindingManager *mgr)
{
  mgr->add(litestl::binding::Bind<ObjectMaterials>());
  BIND_FUNCTION(mgr, "forgedcc::objectMaterials", forgedcc::objectMaterials, MARGS("h", "objects"));
}

} // namespace forgedcc
