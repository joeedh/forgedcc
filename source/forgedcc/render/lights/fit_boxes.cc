#include "forgedcc/render/lights/fit_boxes.h"

#include "forgedcc/render/shadow.h"

namespace forgedcc::render {

namespace {

/* The distance of the nearest corner of @p box, relative to the camera's origin, along the view direction. */
double nearestCorner(const ViewMatrices &v, const Bounds3d &box)
{
  double d = -v.view.at(2, 3);
  for (int k = 0; k < 3; k++) {
    const double along = -v.view.at(2, k);
    d += along * (along > 0.0 ? box.min[k] : box.max[k]);
  }
  return d;
}

} // namespace

FitBoxes fitBoxesOf(const RenderWorld &world, const ViewMatrices &v)
{
  FitBoxes all;
  all.boxes.reserve_exact(world.objects.size());
  const MeshIndex index(world);
  for (uint32_t i = 0; i < uint32_t(world.objects.size()); i++) {
    const RenderObject &o = world.objects[int(i)];
    if (!o.visible) {
      continue;
    }
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.mesh == nullptr || p.mesh->indices.size() == 0) {
        return;
      }
      const Bounds3d b = p.bounds();
      FitBox f;
      f.box.min = b.min - v.origin;
      f.box.max = b.max - v.origin;
      f.mesh = p.mesh;
      f.object = i;
      f.clump = p.clump != nullptr;
      f.casts = o.castsShadows;
      f.inView = boundsInView(v, b);
      if (f.inView) {
        all.receivers.add(b.min);
        all.receivers.add(b.max);
        all.nearestBox = std::fmin(all.nearestBox, nearestCorner(v, f.box));
      }
      all.boxes.append(f);
    });
  }
  return all;
}

} // namespace forgedcc::render
