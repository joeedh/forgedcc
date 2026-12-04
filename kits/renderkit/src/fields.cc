#include "fields.h"

#include "coredcc/command/command.h"
#include "coredcc/lib/bag_refs.h"

namespace renderkit::detail {

using namespace coredcc;

namespace {

template <class T> T *at(void *data, size_t offset)
{
  return reinterpret_cast<T *>(static_cast<char *>(data) + offset);
}
template <class T> const T *at(const void *data, size_t offset)
{
  return reinterpret_cast<const T *>(static_cast<const char *>(data) + offset);
}

} // namespace

PropValue fieldValue(const Field &f, const void *data)
{
  switch (f.type) {
    case FieldType::Float:
      return PropValue::ofFloat(*at<float>(data, f.offset));
    case FieldType::Vec3: {
      const float *v = at<float>(data, f.offset);
      return PropValue::ofVec3(v[0], v[1], v[2]);
    }
    case FieldType::Bool:
      return PropValue::ofBool(*at<bool>(data, f.offset));
    case FieldType::Enum:
      return PropValue::ofEnum(*at<int32_t>(data, f.offset));
    case FieldType::String:
      return PropValue::ofString(at<litestl::util::string>(data, f.offset)->c_str());
  }
  return PropValue();
}

void setField(const Field &f, void *data, const PropValue &v)
{
  switch (f.type) {
    case FieldType::Float:
      *at<float>(data, f.offset) = float(v.asFloat());
      break;
    case FieldType::Vec3:
      for (int i = 0; i < 3; i++) {
        at<float>(data, f.offset)[i] = float(v.component(i));
      }
      break;
    case FieldType::Bool:
      *at<bool>(data, f.offset) = v.asBool();
      break;
    case FieldType::Enum:
      *at<int32_t>(data, f.offset) = int32_t(v.asEnum());
      break;
    case FieldType::String:
      *at<litestl::util::string>(data, f.offset) = v.asString();
      break;
  }
}

PropertyBag bagOf(const Fields &fields, const void *data)
{
  PropertyBag bag;
  for (const Field &f : fields) {
    CDCC_CHECK(bag.add(f.def).ok(), "renderkit: a field's def");
    if (data) {
      CDCC_CHECK(bag.set(f.def.apiName().c_str(), fieldValue(f, data)).ok(), "renderkit: a field's value");
    }
  }
  return bag;
}

void writeFields(const Fields &fields, const void *data, BlockWriter &out, const litestl::util::Vector<BlockEntry> &unread)
{
  out.bag(bagOf(fields, data), BagRefs(), std::span<const BlockEntry>(unread.data(), size_t(unread.size())));
}

void readFields(const Fields &fields, void *data, BlockReader &in, litestl::util::Vector<BlockEntry> &unread)
{
  PropertyBag bag = bagOf(fields, nullptr);
  BagRefs refs;
  in.bag(bag, refs, unread);
  for (int i = 0; i < bag.size(); i++) {
    setField(fields[i], data, bag.value(i));
  }
}

void addInputs(const Fields &fields, CommandDef &cmd)
{
  for (const Field &f : fields) {
    PropertyDef d = f.def;
    cmd.input(std::move(d.access(PropAccess::NotRemembered)));
  }
}

void setFromInputs(const Fields &fields, void *data, const PropertyBag &in)
{
  for (const Field &f : fields) {
    setField(f, data, *in.get(f.def.apiName().c_str()));
  }
}

} // namespace renderkit::detail
