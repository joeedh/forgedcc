#include "forgedcc/gpu/shader_compiler.h"

#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/embedded_files.h"

#include <slang-com-ptr.h>
#include <slang.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

FORGEDCC_EMBEDDED_FILES(gpu_program_sources)

namespace forgedcc::gpu {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

struct ShaderCompiler::Impl {
  /* A session as it was asked for, and the session once something needed it. */
  struct Session {
    bool asked = false;
    /* What it reads: embedded files, or else the search paths. */
    bool embedded = false;
    Vector<string> paths;
    Vector<const EmbeddedFiles *> files;
    /* Of the embedded files' names and contents, for the disk cache's keys. */
    litestl::hash::Hash128 filesHash;
    Slang::ComPtr<slang::ISession> made;
  };

  Slang::ComPtr<slang::IGlobalSession> global;
  Session main, generated;
  DiskCache *cache = nullptr;
  uint32_t compiled = 0, fromCache = 0;

  Session &of(SessionKind kind)
  {
    return kind == SessionKind::Generated ? generated : main;
  }
  Status makeGlobal();
  Status make(Session &session);
  /* The key of a program of @p session: @p what is its module's name or its source. */
  static litestl::io::ByteWriter key(const Session &session, bool source, const char *what,
                                     const Vector<const char *> &entryPoints);
  /* The program and the warnings it was compiled with. */
  bool load(const Session &session, const litestl::io::ByteWriter &key, CompiledProgram *out, string *warnings);
  void store(const Session &session, const litestl::io::ByteWriter &key, const CompiledProgram &program,
             const string &warnings);
  /* Compiles @p module, which was just loaded with the messages @p diag, and keeps the program under @p key. */
  Result<CompiledProgram> compile(Session &session, slang::IModule *module, const char *moduleName, slang::IBlob *diag,
                                  const Vector<const char *> &entryPoints, const litestl::io::ByteWriter &key,
                                  string *diagnostics);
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
          texture(var, type, b);
        }
        break;
      }
      default:
        return; /* Uniform data inside a block: covered by the block's buffer. */
    }
    out_.append(b);
  }

  static void texture(slang::VariableLayoutReflection *var, slang::TypeLayoutReflection *type, ShaderBinding &b)
  {
    const SlangResourceShape shape = type->getResourceShape();
    const bool array = (shape & SLANG_TEXTURE_ARRAY_FLAG) != 0;
    switch (shape & SLANG_RESOURCE_BASE_SHAPE_MASK) {
      case SLANG_TEXTURE_1D:
        b.dimension = WGPUTextureViewDimension_1D;
        break;
      case SLANG_TEXTURE_3D:
        b.dimension = WGPUTextureViewDimension_3D;
        break;
      case SLANG_TEXTURE_CUBE:
        b.dimension = array ? WGPUTextureViewDimension_CubeArray : WGPUTextureViewDimension_Cube;
        break;
      default:
        b.dimension = array ? WGPUTextureViewDimension_2DArray : WGPUTextureViewDimension_2D;
        break;
    }
    const SlangResourceAccess access = type->getResourceAccess();
    if (access == SLANG_RESOURCE_ACCESS_WRITE || access == SLANG_RESOURCE_ACCESS_READ_WRITE) {
      b.kind = BindingKind::StorageTexture;
      b.access = access == SLANG_RESOURCE_ACCESS_WRITE ? WGPUStorageTextureAccess_WriteOnly
                                                       : WGPUStorageTextureAccess_ReadWrite;
      b.format = formatOf(var->getImageFormat());
      return;
    }
    if (shape & SLANG_TEXTURE_SHADOW_FLAG) {
      b.kind = BindingKind::DepthTexture;
      b.sampleType = WGPUTextureSampleType_Depth;
      return;
    }
    b.kind = BindingKind::Texture;
    slang::TypeReflection *element = type->getResourceResultType();
    if (element != nullptr && element->getKind() == slang::TypeReflection::Kind::Vector) {
      element = element->getElementType();
    }
    using Scalar = slang::TypeReflection::ScalarType;
    const Scalar scalar = element ? element->getScalarType() : Scalar::Float32;
    b.sampleType = scalar == Scalar::UInt32  ? WGPUTextureSampleType_Uint
                   : scalar == Scalar::Int32 ? WGPUTextureSampleType_Sint
                                             : WGPUTextureSampleType_Float;
  }

  /** The storage formats WebGPU has without optional features. */
  static WGPUTextureFormat formatOf(SlangImageFormat f)
  {
    switch (f) {
      case SLANG_IMAGE_FORMAT_rgba32f:
        return WGPUTextureFormat_RGBA32Float;
      case SLANG_IMAGE_FORMAT_rgba16f:
        return WGPUTextureFormat_RGBA16Float;
      case SLANG_IMAGE_FORMAT_rg32f:
        return WGPUTextureFormat_RG32Float;
      case SLANG_IMAGE_FORMAT_r32f:
        return WGPUTextureFormat_R32Float;
      case SLANG_IMAGE_FORMAT_rgba8:
        return WGPUTextureFormat_RGBA8Unorm;
      case SLANG_IMAGE_FORMAT_rgba8_snorm:
        return WGPUTextureFormat_RGBA8Snorm;
      case SLANG_IMAGE_FORMAT_rgba32ui:
        return WGPUTextureFormat_RGBA32Uint;
      case SLANG_IMAGE_FORMAT_rgba32i:
        return WGPUTextureFormat_RGBA32Sint;
      case SLANG_IMAGE_FORMAT_rgba16ui:
        return WGPUTextureFormat_RGBA16Uint;
      case SLANG_IMAGE_FORMAT_rgba16i:
        return WGPUTextureFormat_RGBA16Sint;
      case SLANG_IMAGE_FORMAT_rgba8ui:
        return WGPUTextureFormat_RGBA8Uint;
      case SLANG_IMAGE_FORMAT_rgba8i:
        return WGPUTextureFormat_RGBA8Sint;
      case SLANG_IMAGE_FORMAT_rg32ui:
        return WGPUTextureFormat_RG32Uint;
      case SLANG_IMAGE_FORMAT_rg32i:
        return WGPUTextureFormat_RG32Sint;
      case SLANG_IMAGE_FORMAT_r32ui:
        return WGPUTextureFormat_R32Uint;
      case SLANG_IMAGE_FORMAT_r32i:
        return WGPUTextureFormat_R32Sint;
      default:
        return WGPUTextureFormat_Undefined;
    }
  }

  Vector<ShaderBinding> &out_;
};

