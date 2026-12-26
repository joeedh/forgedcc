/* A frame's samples (renderer.h; docs/renderer/frame.md): what each one's records hold, and their submits. Each may
 * also have its own points on the sun's disc and on the lights with a size, so their shadows are soft, and a direction
 * into the environment. */
#include "forgedcc/render/renderer.h"

#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/lights/samples.h"
#include "forgedcc/render/pipeline/plan.h"

#include <chrono>
#include <cstdio>
#include <cstring>

namespace forgedcc::render {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using namespace pipeline;

namespace {

/* Stage 5: the process waits for some samples' submits (SampleClock::waitsAfter), each wait at most this long. */
constexpr double kSampleWaitSeconds = 300.0;

} // namespace

/*
 * A view's record a sample and the sun's matrices, all written before the first submit. A record is @p view but for
 * its matrices and AO's turn; from stage 6c on also for the sun's map when the sun has an angle, and for the cubes
 * and points of the lights that cast soft shadows; from stage 7 on for the direction into the environment and its map,
 * whose matrices follow the sun's in sunCasts_.
 */
Status Renderer::writeSamples(const RenderWorld &world, const ViewMatrices &v, const GpuView &view,
                              const ShadowView &shadow, const FrameSettings &settings, FrameOutputs *out)
{
  const uint32_t n = settings.accumulate;
  const bool turns = settings.picture && n > 1 && shadow.valid && world.lights.sun.angle > 0.0f;
  sunViews_.clear();
  environmentViews_.clear();
  /* Every sample is fitted the way the first was, so all have as many maps. */
  SunFit fit = shadow.maps > 0 ? settings.sunFit : SunFit();
  fit.coarse = 0.0;
  environmentCasts_ = (turns ? n : 1) * sunMaps_;
  SunFit environmentFit = settings.environmentFit;
  environmentFit.maps = 1;
  Status s = sunCasts_.reserve(device_, environmentCasts_ + (environmentShadows_ ? n : 0));
  if (!s.ok()) {
    return s;
  }
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t number = settings.firstSample + i;
    GpuView record = view;
    if (number != 0) {
      const PixelShift shift = pixelShift(number);
      storeViewProjection(&record, shiftedView(v, shift.x, shift.y, settings.width, settings.height));
      record.ao[3] = view.ao[2] != 0.0f ? aoTurn(number) : 0.0f;
      /* Bounced light is the unshifted camera's: the lookup takes the shift back. */
      record.environment[2] = gathered_ ? float(shift.x) : 0.0f;
      record.environment[3] = gathered_ ? float(shift.y) : 0.0f;
    }
    storeScatterSample(&record, number);
    if (settings.picture && shadow.valid && (i == 0 || turns)) {
      const ShadowView seen =
          turns ? fitShadow(world, v, settings.shadowMapSize, sunPlace(world.lights.sun, number), fit) : shadow;
      if (turns) {
        storeSunShadow(&record, seen, fit.mapTexels(settings.shadowMapSize, sunMaps_));
      }
      for (uint32_t k = 0; k < sunMaps_; k++) {
        const Mat4d &m = seen.maps > 0 ? seen.matrices[k] : seen.viewProjection;
        sunViews_.append(m);
        GpuCast cast;
        storeRows(cast.viewProj, m);
        out->counts.bytesUploaded += sunCasts_.set(device_, i * sunMaps_ + k, &cast);
      }
    }
    if (environmentShadows_) {
      const EnvironmentPlace place = environmentPoints_.place(number);
      const float3 along(-float(place.toward[0]), -float(place.toward[1]), -float(place.toward[2]));
      const ShadowView seen = fitShadowAlong(world, v, environmentMapSize_, along, environmentFit);
      storeEnvironmentPlace(&record, place, world.lights.environment.intensity, seen);
      if (seen.valid) {
        environmentViews_.append(seen.viewProjection);
        GpuCast cast;
        storeRows(cast.viewProj, seen.viewProjection);
        out->counts.bytesUploaded += sunCasts_.set(device_, environmentCasts_ + i, &cast);
      }
    }
    if (mainTargets_ > 1) {
      record.shadow[2] = 1.0f / float(n);
      for (const CubeDraw &d : cubesOf(i)) {
        if (world.lights.points[d.light].soft()) {
          storeCube(&record, d.light, d.shadow, d.cube, v.origin, settings.pointShadowSize);
          storePlace(&record, d.light, d.place);
        }
      }
    }
    out->counts.bytesUploaded += view_.set(device_, i, &record);
  }
  return Status();
}

/*
 * One submit a sample (stage 5). Sample 0's encoder also holds the passes before the samples and the copies of the
 * data outputs; the last one's the passes after them and the other copies. With one sample this is the frame of
 * before stage 5, with one more command: the copy of record 0 into the view's small buffer.
 */
