#pragma once

/** \file
 * What the headless mode and `rowsOf` ask about the types of nodes in graphs, which C++ plugins can bring, change and take
 * away while a document is open (docs/plans/2026-12-31-plugin-graph-nodes.md). None of these runs a graph, so they can be
 * called when a node of a plugin crashes. They can't be called from a model slot (hostGate, Read).
 */

#include "coredcc/api/context.h"
#include "coredcc/bind/facades.h"

#include "litestl/util/string.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

/**
 * `forgedcc::nodeTypeInfo`: what a node of the type @p type has, as a JSON object:
 * - `type`, the node type's name;
 * - `inputs` and `params`, each with what coredcc's catalog says of a command's input (writePropertyMeta): `name`, `default`,
 *   `items` of an enum, `item` of a list;
 * - `outputs`, each with its `name`;
 * - of an input or output, `type`: the socket type, such as `float` or `proc.shape`. Of a parameter, `kind`: what a property is
 *   called, such as `Float`, `Enum` or `List`;
 * - `optional`, true, of an input of a procedural node that may stay empty.
 *
 * NotFound for a type that isn't registered.
 */
coredcc::script::StringResult nodeTypeInfo(coredcc::Context &ctx, const litestl::util::string &type);

/**
 * `forgedcc::missingNodeTypes`: the types of nodes in the document's graphs that aren't registered, as a JSON list in the order
 * they are found. An item has `type`, `nodes` (how many have it) and `graphs` (the names of up to 10 graphs with one).
 */
coredcc::script::StringResult missingNodeTypes(coredcc::Context &ctx);

/** `forgedcc::nodeTypesStamp`: a text that changes whenever a node type is registered, replaced or removed. */
coredcc::script::StringResult nodeTypesStamp(coredcc::Context &ctx);

void addNodeTypeBindings(litestl::binding::BindingManager *mgr);

} // namespace forgedcc
