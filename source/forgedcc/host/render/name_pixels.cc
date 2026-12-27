/* What a frame's pixels show, by name (host/render/name_pixels.h). */
#include "forgedcc/host/render/name_pixels.h"

#include "forgedcc/render/extract/complex_facts.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/lib/library.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace forgedcc {

using coredcc::BlockHandle;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* The copies in a frame's rows (FrameOutputs::copy). */
class CopyLookup {
public:
  /* A copy of the document: its block's list (RenderPlacements::id), and its place there. */
  struct Copy {
    uint64_t list = 0;
    uint32_t place = 0;
    bool found = false;
  };

  /* @p cut: the lists that the cut view drew instead of some of the world's (SceneCut::lists). */
  CopyLookup(const render::RenderWorld &world, const Vector<render::RenderPlacements> &cut, const render::FrameOutputs &out)
      : rows_(out.copyRows)
  {
    for (const Vector<render::RenderPlacements> *lists : {&world.placements, &cut}) {
      for (const render::RenderPlacements &p : *lists) {
        lists_.insert(p.id, &p);
      }
    }
  }
  size_t rowCount() const
  {
    const int n = int(rows_.size());
    return n == 0 ? 0 : size_t(rows_[n - 1].first) + rows_[n - 1].count;
  }
  Copy of(uint32_t row) const
  {
    const render::CopyRows *first = rows_.data(), *last = first + rows_.size();
    const render::CopyRows *at =
        std::upper_bound(first, last, row, [](uint32_t r, const render::CopyRows &c) { return r < c.first; });
    if (at == first) {
      return Copy();
    }
    --at;
    const render::RenderPlacements *const *found = lists_.lookup_ptr(at->list);
    const uint32_t place = row - at->first;
    if (found == nullptr || place >= at->count || place >= (*found)->copyCount()) {
      return Copy();
    }
    const render::RenderPlacements &list = **found;
    return {list.source != 0 ? list.source : list.id, list.places[int(place)], true};
  }

private:
  const Vector<render::CopyRows> &rows_;
  litestl::util::Map<uint64_t, const render::RenderPlacements *> lists_;
};

/* The copy's key as text, high half first, as coredcc's pick writes it; "" without one. */
string keyText(const coredcc::Hash128 &key)
{
  /* By hand, since a picture can show 100,000 copies and snprintf took half of their time. */
  char text[33] = {};
  for (int i = 0; i < 16; i++) {
    text[15 - i] = "0123456789abcdef"[key.hi >> (4 * i) & 15];
    text[31 - i] = "0123456789abcdef"[key.lo >> (4 * i) & 15];
  }
  return key == coredcc::Hash128() ? string() : string(text);
}

/* The faces of listed bodies in a frame. */
class BodyFaces {
public:
  BodyFaces(const coredcc::Library &lib, const render::extract::Extractor &extractor, const CopyLookup &copies)
      : lib_(lib), extractor_(extractor), copies_(copies), rows_(copies.rowCount())
  {
  }
  /* Gives the faces of bodies the numbers that they have in the mesh of their block, where a prototype's count down from
   * kMaxFaceNumber. A body's faces are in a row there, so each body is asked for once. */
  void renumber(render::FrameOutputs *out)
  {
    if (out->face.data.size() == 0 || out->copy.data.size() != out->face.data.size()) {
      return;
    }
    uint32_t last = 0;
    for (size_t at = 0; at < out->face.data.size(); at += 4) {
      uint32_t row, face, id;
      memcpy(&row, out->copy.data.data() + at, 4);
      memcpy(&face, out->face.data.data() + at, 4);
      const Row *body = row != 0 && face != 0 ? bodyOf(row - 1) : nullptr;
      if (body == nullptr) {
        continue;
      }
      constexpr uint32_t kLast = uint32_t(render::kMaxFaceNumber);
      const uint32_t number = body->firstFace + (kLast - (face - 1));
      /* Past the last number a face has none, as in the mesh. */
      face = body->firstFace <= kLast && number <= kLast ? number + 1 : 0;
      memcpy(out->face.data.data() + at, &face, 4);
      memcpy(&id, out->id.data.data() + at, 4);
      if (id != last) {
        blocks_.add_overwrite(id, body->block);
        last = id;
      }
    }
  }
  /* Whether a frame's row is a body. */
  bool isBody(uint32_t row)
  {
    return bodyOf(row) != nullptr;
  }
  /* The block of the object @p id, if bodies of it were renumbered; else a null handle. */
  BlockHandle blockOf(uint32_t id) const
  {
    const BlockHandle *found = blocks_.lookup_ptr(id);
    return found == nullptr ? BlockHandle() : *found;
  }

private:
  struct Row {
    bool known = false, body = false;
    uint32_t firstFace = 0;
    BlockHandle block;
  };
  const Row *bodyOf(uint32_t row)
  {
    if (row >= rows_.size()) {
      return nullptr;
    }
    Row &r = rows_[row];
    if (!r.known) {
      r.known = true;
      const CopyLookup::Copy copy = copies_.of(row);
      r.block = copy.found ? extractor_.copyBlock(copy.list) : BlockHandle();
      r.body = r.block && render::extract::copyIsBody(lib_, r.block, copy.place);
      r.firstFace = r.body ? render::extract::firstFaceOfCopy(lib_, r.block, copy.place) : 0;
    }
    return r.body ? &r : nullptr;
  }

