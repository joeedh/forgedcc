# stb_image_write

`stb_image_write.h` v1.16 (2021-07-11), by Sean Barrett: https://github.com/nothings/stb. Public domain
(or MIT; the licence is at the end of the file). Unmodified.

forgedcc uses it for PNG and Radiance `.hdr` output only, in one translation unit compiled with warnings off
(`source/forgedcc/render/output/png.cc`, C2: docs/plans/2026-12-01-c2-offscreen-pbr.md, "Output files").