/**
 * A Slang file system over files compiled into the binary. Slang asks for paths joined to search
 * paths and to the importing file's directory, and for `X.slang-module` before `X.slang`: the
 * directory is ignored, and a name that isn't embedded is "not found".
 */
class MemoryFileSystem : public ISlangFileSystem {
public:
  explicit MemoryFileSystem(const Vector<const EmbeddedFiles *> &sets) : sets_(sets) {}
  virtual ~MemoryFileSystem() = default;

  SLANG_NO_THROW SlangResult SLANG_MCALL queryInterface(SlangUUID const &uuid, void **out) override
  {
    void *p = castAs(uuid);
    *out = p;
    if (p == nullptr) {
      return SLANG_E_NO_INTERFACE;
    }
    addRef();
    return SLANG_OK;
  }
  SLANG_NO_THROW uint32_t SLANG_MCALL addRef() override
  {
    return ++refs_;
  }
  SLANG_NO_THROW uint32_t SLANG_MCALL release() override
  {
    const uint32_t left = --refs_;
    if (left == 0) {
      delete this;
    }
    return left;
  }
  SLANG_NO_THROW void *SLANG_MCALL castAs(const SlangUUID &guid) override
  {
    if (guid == ISlangUnknown::getTypeGuid() || guid == ISlangCastable::getTypeGuid() ||
        guid == ISlangFileSystem::getTypeGuid()) {
      return static_cast<ISlangFileSystem *>(this);
    }
    return nullptr;
  }
  SLANG_NO_THROW SlangResult SLANG_MCALL loadFile(char const *path, ISlangBlob **outBlob) override
  {
    *outBlob = nullptr;
    const char *name = path;
    for (const char *p = path; *p; p++) {
      if (*p == '/' || *p == '\\') {
        name = p + 1;
      }
    }
    for (const EmbeddedFiles *set : sets_) {
      if (const EmbeddedFile *f = set->find(name)) {
        *outBlob = slang_createBlob(f->data, f->size);
        return *outBlob ? SLANG_OK : SLANG_FAIL;
      }
    }
    return SLANG_E_NOT_FOUND;
  }

private:
  Vector<const EmbeddedFiles *> sets_;
  uint32_t refs_ = 0;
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
    case BindingKind::StorageTexture:
      return "storage texture";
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

Status ShaderCompiler::init(DiskCache *cache)
{
  impl_->cache = cache;
  if (cache == nullptr) {
    CDCC_TRY(impl_->makeGlobal());
  }
  return newSession(Vector<string>());
}

const char *ShaderCompiler::buildTag() const
{
  return impl_->global ? impl_->global->getBuildTagString() : "";
}

uint32_t ShaderCompiler::compiled() const
{
  return impl_->compiled;
}

uint32_t ShaderCompiler::fromCache() const
{
  return impl_->fromCache;
}

Status ShaderCompiler::newSession(const Vector<string> &searchPaths)
{
  Impl::Session s;
  s.asked = true;
  s.paths = searchPaths;
  impl_->main = s;
  return impl_->cache == nullptr ? impl_->make(impl_->main) : Status();
}

Status ShaderCompiler::newSession(const Vector<const EmbeddedFiles *> &files, SessionKind kind)
{
  Impl::Session s;
  s.asked = s.embedded = true;
  s.files = files;
  litestl::hash::SipHash128 h;
  for (const EmbeddedFiles *set : files) {
    const litestl::hash::Hash128 one = hashOf(*set);
    h.put(&one, sizeof(one));
  }
  s.filesHash = h.finish();
  Impl::Session &session = impl_->of(kind);
  session = s;
  return impl_->cache == nullptr ? impl_->make(session) : Status();
}

Status ShaderCompiler::Impl::makeGlobal()
{
  if (global) {
    return Status();
  }
  SlangGlobalSessionDesc desc = {};
  if (SLANG_FAILED(slang_createGlobalSession2(&desc, global.writeRef()))) {
    return Status::error(StatusCode::Internal, "Slang made no global session");
  }
  return Status();
}

Status ShaderCompiler::Impl::make(Session &s)
{
  if (s.made) {
    return Status();
  }
  if (!s.asked) {
    return Status::error(StatusCode::FailedPrecondition, "the shader compiler has no such session yet");
  }
  CDCC_TRY(makeGlobal());
  slang::TargetDesc target = {};
  target.format = SLANG_WGSL;
  target.floatingPointMode = SLANG_FLOATING_POINT_MODE_PRECISE;
  slang::SessionDesc desc = {};
  desc.targets = &target;
  desc.targetCount = 1;
  Vector<const char *> paths;
  Slang::ComPtr<ISlangFileSystem> fs;
  if (s.embedded) {
    fs = new MemoryFileSystem(s.files);
    desc.fileSystem = fs;
  }
  else {
    for (const string &p : s.paths) {
      paths.append(p.c_str());
    }
    desc.searchPaths = paths.size() > 0 ? paths.data() : nullptr;
    desc.searchPathCount = SlangInt(paths.size());
  }
  if (SLANG_FAILED(global->createSession(desc, s.made.writeRef()))) {
    return Status::error(StatusCode::Internal, "Slang made no session");
  }
  return Status();
}

/* Slang's version is one of the pins, and the session's options are in this file, which is hashed too. */
litestl::io::ByteWriter ShaderCompiler::Impl::key(const Session &session, bool source, const char *what,
                                                  const Vector<const char *> &entryPoints)
{
  static const litestl::hash::Hash128 code = hashOf(embedded::gpu_program_sources);
  litestl::io::ByteWriter k;
  k.put(&gpuPinsHash(), sizeof(code));
  k.put(&code, sizeof(code));
  k.put(&session.filesHash, sizeof(code));
  k.u32(source ? 1 : 0);
  k.str(what);
  for (const char *name : entryPoints) {
    k.str(name);
  }
  return k;
}

bool ShaderCompiler::Impl::load(const Session &session, const litestl::io::ByteWriter &key, CompiledProgram *out,
                                string *warnings)
{
  std::vector<uint8_t> bytes;
  if (cache == nullptr || !session.embedded || !cache->load(CacheKind::Program, key, &bytes)) {
    return false;
  }
  litestl::io::ByteReader r(bytes.data(), bytes.size());
  const auto text = [&]() { return string(std::string(r.str()).c_str()); };
  CompiledProgram p;
  p.wgsl = text();
  for (uint32_t n = r.u32(); n > 0 && !r.failed(); n--) {
    EntryPointInfo e;
    e.name = text();
    e.stage = WGPUShaderStage(r.u64());
    p.entryPoints.append(e);
  }
  for (uint32_t n = r.u32(); n > 0 && !r.failed(); n--) {
    ShaderBinding b;
    b.name = text();
    b.group = r.u32();
    b.binding = r.u32();
    b.kind = BindingKind(r.u32());
    b.dimension = WGPUTextureViewDimension(r.u32());
    b.sampleType = WGPUTextureSampleType(r.u32());
    b.format = WGPUTextureFormat(r.u32());
    b.access = WGPUStorageTextureAccess(r.u32());
    b.size = r.u64();
    b.visibility = WGPUShaderStage(r.u64());
    b.usedBy = r.u32();
    p.bindings.append(b);
  }
  const string said = text();
  if (!r.at_end()) {
    return false;
  }
  *out = p;
  if (warnings != nullptr) {
    *warnings += said;
  }
  fromCache++;
  return true;
}

void ShaderCompiler::Impl::store(const Session &session, const litestl::io::ByteWriter &key,
                                 const CompiledProgram &program, const string &warnings)
{
  if (cache == nullptr || !session.embedded) {
    return;
  }
  litestl::io::ByteWriter w;
  w.str(program.wgsl.c_str());
  w.u32(uint32_t(program.entryPoints.size()));
  for (const EntryPointInfo &e : program.entryPoints) {
    w.str(e.name.c_str());
    w.u64(uint64_t(e.stage));
  }
  w.u32(uint32_t(program.bindings.size()));
  for (const ShaderBinding &b : program.bindings) {
    w.str(b.name.c_str());
    w.u32(b.group);
    w.u32(b.binding);
    w.u32(uint32_t(b.kind));
    w.u32(uint32_t(b.dimension));
    w.u32(uint32_t(b.sampleType));
    w.u32(uint32_t(b.format));
    w.u32(uint32_t(b.access));
    w.u64(b.size);
    w.u64(uint64_t(b.visibility));
    w.u32(b.usedBy);
  }
  w.str(warnings.c_str());
  cache->store(CacheKind::Program, key.data(), key.size(), w.data(), w.size());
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

Result<CompiledProgram> ShaderCompiler::Impl::compile(Session &session, slang::IModule *module, const char *moduleName,
                                                      slang::IBlob *diag, const Vector<const char *> &entryPoints,
                                                      const litestl::io::ByteWriter &key, string *diagnostics)
{
  string warnings = diag != nullptr ? blobText(diag) : string();
  compiled++;
  Result<CompiledProgram> program = link(session.made, module, moduleName, entryPoints, &warnings);
  if (program.ok()) {
    store(session, key, program.value(), warnings);
  }
  if (diagnostics != nullptr) {
    *diagnostics += warnings;
  }
  return program;
}

Result<CompiledProgram> ShaderCompiler::compileSource(const char *moduleName, const char *source,
                                                      const Vector<const char *> &entryPoints, string *diagnostics,
                                                      SessionKind kind)
{
  Impl::Session &session = impl_->of(kind);
  /* Not the module's name: generated programs are numbered, and the number doesn't reach the WGSL. */
  const litestl::io::ByteWriter key = Impl::key(session, true, source, entryPoints);
  CompiledProgram kept;
  if (impl_->load(session, key, &kept, diagnostics)) {
    return kept;
  }
  CDCC_TRY(impl_->make(session));
  Slang::ComPtr<slang::IBlob> diag;
  /* A name no `import` can say. A program from the cache was never loaded into the session, and the keys leave out
   * other modules made from text, so importing one must fail whether the cache is full or not. */
  const string hidden = string(moduleName) + " (made from text)";
  slang::IModule *module =
      session.made->loadModuleFromSourceString(hidden.c_str(), moduleName, source, diag.writeRef());
  if (module == nullptr) {
    return Status::error(StatusCode::InvalidArgument,
                         string(moduleName) + ": loading failed\n" + blobText(diag).c_str());
  }
  return impl_->compile(session, module, moduleName, diag, entryPoints, key, diagnostics);
}

Result<CompiledProgram> ShaderCompiler::compileModule(const char *moduleName, const Vector<const char *> &entryPoints,
                                                      string *diagnostics)
{
  Impl::Session &session = impl_->main;
  const litestl::io::ByteWriter key = Impl::key(session, false, moduleName, entryPoints);
  CompiledProgram kept;
  if (impl_->load(session, key, &kept, diagnostics)) {
    return kept;
  }
  CDCC_TRY(impl_->make(session));
  Slang::ComPtr<slang::IBlob> diag;
  slang::IModule *module = session.made->loadModule(moduleName, diag.writeRef());
  if (module == nullptr) {
    return Status::error(StatusCode::NotFound, string(moduleName) + ": loading failed\n" + blobText(diag).c_str());
  }
  return impl_->compile(session, module, moduleName, diag, entryPoints, key, diagnostics);
}

} // namespace forgedcc::gpu