  const coredcc::Library &lib_;
  const render::extract::Extractor &extractor_;
  const CopyLookup &copies_;
  std::vector<Row> rows_;
  litestl::util::Map<uint32_t, BlockHandle> blocks_;
};

/* Every (id, face) in the picture, with its face's pointer text, into @p r's table, merged with what is there
 * (a sheet's earlier tiles). */
void nameFaces(coredcc::Context &ctx, const render::extract::Extractor &extractor, const BodyFaces &bodies,
               const render::FrameOutputs &out, RenderResult *r)
{
  if (out.face.data.size() == 0 || out.id.data.size() != out.face.data.size()) {
    return;
  }
  std::vector<uint64_t> keys;
  const size_t n = out.face.data.size() / 4;
  uint64_t last = ~0ull;
  for (size_t i = 0; i < n; i++) {
    uint32_t id, face;
    memcpy(&id, out.id.data.data() + i * 4, 4);
    memcpy(&face, out.face.data.data() + i * 4, 4);
    const uint64_t key = RenderResult::faceKey(id, face);
    if (face != 0 && key != last) {
      keys.push_back(key);
      last = key;
    }
  }
  for (int i = 0; i < int(r->faceKeys.size()); i++) {
    keys.push_back(r->faceKeys[i]);
  }
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  const coredcc::Library &lib = *ctx.library();
  Vector<string> paths;
  for (uint64_t key : keys) {
    const uint64_t *first = r->faceKeys.data(), *end = first + r->faceKeys.size();
    const uint64_t *had = std::lower_bound(first, end, key);
    if (had != end && *had == key) {
      paths.append(r->facePathList[int(had - first)]);
      continue;
    }
    const uint32_t id = uint32_t(key >> 32), number = uint32_t(key) - 1;
    const BlockHandle block = bodies.blockOf(id);
    const coredcc::StableRef ref = block ? render::extract::shownFaceRef(lib, block, number)
                                         : extractor.faceRef(lib, extractor.dataOf(id), number);
    paths.append(string(ref.isNull() ? "" : coredcc::formatRef(ctx.runtime(), ref).c_str()));
  }
  r->faceKeys.clear();
  for (uint64_t key : keys) {
    r->faceKeys.append(key);
  }
  r->facePathList = static_cast<Vector<string> &&>(paths);
}

/* Turns the copies in @p out from rows into 1 + the place of their keys in @p r's table, which it makes. */
void nameInstances(const render::extract::Extractor &extractor, const CopyLookup &copies, BodyFaces *bodies,
                   render::FrameOutputs *out, RenderResult *r)
{
  /* For each row, 1 + the place of its key once it has one. */
  std::vector<uint32_t> known(copies.rowCount(), 0u);
  for (size_t at = 0; at < out->copy.data.size(); at += 4) {
    uint8_t *pixel = out->copy.data.data() + at;
    uint32_t row;
    memcpy(&row, pixel, 4);
    if (row == 0) {
      continue;
    }
    uint32_t code = 0; /* a row past every list's has no key */
    if (row <= known.size()) {
      uint32_t &had = known[row - 1];
      if (had == 0) {
        const CopyLookup::Copy copy = copies.of(row - 1);
        r->instanceKeys.append(copy.found ? keyText(extractor.copyKey(copy.list, copy.place)) : string());
        r->instanceIsBody.append(bodies->isBody(row - 1) ? 1 : 0);
        had = uint32_t(r->instanceKeys.size());
      }
      code = had;
    }
    memcpy(pixel, &code, 4);
  }
}

} // namespace

void namePixels(coredcc::Context &ctx, const RenderState &st, render::FrameOutputs *out, RenderResult *r)
{
  const CopyLookup copies(st.world, st.cut.lists(), *out);
  BodyFaces bodies(*ctx.library(), st.extractor, copies);
  bodies.renumber(out);
  nameFaces(ctx, st.extractor, bodies, *out, r);
  nameInstances(st.extractor, copies, &bodies, out, r);
}

} // namespace forgedcc
