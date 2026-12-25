# Renderer pipeline: experiments and test results

Measurements made while the renderer's pipeline was built (2026-12-17 to 2026-12-19), with the methods, so they can be
repeated. The throwaway programs are gone; the ones kept are in `tests/render/experiment_*.cc`.

- **Machine:** Core Ultra 9 386H, 32 GB, RTX 5050 Laptop, usually under load from other sessions. WARP times differ by
  up to a factor of two or more between days, so compare only runs made in turns on one day.
- [Experiments](experiments.md): area light formula, soft shadows, many lights on WARP, shadow bias, program versions
  (experiments 1 to 5), B1 to B11.
- Test tolerances, measured errors, frame times and memory, by stage:
  - [1 to 2b](results-stages-1-2.md): pass list, target pool, readable data, views, back faces.
  - [3a to 3c](results-stage-3.md): AO, faces, outlines, cavity, sharpening, comparing renders.
  - [4a and 4b](results-stage-4.md): groups of casters, point light shadows.
  - [5 and 6a](results-stages-5-6a.md): accumulated frames, light units.
  - [6b to 7](results-stages-6b-7.md): area lights, soft shadows, HDR and transparency, environment shadows.
- [Bounced light, stage 0](results-bounced-light.md): times and errors of light gathered on the CPU (2026-12-25).
- [Claims and pressure test](pressure-test.md).
