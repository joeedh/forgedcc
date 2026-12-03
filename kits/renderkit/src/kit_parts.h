#pragma once

/* What the kit's parts give kit.cc: each registers its types, structs and commands. */
#include "renderkit/renderkit.h"

namespace renderkit::detail {

coredcc::Status registerMaterial(coredcc::Runtime &rt);
coredcc::Status registerSlot(coredcc::Runtime &rt);
coredcc::CollectionAccessor materialsAccessor();
/** A material block as a datapath pointer; a null one for any other block. */
coredcc::PointerRef materialRef(const coredcc::Library &lib, coredcc::BlockHandle h);

} // namespace renderkit::detail
