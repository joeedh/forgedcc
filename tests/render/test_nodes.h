#pragma once

/* Each shader node on the GPU against node_reference.cc (C4 N5): the cases `nodes_*` of forgedcc_network_tests. */

/** Runs case @p which on WARP or the hardware adapter: its failures, or -1 if there's no such case. */
int runNodeCase(const char *which, bool hardware);

/** The Image Texture cases (test_image_nodes.cc), as runNodeCase. */
int runImageNodeCase(const char *which, bool hardware);

/** The UV Map cases (test_uv_nodes.cc), as runNodeCase. */
int runUvNodeCase(const char *which, bool hardware);
