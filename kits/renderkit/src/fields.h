#pragma once

/* A block's plain values, described once: each is a struct member, a command input and a payload entry. */
#include "coredcc/command/command.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/props/bag.h"
#include "coredcc/props/def.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstddef>

namespace renderkit::detail {

enum class FieldType { Float, Vec3, Bool, Enum, String };

/** A value of type `type` at `offset` in the block's data: float, float[3], bool, int32_t or litestl string. */
struct Field {
  coredcc::PropertyDef def;
  FieldType type;
  size_t offset;
};

using Fields = litestl::util::Vector<Field>;

coredcc::PropValue fieldValue(const Field &f, const void *data);
void setField(const Field &f, void *data, const coredcc::PropValue &v);

/** A bag with every field's def; with `data`, every entry set, so a file says what each value was. */
coredcc::PropertyBag bagOf(const Fields &fields, const void *data);

/** Writes the fields as a bag, with `unread` before them. */
void writeFields(const Fields &fields, const void *data, coredcc::BlockWriter &out,
                 const litestl::util::Vector<coredcc::BlockEntry> &unread);
/** Reads them back; entries no field takes land in `unread`. */
void readFields(const Fields &fields, void *data, coredcc::BlockReader &in,
                litestl::util::Vector<coredcc::BlockEntry> &unread);

/** A command's inputs for the fields: their defs, not remembered (a new block's values are the defaults). */
void addInputs(const Fields &fields, coredcc::CommandDef &cmd);
/** Sets the fields from a command's inputs. */
void setFromInputs(const Fields &fields, void *data, const coredcc::PropertyBag &in);

} // namespace renderkit::detail
