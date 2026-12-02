#include "forgedcc/gpu/shader_compiler.h"

#include <slang-com-ptr.h>
#include <slang.h>

#include <algorithm>
#include <cstring>

namespace forgedcc::gpu {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

struct ShaderCompiler::Impl {
  Slang::ComPtr<slang::IGlobalSession> global;
  Slang::ComPtr<slang::ISession> session;
};

namespace {

string blobText(slang::IBlob *blob)
{
  string s;
  if (blob == nullptr) {
    return s;
  }
  const char *p = static_cast<const char *>(blob->getBufferPointer());
  for (size_t i = 0, n = blob->getBufferSize(); i < n && p[i] != 0; i++) {
    s += p[i];
  }
  return s;
}

WGPUShaderStage stageOf(SlangStage stage)
{
  switch (stage) {
    case SLANG_STAGE_VERTEX:
      return WGPUShaderStage_Vertex;
    case SLANG_STAGE_FRAGMENT:
      return WGPUShaderStage_Fragment;
    case SLANG_STAGE_COMPUTE:
      return WGPUShaderStage_Compute;
    default:
      return WGPUShaderStage_None;
  }
}

constexpr auto kSlot = slang::ParameterCategory::DescriptorTableSlot;

/** Walks a variable's layout, adding a binding for each resource, sampler and uniform block. */
class BindingWalker {
public:
  explicit BindingWalker(Vector<ShaderBinding> &out) : out_(out) {}

  void global(slang::VariableLayoutReflection *var)
  {
    slang::TypeLayoutReflection *type = var->getTypeLayout();
    const char *name = var->getName() ? var->getName() : "?";
    if (type->getKind() == slang::TypeReflection::Kind::ParameterBlock) {
      const uint32_t group = uint32_t(var->getOffset(slang::ParameterCategory::SubElementRegisterSpace));
      block(type, group, name);
      return;
    }
    walk(var, uint32_t(var->getBindingSpace(kSlot)), 0, string(name));
  }

private:
  void block(slang::TypeLayoutReflection *type, uint32_t group, const char *name)
  {
    slang::VariableLayoutReflection *element = type->getElementVarLayout();
    slang::TypeLayoutReflection *elementType = type->getElementTypeLayout();
    const size_t uniformBytes = elementType->getSize(slang::ParameterCategory::Uniform);
    if (uniformBytes > 0) {
      ShaderBinding b;
      b.name = string(name);
      b.group = group;
      b.binding = uint32_t(type->getContainerVarLayout()->getOffset(kSlot));
      b.kind = BindingKind::UniformBuffer;
      b.size = uniformBytes;
      out_.append(b);
    }
    /* A field's offset already counts the uniform buffer at binding 0 (Slang 2026.23; checked
     * against the WGSL by S2's probe), so the element's own offset isn't added. */
    (void)element;
    for (unsigned i = 0; i < elementType->getFieldCount(); i++) {
      slang::VariableLayoutReflection *field = elementType->getFieldByIndex(i);
      walk(field, group, 0, string(name) + "." + field->getName());
    }
  }

