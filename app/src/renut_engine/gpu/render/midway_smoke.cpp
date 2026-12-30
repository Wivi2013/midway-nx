// midway-nx: Midway's thick smoke (pixel shader 79E8F233FB5ED8AE) lies in many layers over most of the screen: 6-12 ms of the
// console's GPU a frame in the harbour attack. Its draws follow one another, write premultiplied colour (ONE / INVSRCALPHA,
// alpha too) and fade out by themselves where the scene is nearer (the shader reads the scene's depth), so they can go to a
// smaller target without a depth test and be laid over the scene in one pass (shaders/host/midway_smoke_ps.hlsl).
// render/draw.cpp (namespace midway_smoke) says when.
#include "renut_engine/gpu/render/midway_smoke.h"

#include <bit>
#include <memory>
#include <unordered_map>

#include <plume_render_interface.h>

#include "renut_engine/gpu/backend/backend.h"
#include "renut_engine/gpu/backend/gpu_profile.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/bound_textures.h"
#include "renut_engine/gpu/render/surfaces.h"

#include <rex/cvar.h>

#include "host_shaders/midway_smoke_ps.spirv.h"
#include "host_shaders/smaa_vs.spirv.h"
#if defined(PLUME_DEKO3D)
#include "host_shaders/midway_smoke_ps.deko3d.h"
#include "host_shaders/smaa_vs.deko3d.h"
#endif
#if defined(_WIN32)
#include "host_shaders/midway_smoke_ps.dxil.h"
#include "host_shaders/smaa_vs.dxil.h"
#endif

REXCVAR_DEFINE_INT32(midway_smoke_lines, 1, "Midway/GPU",
                     "The lines the thick smoke is drawn at. 1: 360, and 288 while the 3D image has 620 lines or fewer; 0: as "
                     "the game, straight into the image; else that many (180-720)")
    .range(0, 720);
REXCVAR_DEFINE_BOOL(midway_smoke_cycle, false, "Midway/GPU",
                    "Diagnostic: the smoke as the game draws it, at 360 lines and at 288 in turn, the next after each GPU profile "
                    "report");

