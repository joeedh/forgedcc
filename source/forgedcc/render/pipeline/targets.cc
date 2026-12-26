#include "forgedcc/render/pipeline/targets.h"

#include "forgedcc/render/formats.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"

#include <algorithm>

namespace forgedcc::render::pipeline {

using coredcc::Status;
using litestl::util::Vector;

uint32_t bytesPerTexel(WGPUTextureFormat format)
{
  switch (format) {
    case WGPUTextureFormat_RGBA16Float: return 8;
    case WGPUTextureFormat_RGBA32Float: return 16;
    case WGPUTextureFormat_RG16Float: return 4;
    case WGPUTextureFormat_R16Float: return 2;
    case WGPUTextureFormat_R8Unorm:
    case WGPUTextureFormat_R8Uint: return 1;
    default: return 4; /* rgba8, r32, depth32 */
  }
}

uint64_t textureBytes(const TextureKey &k)
{
  return uint64_t(k.width) * k.height * k.samples * bytesPerTexel(k.format);
}

Vector<int> assignTextures(std::span<const FramePlan::Life> lives, std::span<const TextureKey> keys,
                           std::span<const KeptTexture> kept, Vector<TextureKey> *made)
{
  Vector<int> order;
  for (int i = 0; i < int(lives.size()); i++) {
    order.append(i);
  }
  std::sort(order.data(), order.data() + order.size(), [&](int a, int b) {
    return lives[a].first != lives[b].first ? lives[a].first < lives[b].first : lives[a].target < lives[b].target;
  });
  /* The last position at which each texture is busy in this frame. */
  Vector<int> keptBusy, madeBusy, out;
  for (size_t i = 0; i < kept.size(); i++) {
    keptBusy.append(-1);
  }
  for (size_t i = 0; i < lives.size(); i++) {
    out.append(-1);
  }
  for (int li : order) {
    const FramePlan::Life &l = lives[li];
    int best = -1;
    for (int e = 0; e < int(kept.size()); e++) {
      if (!(kept[e].key == keys[li]) || keptBusy[e] >= l.first) {
        continue;
      }
      const bool same = kept[e].lastTarget == l.target;
      const bool bestSame = best >= 0 && kept[best].lastTarget == l.target;
      if (best < 0 || (same && !bestSame) || (same == bestSame && kept[e].lastUsed > kept[best].lastUsed)) {
        best = e;
      }
    }
    if (best >= 0) {
      keptBusy[best] = l.last;
      out[li] = best;
      continue;
    }
    for (int n = 0; n < int(made->size()); n++) {
      if ((*made)[n] == keys[li] && madeBusy[n] < l.first) {
        best = n;
        break;
      }
    }
    if (best < 0) {
      made->append(keys[li]);
      madeBusy.append(-1);
      best = int(made->size()) - 1;
    }
    madeBusy[best] = l.last;
    out[li] = int(kept.size()) + best;
  }
  return out;
}

TargetPool::~TargetPool()
{
  for (int i = int(entries_.size()) - 1; i >= 0; i--) {
    destroy(i);
  }
}

void TargetPool::destroy(int i)
{
  Entry &e = entries_[i];
  for (int g = int(groups_.size()) - 1; g >= 0; g--) {
    if (groups_[g].entry == e.id) {
      release(groups_[g].group, wgpuBindGroupRelease);
      groups_.remove_at(g);
    }
  }
  release(e.view, wgpuTextureViewRelease);
  destroyTexture(e.texture);
  entries_.remove_at(i);
  destroyed_++;
}

Status TargetPool::assign(const FramePlan &plan, std::span<const TargetDesc> targets,
                          std::span<const WGPUTextureUsage> usages, uint32_t width, uint32_t height, uint32_t samples)
{
  renders_++;
  current_.clear();
  for (size_t i = 0; i < targets.size(); i++) {
    current_.append(-1);
  }
  Vector<FramePlan::Life> lives;
  Vector<TextureKey> keys;
  for (const FramePlan::Life &l : plan.targets) {
    const TargetDesc &d = targets[l.target];
    if (!d.pooled) {
      continue;
    }
    TextureKey k;
    k.format = d.format;
    k.width = l.standIn ? 1 : (width + uint32_t(d.divisor) - 1) / uint32_t(d.divisor);
    k.height = l.standIn ? 1 : (height + uint32_t(d.divisor) - 1) / uint32_t(d.divisor);
    k.samples = d.multisampled ? samples : 1;
    k.usage = usages[l.target];
    lives.append(l);
    keys.append(k);
  }
  Vector<KeptTexture> kept;
  for (const Entry &e : entries_) {
    kept.append(e.kept);
  }
  Vector<TextureKey> made;
  const Vector<int> chosen = assignTextures(std::span<const FramePlan::Life>(lives.data(), lives.size()),
                                            std::span<const TextureKey>(keys.data(), keys.size()),
                                            std::span<const KeptTexture>(kept.data(), kept.size()), &made);

  /* Which kept textures this frame uses; the others age, and the oldest go while they hold too much. */
  Vector<bool> used;
  for (size_t i = 0; i < entries_.size(); i++) {
    used.append(false);
  }
  for (int c : chosen) {
    if (c < int(entries_.size())) {
      used[c] = true;
    }
  }
  Vector<bool> doomed;
  uint64_t unusedBytes = 0;
  for (int i = 0; i < int(entries_.size()); i++) {
    const bool old = !used[i] && renders_ - entries_[i].kept.lastUsed >= kUnusedRenders;
    doomed.append(old);
    unusedBytes += !used[i] && !old ? textureBytes(entries_[i].kept.key) : 0;
  }
  while (unusedBytes > kKeptBytes) {
    int oldest = -1;
    for (int i = 0; i < int(entries_.size()); i++) {
      if (!used[i] && !doomed[i] && (oldest < 0 || entries_[i].kept.lastUsed < entries_[oldest].kept.lastUsed)) {
        oldest = i;
      }
    }
    doomed[oldest] = true;
    unusedBytes -= textureBytes(entries_[oldest].kept.key);
  }
  /* Kept entries move down as doomed ones go; new ones go at the end. */
  Vector<int> newIndex;
  int next = 0;
  for (int i = 0; i < int(entries_.size()); i++) {
    newIndex.append(doomed[i] ? -1 : next++);
  }
  for (int i = int(entries_.size()) - 1; i >= 0; i--) {
    if (doomed[i]) {
      destroy(i);
    }
  }
  const int firstMade = int(entries_.size());
  device_.pushErrorScopes();
  for (const TextureKey &k : made) {
    Entry e;
    e.kept.key = k;
    e.id = nextId_++;
    e.texture = makeTexture(device_, "pooled target", k.width, k.height, k.format, k.usage, k.samples);
    e.view = wgpuTextureCreateView(e.texture, nullptr);
    entries_.append(e);
    made_++;
  }
  clearNew(firstMade);
  const Status s = device_.popErrorScopes("the frame's targets");
  for (int li = 0; li < int(lives.size()); li++) {
    const int c = chosen[li];
    const int entry = c < int(kept.size()) ? newIndex[c] : firstMade + (c - int(kept.size()));
    Entry &e = entries_[entry];
    e.kept.lastUsed = renders_;
    e.kept.lastTarget = lives[li].target;
    current_[lives[li].target] = entry;
  }
  return s;
}

void TargetPool::clearNew(int first)
{
  WGPUCommandEncoder enc = nullptr;
  for (int i = first; i < int(entries_.size()); i++) {
    const TextureKey &k = entries_[i].kept.key;
    if (k.samples > 1 || k.format == kDepthFormat) {
      continue;
    }
    if (enc == nullptr) {
      enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
    }
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = entries_[i].view;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.label = {"clear a new target", WGPU_STRLEN};
    rp.colorAttachmentCount = 1;
    rp.colorAttachments = &color;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
  }
  if (enc != nullptr) {
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(device_.queue(), 1, &cmd);
    wgpuCommandBufferRelease(cmd);
    wgpuCommandEncoderRelease(enc);
  }
}

WGPUTexture TargetPool::texture(int target) const
{
  return target >= 0 && target < int(current_.size()) && current_[target] >= 0 ? entries_[current_[target]].texture
                                                                                : nullptr;
}

WGPUTextureView TargetPool::view(int target) const
{
  return target >= 0 && target < int(current_.size()) && current_[target] >= 0 ? entries_[current_[target]].view
                                                                                : nullptr;
}

WGPUBindGroup TargetPool::group(int target, uint64_t key, const std::function<WGPUBindGroup(WGPUTextureView)> &make)
{
  if (target < 0 || target >= int(current_.size()) || current_[target] < 0) {
    return nullptr;
  }
  const Entry &e = entries_[current_[target]];
  for (const Group &g : groups_) {
    if (g.entry == e.id && g.key == key) {
      return g.group;
    }
  }
  groups_.append({e.id, key, make(e.view)});
  return groups_.last().group;
}

PoolStats TargetPool::stats() const
{
  PoolStats s;
  s.live = uint32_t(entries_.size());
  for (const Entry &e : entries_) {
    s.liveBytes += textureBytes(e.kept.key);
    s.unusedBytes += e.kept.lastUsed == renders_ ? 0 : textureBytes(e.kept.key);
  }
  s.made = made_;
  s.destroyed = destroyed_;
  return s;
}

WGPUTextureView FrameContext::view(const char *name) const
{
  return pool.view(targetIndex(targets, name));
}

WGPUStoreOp FrameContext::store(const char *name) const
{
  const FramePlan::Life *l = plan.life(targetIndex(targets, name));
  return l != nullptr && l->last > position ? WGPUStoreOp_Store : WGPUStoreOp_Discard;
}

} // namespace forgedcc::render::pipeline
