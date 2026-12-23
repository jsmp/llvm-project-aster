//===--- Aster.cpp - Aster ToolChain Implementations ----------*- C++ -*-===//

#include "Aster.h"
#include "clang/Config/config.h"
#include "clang/Driver/CommonArgs.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "llvm/Support/Path.h"

using namespace clang;
using namespace clang::driver;
using namespace clang::driver::toolchains;
using namespace clang::driver::tools;
using namespace llvm::opt;

void aster::Linker::ConstructJob(Compilation &C, const JobAction &JA,
                                 const InputInfo &Output,
                                 const InputInfoList &Inputs,
                                 const ArgList &Args,
                                 const char *LinkingOutput) const {
  const auto &TC = static_cast<const Aster &>(getToolChain());
  const Driver &D = TC.getDriver();
  const bool Relocatable = Args.hasArg(options::OPT_r);
  const bool Shared = Args.hasArg(options::OPT_shared);
  const bool Static = Args.hasArg(options::OPT_static);
  const bool Pie = !Relocatable && !Shared && !Static &&
                   !Args.hasArg(options::OPT_nopie) &&
                   Args.hasFlag(options::OPT_pie, options::OPT_no_pie,
                                TC.isPIEDefault(Args));
  ArgStringList CmdArgs;

  Args.ClaimAllArgs(options::OPT_g_Group);
  Args.ClaimAllArgs(options::OPT_emit_llvm);
  Args.ClaimAllArgs(options::OPT_w);

  if (!D.SysRoot.empty())
    CmdArgs.push_back(Args.MakeArgString("--sysroot=" + D.SysRoot));
  if (Relocatable)
    CmdArgs.push_back("-r");
  else if (Shared)
    CmdArgs.push_back("-shared");
  else if (Static)
    CmdArgs.push_back("-static");
  else {
    if (Pie)
      CmdArgs.push_back("-pie");
    CmdArgs.push_back("--dynamic-linker");
    CmdArgs.push_back("/system/libexec/ld.so");
  }
  if (!Relocatable) {
    // Like OpenBSD, publish the unwind index for executable and shared links.
    CmdArgs.push_back("--eh-frame-hdr");
  }
  if (!Relocatable && !Shared) {
    CmdArgs.push_back("-T");
    CmdArgs.push_back(Args.MakeArgString(D.SysRoot + "/usr/lib/aster.ld"));
  }
  if (Args.hasArg(options::OPT_rdynamic))
    CmdArgs.push_back("--export-dynamic");
  if (Args.hasArg(options::OPT_s))
    CmdArgs.push_back("-s");
  CmdArgs.push_back("-o");
  CmdArgs.push_back(Output.getFilename());

  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nostartfiles,
                   options::OPT_r)) {
    if (!Shared) {
      const char *Crt0 = Static ? "/usr/lib/crt0_static.o" : "/usr/lib/crt0.o";
      CmdArgs.push_back(Args.MakeArgString(D.SysRoot + Crt0));
    }
    CmdArgs.push_back(
        Args.MakeArgString(D.SysRoot + "/usr/lib/aster_elf_note.o"));
    CmdArgs.push_back(Args.MakeArgString(D.SysRoot + "/usr/lib/crti.o"));
    CmdArgs.push_back(Args.MakeArgString(
        D.SysRoot + (Shared ? "/usr/lib/crtbeginS.o" : "/usr/lib/crtbegin.o")));
  }

  Args.addAllArgs(CmdArgs,
                  {options::OPT_L, options::OPT_T_Group, options::OPT_u});
  TC.AddFilePathLibArgs(Args, CmdArgs);
  AddLinkerInputs(TC, Inputs, Args, CmdArgs, JA);

  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nodefaultlibs,
                   options::OPT_r)) {
    if (D.CCCIsCXX() && TC.ShouldLinkCXXStdlib(Args)) {
      TC.AddCXXStdlibLibArgs(Args, CmdArgs);
      CmdArgs.push_back("-lm");
    }
    if (!Args.hasArg(options::OPT_nolibc))
      CmdArgs.push_back("-lc");
    AddRunTimeLibs(TC, D, CmdArgs, Args);
  }

  if (!Args.hasArg(options::OPT_nostdlib, options::OPT_nostartfiles,
                   options::OPT_r)) {
    CmdArgs.push_back(Args.MakeArgString(
        D.SysRoot + (Shared ? "/usr/lib/crtendS.o" : "/usr/lib/crtend.o")));
    CmdArgs.push_back(Args.MakeArgString(D.SysRoot + "/usr/lib/crtn.o"));
  }

  const char *Exec = Args.MakeArgString(TC.GetLinkerPath());
  C.addCommand(std::make_unique<Command>(JA, *this,
                                         ResponseFileSupport::AtFileCurCP(),
                                         Exec, CmdArgs, Inputs, Output));
}

Aster::Aster(const Driver &D, const llvm::Triple &Triple, const ArgList &Args)
    : Generic_ELF(D, Triple, Args) {
  getFilePaths().push_back(concat(D.SysRoot, "/usr/lib"));
}

DerivedArgList *
Aster::TranslateArgs(const DerivedArgList &Args, StringRef BoundArch,
                     Action::OffloadKind DeviceOffloadKind) const {
  DerivedArgList *DAL =
      Generic_ELF::TranslateArgs(Args, BoundArch, DeviceOffloadKind);
  if (!DAL) {
    DAL = new DerivedArgList(Args.getBaseArgs());
    for (Arg *A : Args)
      DAL->append(A);
  }

  if (!DAL->hasArg(options::OPT_mcmodel_EQ))
    DAL->AddJoinedArg(nullptr,
                      getDriver().getOpts().getOption(options::OPT_mcmodel_EQ),
                      "large");
  return DAL;
}

void Aster::AddClangSystemIncludeArgs(const ArgList &DriverArgs,
                                      ArgStringList &CC1Args) const {
  if (DriverArgs.hasArg(options::OPT_nostdinc))
    return;
  if (!DriverArgs.hasArg(options::OPT_nobuiltininc)) {
    SmallString<128> Dir(getDriver().ResourceDir);
    llvm::sys::path::append(Dir, "include");
    addSystemInclude(DriverArgs, CC1Args, Dir.str());
  }
  if (!DriverArgs.hasArg(options::OPT_nostdlibinc))
    addExternCSystemInclude(DriverArgs, CC1Args,
                            concat(getDriver().SysRoot, "/usr/include"));
}

void Aster::addLibCxxIncludePaths(const ArgList &DriverArgs,
                                  ArgStringList &CC1Args) const {
  addSystemInclude(DriverArgs, CC1Args,
                   concat(getDriver().SysRoot, "/usr/include/c++/v1"));
}

void Aster::AddCXXStdlibLibArgs(const ArgList &Args,
                                ArgStringList &CmdArgs) const {
  CmdArgs.push_back("-lc++");
  if (Args.hasArg(options::OPT_fexperimental_library))
    CmdArgs.push_back("-lc++experimental");
  CmdArgs.push_back("-lc++abi");
  CmdArgs.push_back("-lunwind");
}

Tool *Aster::buildLinker() const { return new tools::aster::Linker(*this); }
