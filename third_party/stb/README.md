# stb

Two headers by Sean Barrett: https://github.com/nothings/stb. Public domain (or MIT; the licence is at the end of
each file). Unmodified. Each is used in one translation unit, compiled with warnings off.

- `stb_image_write.h` v1.16 (2021-07-11): PNG and Radiance `.hdr` output only (`source/forgedcc/render/output/png.cc`, C2:
  docs/plans/2026-12-01-c2-offscreen-pbr.md, "Output files").
- `stb_image.h` v2.34 (commit `1da9ade`, 2026-11-19; SHA-256 `dfc2aadd…72e020`): reading PNG, JPEG and BMP from memory only, with
  its allocations counted and limited (`source/forgedcc/render/images/stb_decode.cc`, C4b:
  docs/plans/2026-12-20-c4b-image-textures.md, §3).
