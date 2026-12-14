#pragma once

/* Each shader node on the GPU against node_reference.cc (C4 N5): the cases `nodes_*` of forgedcc_network_tests. */

/** Runs case @p which on WARP or the hardware adapter: its failures, or -1 if there's no such case. */
int runNodeCase(const char *which, bool hardware);