Status Renderer::submitSamples(FrameContext &context, const FrameSettings &settings, bool sunShadow)
{
  const FramePlan &plan = context.plan;
  FrameOutputs *out = context.out;
  const uint32_t n = context.accumulate;
  const int from = plan.firstSample, to = plan.lastSample;
  struct Copy {
    const char *target;
    gpu::Readback *into;
    bool asked;
    int ticket;
  };
  const OutputSet &want = settings.outputs;
  Copy copies[] = {{"tone_mapped", &out->toneMapped, want.toneMapped, -1},
                   {"display", &out->display, want.display, -1},
                   {"depth", &out->depth, want.depth, -1},
                   {"normal", &out->normal, want.normal, -1},
                   {"id", &out->id, want.id, -1},
                   {"back_mask", &out->backMask, want.backMask, -1},
                   {"ao", &out->ao, want.ao, -1},
                   {"face", &out->face, want.face, -1},
                   {"copy", &out->copy, want.copy && out->copyRows.size() > 0, -1},
                   {"factor", &out->factor, want.factor, -1},
                   {"sun_map", &out->sunMap, want.sunMap && sunShadow, -1},
                   {"radiance", &out->radiance, want.radiance, -1},
                   {"radiance_mean", &out->radianceMean, want.radianceMean, -1},
                   {sumTarget("radiance", n - 1), &out->radianceSum, want.radianceSum && n > 1, -1},
                   {toneMapSource(n), &out->hdr, want.hdr, -1}};
  /* The sums, not their mean, where no pass `combine` ran. */
  out->hdrScale = mainTargets_ > 1 || environmentShadows_ ? 1.0f : 1.0f / float(n);
  for (Copy &c : copies) {
    *c.into = gpu::Readback();
  }
  Status copied, waited;
  SampleClock clock(n);
  const auto started = std::chrono::steady_clock::now();
  for (uint32_t i = 0; i < n && waited.ok(); i++) {
    const bool first = i == 0, last = i + 1 == n;
    context.sample = i;
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
    view_.copyTo(enc, i);
    for (int pos = 0; pos < int(plan.passes.size()); pos++) {
      const bool inSamples = from >= 0 && pos >= from && pos <= to;
      const bool before = from < 0 || pos < from;
      if (inSamples ? (!first && plan.rates[pos] == PassRate::FirstSample) : !(before ? first : last)) {
        continue;
      }
      const PassDesc &p = passes_[plan.passes[pos]];
      context.position = pos;
      p.encode(context, enc);
      if (!inSamples || first) {
        out->passes.append(p.name);
      }
    }
    /* The data outputs at the end of sample 0, the rest at the end of the last: each into a ring slot. */
    for (Copy &c : copies) {
      const FramePlan::Life *life = plan.life(targetIndex(spanOf(targets_), c.target));
      /* The sun's map isn't a data output: it is sample 0's too, also when the sun has an angle. */
      const bool early = life != nullptr ? life->early || strcmp(c.target, "sun_map") == 0 : false;
      if (!c.asked || !copied.ok() || (early ? !first : !last)) {
        continue;
      }
      gpu::TextureRegion region;
      region.texture = pool_.texture(targetIndex(spanOf(targets_), c.target));
      if (strcmp(c.target, "sun_map") == 0) {
        region.texture = shadowMap_; /* the renderer's own, not the pool's */
      }
      if (strcmp(c.target, "ao") == 0) {
        region.texture = aoTexture_; /* the renderer's own, perhaps larger than this frame's */
        region.width = aoWidth_;
        region.height = aoHeight_;
      }
      Result<int> ticket = ring_.copy(enc, region);
      if (ticket.ok()) {
        c.ticket = ticket.value();
      }
      else {
        copied = ticket.status();
      }
    }
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(device_.queue(), 1, &cmd);
    wgpuCommandBufferRelease(cmd);
    wgpuCommandEncoderRelease(enc);
    ring_.submitted();
    /* B8: waiting for every 8th submit keeps the GPU's queue short and costs nothing measurable. */
    if (clock.waitsAfter(i)) {
      WGPUQueueWorkDoneCallbackInfo done = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
      done.mode = WGPUCallbackMode_WaitAnyOnly;
      done.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *, void *) {};
      waited = device_.wait(wgpuQueueOnSubmittedWorkDone(device_.queue(), done), "the samples", kSampleWaitSeconds);
      clock.waited(i, std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
    }
  }
  Status s = device_.popErrorScopes("the frame");
  if (s.ok()) {
    s = waited;
  }
  if (s.ok()) {
    s = copied;
  }
  /* Every ticket is taken, so no slot stays held after a failure. */
  for (Copy &c : copies) {
    if (c.ticket < 0) {
      continue;
    }
    Status taken = ring_.take(c.ticket, c.into, kSampleWaitSeconds);
    if (s.ok()) {
      s = taken;
    }
  }
  /* Without what the driver compiled at the first draws, which fewer samples wouldn't make quicker. */
  const double seconds = clock.perSample() * double(n);
  if (s.ok() && seconds > tuning.slowCallSeconds) {
    char buf[320];
    snprintf(buf, sizeof(buf),
             "Accumulating %u samples at %ux%u takes about %.1f s, %.0f ms a sample. Lower accumulate, or the "
             "picture's size, to make it quicker.",
             n, settings.width, settings.height, seconds, 1000.0 * seconds / double(n));
    out->problems.append(string(buf));
  }
  return s;
}

Status Renderer::checkAccumulate(const FrameSettings &settings)
{
  char buf[200];
  if (settings.accumulate < 1 || settings.accumulate > kMaxAccumulate) {
    snprintf(buf, sizeof(buf), "accumulate is %u: it goes from 1 (a single frame) to %u samples", settings.accumulate,
             kMaxAccumulate);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.firstSample > (1u << 24)) {
    snprintf(buf, sizeof(buf), "firstSample is %u: it goes from 0 to %u", settings.firstSample, 1u << 24);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.outputs.radianceSum && settings.accumulate == 1) {
    return Status::error(StatusCode::InvalidArgument,
                         "outputs.radianceSum is the sum of accumulated samples: set accumulate above 1, or read "
                         "outputs.radiance");
  }
  return Status();
}

} // namespace forgedcc::render
