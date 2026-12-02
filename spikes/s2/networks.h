#pragma once

/** \file
 * S2's stand-in for C4's network compiler: writes Slang modules that import the node library
 * (shaders/nodes.slang) and the PBR module, and shade the analytic scene with the network's
 * output. The generated code follows the node library's rule: every node is evaluated, choices
 * are `select`s, and nothing returns early, so every texture sample is in uniform control flow.
 */

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstdint>

namespace s2 {

struct NetworkSource {
  litestl::util::string name;
  litestl::util::string source;
};

/** The vertex and fragment entry points every network module has. */
inline constexpr const char *kNetworkVertex = "networkVertex";
inline constexpr const char *kNetworkFragment = "networkFragment";

/** Twelve networks of several shapes, from fixed seeds. */
litestl::util::Vector<NetworkSource> generatedNetworks();
/** A condition chooses between a texture sample and a ramp: both evaluated, then `switchColor`. */
NetworkSource conditionalNetwork();
/** Calls every node in the library, so that each one is compiled and validated. */
NetworkSource coverageNetwork();
/**
 * The rule broken on purpose: a texture sample inside an `if` on a per-pixel value. Dawn must
 * reject it; the check is that the rule is needed.
 */
NetworkSource branchingNetwork();

/** @p source with a comment holding @p nonce, so that no compiler cache answers it. */
litestl::util::string withNonce(const litestl::util::string &source, uint64_t nonce);

} // namespace s2