  void walk(slang::VariableLayoutReflection *var, uint32_t group, uint32_t base, const string &name)
  {
    slang::TypeLayoutReflection *type = var->getTypeLayout();
    const uint32_t binding = base + uint32_t(var->getOffset(kSlot));
    ShaderBinding b;
    b.name = name;
    b.group = group;
    b.binding = binding;
    switch (type->getKind()) {
      case slang::TypeReflection::Kind::Struct:
        for (unsigned i = 0; i < type->getFieldCount(); i++) {
          slang::VariableLayoutReflection *field = type->getFieldByIndex(i);
          walk(field, group, binding, name + "." + field->getName());
        }
        return;
      case slang::TypeReflection::Kind::ConstantBuffer:
        b.kind = BindingKind::UniformBuffer;
        b.size = type->getElementTypeLayout()->getSize(slang::ParameterCategory::Uniform);
        break;
      case slang::TypeReflection::Kind::SamplerState: {
        const char *t = type->getName() ? type->getName() : "";
        b.kind = strstr(t, "Comparison") ? BindingKind::ComparisonSampler : BindingKind::Sampler;
        break;
      }
      case slang::TypeReflection::Kind::Resource: {
        const SlangResourceShape shape = type->getResourceShape();
        const unsigned base_shape = shape & SLANG_RESOURCE_BASE_SHAPE_MASK;
        if (base_shape == SLANG_STRUCTURED_BUFFER || base_shape == SLANG_BYTE_ADDRESS_BUFFER) {
          b.kind = type->getResourceAccess() == SLANG_RESOURCE_ACCESS_READ ? BindingKind::ReadOnlyStorageBuffer
                                                                           : BindingKind::StorageBuffer;
        } else {
          b.kind = (shape & SLANG_TEXTURE_SHADOW_FLAG) ? BindingKind::DepthTexture : BindingKind::Texture;
          b.dimension = base_shape == SLANG_TEXTURE_CUBE ? WGPUTextureViewDimension_Cube
                                                         : WGPUTextureViewDimension_2D;
        }
        break;
      }
      default:
        return; /* Uniform data inside a block: covered by the block's buffer. */
    }
    out_.append(b);
  }

