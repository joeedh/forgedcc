#pragma once

#include <string>

namespace forgedcc::render::gather {

/** Prints how exact gathered light is, against what is known and against long path tracing: for the rooms whose names
 * have @p part in them (all, and a box of known light, if it is empty) and the settings named in @p settings, parted by
 * commas. @p share multiplies the paths of the reference, which is made for every @p every-th point. False if the box of known light is wrong. */
bool runChecks(int threads, const std::string &part, const std::string &settings, double share, int every);

} // namespace forgedcc::render::gather
