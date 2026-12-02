#include "forgedcc/gpu/shader_compiler.h"

#include <slang-com-ptr.h>
#include <slang.h>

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

} // namespace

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

Result<string> ShaderCompiler::compileWgsl(const char *moduleName, const char *source,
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

  slang::IModule *module = impl_->session->loadModuleFromSourceString(moduleName, moduleName, source, diag.writeRef());
  if (module == nullptr) {
    return failed("loading");
  }
  note();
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
  const SlangResult composed = impl_->session->createCompositeComponentType(
      parts.data(), SlangInt(parts.size()), composite.writeRef(), diag.writeRef());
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
  return blobText(code);
}

} // namespace forgedcc::gpu
