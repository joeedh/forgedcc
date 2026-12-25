#pragma once

namespace forgedcc::render::gather {

/** Prints how exact gathered light is, against what is known and against long path tracing. False if the box of known
 * light is wrong. */
bool runChecks(int threads);

} // namespace forgedcc::render::gather