  Vector<ShaderBinding> &out_;
};

} // namespace

const char *bindingKindName(BindingKind kind)
{
  switch (kind) {
    case BindingKind::UniformBuffer:
      return "uniform";
    case BindingKind::StorageBuffer:
      return "storage";
    case BindingKind::ReadOnlyStorageBuffer:
      return "read-only storage";
    case BindingKind::Texture:
      return "texture";
    case BindingKind::DepthTexture:
      return "depth texture";
    case BindingKind::Sampler:
      return "sampler";
    case BindingKind::ComparisonSampler:
      return "comparison sampler";
  }
  return "?";
}

ShaderCompiler::ShaderCompiler() : impl_(new Impl()) {}

ShaderCompiler::~ShaderCompiler()
{
  delete impl_;
}

Status ShaderCompiler::init()
{
  SlangGlobalSessionDesc desc = {};
  if (SLANG_FAILED(slang_createGlobalSession2(&desc, impl_->global.writeRef()))) {
    return Status::error(StatusCode::Internal, "Slang made no global session");
  }
  return newSession({});
}

const char *ShaderCompiler::buildTag() const
{
  return impl_->global ? impl_->global->getBuildTagString() : "";
}

Status ShaderCompiler::newSession(const Vector<string> &searchPaths)
{
  slang::TargetDesc target = {};
  target.format = SLANG_WGSL;
  target.floatingPointMode = SLANG_FLOATING_POINT_MODE_PRECISE;
  Vector<const char *> paths;
  for (const string &p : searchPaths) {
    paths.append(p.c_str());
  }
  slang::SessionDesc desc = {};
  desc.targets = &target;
  desc.targetCount = 1;
  desc.searchPaths = paths.size() > 0 ? paths.data() : nullptr;
  desc.searchPathCount = SlangInt(paths.size());
  impl_->session = nullptr;
  if (SLANG_FAILED(impl_->global->createSession(desc, impl_->session.writeRef()))) {
    return Status::error(StatusCode::Internal, "Slang made no session");
  }
  return Status();
}

namespace {

Result<CompiledProgram> link(slang::ISession *session, slang::IModule *module, const char *moduleName,
                             const Vector<const char *> &entryPoints, string *diagnostics)
{
  Slang::ComPtr<slang::IBlob> diag;
  const auto failed = [&](const char *step) {
    return Status::error(StatusCode::InvalidArgument,
                         string(moduleName) + ": " + step + " failed\n" + blobText(diag).c_str());
  };
  const auto note = [&]() {
    if (diagnostics != nullptr && diag) {
      *diagnostics += blobText(diag);
    }
    diag = nullptr;
  };

  /* The module belongs to the session; each entry point is a reference of ours, released below.
   * (ComPtr deletes operator&, which litestl's Vector needs.) */
  Vector<slang::IComponentType *> parts;
  parts.append(module);
  const auto releaseEntryPoints = [&]() {
    for (int i = 1; i < int(parts.size()); i++) {
      parts[i]->release();
    }
  };
  for (const char *name : entryPoints) {
    Slang::ComPtr<slang::IEntryPoint> ep;
    if (SLANG_FAILED(module->findEntryPointByName(name, ep.writeRef()))) {
      releaseEntryPoints();
      return Status::error(StatusCode::NotFound, string(moduleName) + ": no entry point " + name);
    }
    parts.append(ep.detach());
  }
  Slang::ComPtr<slang::IComponentType> composite, linked;
  const SlangResult composed =
      session->createCompositeComponentType(parts.data(), SlangInt(parts.size()), composite.writeRef(), diag.writeRef());
  releaseEntryPoints();
  if (SLANG_FAILED(composed)) {
    return failed("composing");
  }
  note();
  if (SLANG_FAILED(composite->link(linked.writeRef(), diag.writeRef()))) {
    return failed("linking");
  }
  note();
  Slang::ComPtr<slang::IBlob> code;
  if (SLANG_FAILED(linked->getTargetCode(0, code.writeRef(), diag.writeRef()))) {
    return failed("generating WGSL");
  }
  note();

  CompiledProgram program;
  program.wgsl = blobText(code);
  slang::ProgramLayout *layout = linked->getLayout(0, diag.writeRef());
  if (layout == nullptr) {
    return failed("reflection");
  }
  note();
  for (unsigned i = 0; i < layout->getParameterCount(); i++) {
    BindingWalker(program.bindings).global(layout->getParameterByIndex(i));
  }
  for (SlangUInt e = 0; e < layout->getEntryPointCount(); e++) {
    slang::EntryPointReflection *ep = layout->getEntryPointByIndex(e);
    const WGPUShaderStage stage = stageOf(ep->getStage());
    program.entryPoints.append(EntryPointInfo{string(ep->getName()), stage});
    Slang::ComPtr<slang::IMetadata> metadata;
    if (SLANG_FAILED(linked->getEntryPointMetadata(SlangInt(e), 0, metadata.writeRef(), diag.writeRef()))) {
      return failed("entry point metadata");
    }
    note();
    for (ShaderBinding &b : program.bindings) {
      bool used = false;
      metadata->isParameterLocationUsed(SLANG_PARAMETER_CATEGORY_DESCRIPTOR_TABLE_SLOT, b.group, b.binding, used);
      if (used) {
        b.visibility = WGPUShaderStage(b.visibility | stage);
        b.usedBy |= 1u << e;
      }
    }
  }
  std::sort(program.bindings.data(), program.bindings.data() + program.bindings.size(),
            [](const ShaderBinding &a, const ShaderBinding &b) {
    return a.group != b.group ? a.group < b.group : a.binding < b.binding;
  });
  return program;
}

} // namespace

Result<CompiledProgram> ShaderCompiler::compileSource(const char *moduleName, const char *source,
                                                      const Vector<const char *> &entryPoints, string *diagnostics)
{
  Slang::ComPtr<slang::IBlob> diag;
  slang::IModule *module = impl_->session->loadModuleFromSourceString(moduleName, moduleName, source, diag.writeRef());
  if (module == nullptr) {
    return Status::error(StatusCode::InvalidArgument,
                         string(moduleName) + ": loading failed\n" + blobText(diag).c_str());
  }
  if (diagnostics != nullptr && diag) {
    *diagnostics += blobText(diag);
  }
  return link(impl_->session, module, moduleName, entryPoints, diagnostics);
}

Result<CompiledProgram> ShaderCompiler::compileModule(const char *moduleName, const Vector<const char *> &entryPoints,
                                                      string *diagnostics)
{
  Slang::ComPtr<slang::IBlob> diag;
  slang::IModule *module = impl_->session->loadModule(moduleName, diag.writeRef());
  if (module == nullptr) {
    return Status::error(StatusCode::NotFound, string(moduleName) + ": loading failed\n" + blobText(diag).c_str());
  }
  if (diagnostics != nullptr && diag) {
    *diagnostics += blobText(diag);
  }
  return link(impl_->session, module, moduleName, entryPoints, diagnostics);
}

} // namespace forgedcc::gpu
