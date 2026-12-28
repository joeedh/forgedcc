# The kit `render` (C3, docs/plans/2026-12-03-c3-neutral-blocks.md): neutral material, light and camera blocks.
# It needs only coredcc, so another host can load it. Its include root is its own: forgedcc's `source/` and
# UberTopo's headers aren't on it, and tests/renderkit scans its sources for them.
add_library(forgedcc_renderkit STATIC src/kit.cc src/material.cc src/slot.cc src/material_names.cc src/object_shadows.cc src/smooth_normals.cc src/fields.cc src/blocks.cc src/light.cc
  src/look_at.cc src/camera.cc src/network.cc src/nodes.cc src/image.cc)
target_include_directories(forgedcc_renderkit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(forgedcc_renderkit PUBLIC coredcc_scene coredcc_command coredcc_graph)
coredcc_target_flags(forgedcc_renderkit)