namespace renut::gpu {
namespace {

struct Pass {
  bool failed = false;
  std::unique_ptr<plume::RenderShader> vs, ps;
  std::unordered_map<uint32_t, std::unique_ptr<plume::RenderPipeline>> pipelines;  // by format
  struct Target {
    const HostSurface *surface = nullptr;
    uint64_t generation = 0, used = 0;
    std::unique_ptr<plume::RenderFramebuffer> framebuffer;
  } targets[4];  // the scene's (two scales in turn with the dynamic resolution) and the smoke's
  uint64_t uses = 0;
} g_pass;

plume::RenderPipeline *Pipeline(VideoState &s, plume::RenderFormat format) {
  Pass &p = g_pass;
  if (p.failed)
    return nullptr;
  if (!p.vs) {
    p.vs = CreateHostShader(s.device.get(), RENUT_HOST_SHADER(smaa_vs), "smaa_vs");
    p.ps = CreateHostShader(s.device.get(), RENUT_HOST_SHADER(midway_smoke_ps), "midway_smoke_ps");
  }
  auto &pipeline = p.pipelines[uint32_t(format)];
  if (!pipeline && p.vs && p.ps) {
    plume::RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = s.utility_layout.get();
    desc.vertexShader = p.vs.get();
    desc.pixelShader = p.ps.get();
    desc.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    desc.cullMode = plume::RenderCullMode::NONE;
    desc.renderTargetCount = 1;
    desc.renderTargetFormat[0] = format;
    plume::RenderBlendDesc &b = desc.renderTargetBlend[0];
    b = plume::RenderBlendDesc::Copy();
    b.blendEnabled = true;
    b.srcBlend = b.srcBlendAlpha = plume::RenderBlend::ONE;
    b.dstBlend = b.dstBlendAlpha = plume::RenderBlend::INV_SRC_ALPHA;
    b.blendOp = b.blendOpAlpha = plume::RenderBlendOperation::ADD;
    desc.depthTargetFormat = plume::RenderFormat::UNKNOWN;
    pipeline = s.device->createGraphicsPipeline(desc);
    if (pipeline)
      pipeline->setName("midway smoke");
  }
  if (!pipeline) {
    p.failed = true;
    RGPU_WARN("[midway] the smoke's pass could not be made: the smoke is drawn as the game does");
  }
  return pipeline.get();
}

plume::RenderFramebuffer *Framebuffer(VideoState &s, const HostSurface *surface) {
  Pass &p = g_pass;
  ++p.uses;
  Pass::Target *oldest = &p.targets[0];
  for (Pass::Target &t : p.targets) {
    if (t.surface == surface && t.generation == surface->generation && t.framebuffer) {
      t.used = p.uses;
      return t.framebuffer.get();
    }
    if (t.used < oldest->used)
      oldest = &t;
  }
  const plume::RenderTexture *colors[1] = {surface->texture.get()};
  Video::DropFramebufferLocked(oldest->framebuffer);
  oldest->framebuffer = s.device->createFramebuffer(plume::RenderFramebufferDesc(colors, 1, nullptr));
  oldest->surface = surface;
  oldest->generation = surface->generation;
  oldest->used = p.uses;
  return oldest->framebuffer.get();
}

}  // namespace

int MidwaySmokeLines(uint32_t scene_lines) {
  static const int32_t set = REXCVAR_GET(midway_smoke_lines);
  static const bool cycle = REXCVAR_GET(midway_smoke_cycle);
  int lines = set != 1 ? set : scene_lines <= 620 ? 288 : 360;
  if (cycle) {
    static constexpr int kTurns[] = {0, 360, 288};
    lines = kTurns[gpu_profile::Reports() % 3];
    static int said = -1;
    if (lines != said) {
      said = lines;
      RGPU_INFO("[midway] the smoke's lines now: {}", lines ? lines : int(scene_lines));
    }
  }
  return g_pass.failed || lines >= int(scene_lines) ? 0 : lines;
}

HostSurface *MidwaySmokeBeginLocked(HostSurface *scene, int lines) {
  VideoState &s = State();
  if (!s.command_list || !Pipeline(s, scene->format))
    return nullptr;
  HostSurface *smoke = MidwaySmokeSurfaceLocked(scene, lines);
  if (!smoke) {
    g_pass.failed = true;
    return nullptr;
  }
  plume::RenderFramebuffer *framebuffer = Framebuffer(s, smoke);
  if (!framebuffer)
    return nullptr;
  static const uint32_t kLabel = gpu_profile::Label("smoke: clear");
  gpu_profile::Mark(s, kLabel);
  TransitionSurfaceLocked(smoke, plume::RenderTextureLayout::COLOR_WRITE);
  s.command_list->setFramebuffer(framebuffer);
  s.command_list->clearColor(0, plume::RenderColor(0.0f, 0.0f, 0.0f, 0.0f));
  return smoke;
}

bool MidwaySmokeEndLocked(HostSurface *scene, HostSurface *smoke, uint32_t depth_slot, float depth_add) {
  VideoState &s = State();
  plume::RenderPipeline *pipeline = Pipeline(s, scene->format);
  plume::RenderFramebuffer *framebuffer = pipeline ? Framebuffer(s, scene) : nullptr;
  const uint32_t slot = SurfaceSampleSlotLocked(smoke);
  if (!framebuffer || slot == kInvalidDescriptor || !s.command_list)
    return false;
  static const uint32_t kLabel = gpu_profile::Label("smoke: laid over the scene");
  gpu_profile::Mark(s, kLabel);
  TransitionSurfaceLocked(smoke, plume::RenderTextureLayout::SHADER_READ);
  TransitionSurfaceLocked(scene, plume::RenderTextureLayout::COLOR_WRITE);
  const uint32_t w = smoke->scale.Size(smoke->width), h = smoke->scale.Size(smoke->height);
  const uint32_t sw = scene->scale.Size(scene->width), sh = scene->scale.Size(scene->height);
  UtilityPush push{};
  push.scale[0] = 1.0f / float(w);
  push.scale[1] = 1.0f / float(h);
  push.translate[0] = float(w);
  push.translate[1] = float(h);
  push.texture_index = slot;
  push.sampler_index = kLinearClampSamplerSlot;
  push.param0 = std::bit_cast<float>(depth_slot);
  push.param1 = depth_add;
  plume::RenderCommandList *cmd = s.command_list;
  cmd->setGraphicsPipelineLayout(s.utility_layout.get());
  cmd->setGraphicsDescriptorSet(s.texture_set.get(), 0);
  cmd->setGraphicsDescriptorSet(s.sampler_set.get(), 1);
  cmd->setFramebuffer(framebuffer);
  cmd->setViewports(plume::RenderViewport(0.0f, 0.0f, float(sw), float(sh)));
  cmd->setScissors(plume::RenderRect(0, 0, int32_t(sw), int32_t(sh)));
  cmd->setPipeline(pipeline);
  BindUtilityTextures(cmd, push, 2);
  cmd->setGraphicsPushConstants(0, &push, 0, sizeof(push));
  cmd->drawInstanced(3, 1, 0, 0);
  return true;
}

}  // namespace renut::gpu
