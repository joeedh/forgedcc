/* Writes the area lights' table, source/forgedcc/render/data/ggx_area_64.bin (docs/building.md, "The area lights'
 * table"). Run it again when the lobe in render/shaders/brdf.slang changes:
 *
 *   forgedcc_fit_ltc <file> [threads, 2]     fits the table and writes it
 *   forgedcc_fit_ltc compare <a> <b>         says how far two tables are apart
 *
 * The file is 64 × 64 texels, row by row, of four half floats each: the lobe's two widths, its skew, and its angle
 * past the mirror direction (fit.h). A row has one NoV, with √(1 − NoV) = y / 63; a column's roughness is x / 63. */
#include "fit.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc::ltc;

namespace {

bool read(const char *path, std::vector<uint16_t> *out)
{
  out->assign(kTableSize * kTableSize * 4 + 1, 0);
  FILE *f = fopen(path, "rb");
  const size_t n = f ? fread(out->data(), 2, out->size(), f) : 0;
  if (f) {
    fclose(f);
  }
  out->pop_back();
  if (n != out->size()) {
    printf("%s isn't a table of %d × %d texels\n", path, kTableSize, kTableSize);
    return false;
  }
  return true;
}

int compare(const char *a, const char *b)
{
  std::vector<uint16_t> x, y;
  if (!read(a, &x) || !read(b, &y)) {
    return 1;
  }
  int differ = 0;
  double largest = 0.0;
  for (size_t i = 0; i < x.size(); i++) {
    differ += x[i] != y[i];
    largest = std::fmax(largest, std::fabs(fromHalfBits(x[i]) - fromHalfBits(y[i])));
  }
  printf("%d of %d values differ, by at most %g\n", differ, int(x.size()), largest);
  return 0;
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 4 && strcmp(argv[1], "compare") == 0) {
    return compare(argv[2], argv[3]);
  }
  const int threads = argc > 2 ? atoi(argv[2]) : 2;
  if (argc < 2 || argc > 3 || threads < 1 || threads > 64) {
    printf("usage: forgedcc_fit_ltc <file> [threads]\n       forgedcc_fit_ltc compare <a> <b>\n");
    return 1;
  }
  std::vector<uint16_t> halves;
  for (const Params &p : fitTable(threads)) {
    for (double d : {p.m11, p.m22, p.m13, p.past}) {
      halves.push_back(halfBits(d));
    }
  }
  FILE *f = fopen(argv[1], "wb");
  if (f == nullptr || fwrite(halves.data(), 2, halves.size(), f) != halves.size()) {
    printf("can't write %s\n", argv[1]);
    return 1;
  }
  fclose(f);
  printf("wrote %s, %d bytes\n", argv[1], int(halves.size() * 2));
  return 0;
}
