#pragma once

/* Pictures drawn with the results kept on disk (gpu/disk_cache.h), run by forgedcc_render_tests. */

namespace rtest {

/** The case, for the usage line. */
constexpr const char *kCachedCases = "cached_frames";

/** Runs case @p which; false if it isn't one of these. It makes devices of its own. */
bool runCachedCase(const char *which, bool hardware);

} // namespace rtest
