/* The cut view's pictures for people (cut_view/parts.h, drawPictures). */
#include "parts.h"

namespace cutview {

void drawPictures(const char *dir)
{
  const std::string at = std::string(dir) + "/", end = "_forgedcc_forgedcc-1_2026-12-20.png";
  std::vector<Part> parts = {tray("Case", {-1.2, -0.8, 0}, {1.2, 0.8, 0.9}, 0.12),
                             box("Lid", {-1.2, -0.8, 0.9}, {1.2, 0.8, 1.05}),
                             box("Board", {-0.8, -0.5, 0.12}, {0.7, 0.5, 0.2}),
                             box("Chip", {-0.3, -0.25, 0.2}, {0.2, 0.25, 0.32})};
  {
    Host h;
    if (!addAll(h, parts) || !paint(h, "Case", 0.35, 0.42, 0.5) || !paint(h, "Lid", 0.6, 0.6, 0.55) ||
        !paint(h, "Board", 0.05, 0.35, 0.12) || !paint(h, "Chip", 0.08, 0.08, 0.1))
    {
      return;
    }
    RenderSettings s;
    s.width = 800;
    s.height = 600;
    checkOk(s.usePreset("inspect"), "usePreset");
    s.displayPath = (at + "box-whole" + end).c_str();
    printWarnings("whole", draw(h, s, "whole"));
    checkOk(s.cutAt("front", 0.0), "cutAt");
    s.displayPath = (at + "box-cut-inspect" + end).c_str();
    const RenderResult cut = draw(h, s, "cut, inspect");
    printWarnings("cut", cut);
    for (const auto &l : cut.cutAreas()) {
      printf("cut area: %s\n", l.c_str());
    }
    s.cut.colorFrom = "object";
    s.displayPath = (at + "cut-color-object" + end).c_str();
    draw(h, s, "colors of the objects");
    RenderSettings t;
    t.width = 800;
    t.height = 600;
    checkOk(t.usePreset("studio"), "usePreset");
    t.accumulate = 64;
    /* From the front, so that it shines into the opened case. */
    t.sunDirection = double3(0.45, 0.8, -0.65);
    t.sunIntensity = 2.0;
    t.sunShadowed = true;
    t.environmentColor = double3(0.75, 0.85, 1.0);
    t.environmentIntensity = 0.9;
    checkOk(t.cutAt("front", 0.0), "cutAt");
    t.displayPath = (at + "box-cut-studio" + end).c_str();
    printWarnings("studio", draw(h, t, "cut, studio"));
  }
  {
    /* The fault of mirrored objects, uncut: the second tray has a scale of -1 in x. */
    Host h;
    Part plain = tray("Plain", {-1, -0.8, 0}, {1, 0.8, 0.9}, 0.12),
         mirrored = tray("Mirrored", {-1, -0.8, 0}, {1, 0.8, 0.9}, 0.12);
    plain.move = double3(-1.3, 0, 0), mirrored.move = double3(1.3, 0, 0);
    mirrored.scale = double3(-1, 1, 1);
    if (!add(h, plain) || !add(h, mirrored)) {
      return;
    }
    RenderSettings s;
    s.width = 800;
    s.height = 400;
    checkOk(s.usePreset("inspect"), "usePreset");
    s.displayPath = (at + "mirrored-uncut" + end).c_str();
    draw(h, s, "mirrored");
  }
  Host h;
  if (!add(h, box("Pin", {-0.35, -0.35, 0.3}, {0.35, 0.35, 1.6})) ||
      !add(h, tray("Socket", {-1, -0.8, 0}, {1, 0.8, 1.0}, 0.45)))
  {
    return;
  }
  RenderSettings s;
  s.width = 800;
  s.height = 600;
  checkOk(s.usePreset("inspect"), "usePreset");
  checkOk(s.cutAt("front", 0.0), "cutAt");
  s.displayPath = (at + "overlap" + end).c_str();
  const RenderResult r = draw(h, s, "overlap");
  printWarnings("overlap", r);
  for (const auto &l : r.overlaps()) {
    printf("overlap: %s\n", l.c_str());
  }
}

} // namespace cutview
