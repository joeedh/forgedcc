#pragma once

/* What the kit's parts give kit.cc: each registers its types, structs and commands. */
#include "renderkit/renderkit.h"

namespace renderkit::detail {

coredcc::Status registerMaterial(coredcc::Runtime &rt);
coredcc::CollectionAccessor materialsAccessor();

} // namespace renderkit::detail
