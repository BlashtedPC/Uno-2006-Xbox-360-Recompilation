// Private synthetic test lane, not yet called by the player installer.
#include <jni.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <clang/Basic/Diagnostic.h>
#include <clang/Basic/DiagnosticOptions.h>
#include <clang/Driver/Compilation.h>
#include <clang/Driver/Driver.h>
#include <clang/Driver/Job.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/CompilerInvocation.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/FrontendTool/Utils.h>
#include <lld/Common/Driver.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <llvm/TargetParser/Host.h>

LLD_HAS_DRIVER(elf)
namespace {
namespace fs=std::filesystem;
std::mutex lock;
bool linker_reusable=true;
std::once_flag initialize;

bool run_driver(const std::vector<std::string>& args, llvm::raw_ostream& log, bool do_link=false) {
    using namespace clang;
    std::call_once(initialize, [] {
        llvm::InitializeAllTargetInfos();
        llvm::InitializeAllTargets();
        llvm::InitializeAllTargetMCs();
        llvm::InitializeAllAsmPrinters();
        llvm::InitializeAllAsmParsers();
    });
    llvm::IntrusiveRefCntPtr<DiagnosticIDs> ids(new DiagnosticIDs);
    DiagnosticOptions diag_options;
    TextDiagnosticPrinter printer(log, diag_options);
    DiagnosticsEngine diagnostics(ids, diag_options, &printer, false);
    std::vector<const char*> argv;
    for (const auto& v:args) argv.push_back(v.c_str());
    driver::Driver driver(argv.front(), llvm::sys::getDefaultTargetTriple(), diagnostics);
    driver.setCheckInputsExist(true);
    std::unique_ptr<driver::Compilation> plan(driver.BuildCompilation(argv));
    if (!plan || diagnostics.hasErrorOccurred() || plan->getJobs().size()!=1) return false;
    const auto& command=*plan->getJobs().begin();
    auto flags=llvm::ArrayRef<const char*>(command.getArguments());
    if (do_link) {
        // Consume the driver's argument plan. Never execute its tool path.
        if (!linker_reusable || fs::path(command.getExecutable()).filename()!="ld.lld") return false;
        std::vector<const char*> lld_args{"ld.lld"};
        lld_args.insert(lld_args.end(),flags.begin(),flags.end());
        const auto result=lld::lldMain(lld_args,log,log,{{lld::Gnu,&lld::elf::link}});
        linker_reusable=result.canRunAgain;
        return result.retCode==0;
    }
    if (flags.empty() || llvm::StringRef(flags.front())!="-cc1") return false;
    auto invocation=std::make_shared<CompilerInvocation>();
    if (!CompilerInvocation::CreateFromArgs(*invocation,flags.drop_front(),diagnostics,argv.front())) return false;
    CompilerInstance instance(std::move(invocation));
    auto vfs=llvm::vfs::getRealFileSystem();
    instance.createDiagnostics(*vfs,&printer,false);
    return instance.hasDiagnostics() && ExecuteCompilerInvocation(&instance);
}

std::string run(const fs::path& dir, const fs::path& sysroot, const fs::path& resources) {
    std::lock_guard guard(lock);
    if (!linker_reusable) return "The isolated compiler process must restart after a linker failure.";
    const auto clean_directory=[](const fs::path& p) {
        return p.is_absolute() && fs::is_directory(p) && fs::canonical(p)==p;
    };
    if (!clean_directory(dir) || !clean_directory(sysroot) || !clean_directory(resources) ||
        !fs::is_regular_file(sysroot/"usr/include/stdint.h") ||
        !fs::is_regular_file(resources/"include/stddef.h")) return "Missing or invalid smoke-test directories.";
    const auto cpp=dir/"fixture.cpp", obj=dir/"fixture.o", so=dir/"libfixture.so";
    for (const auto& p:{cpp,obj,so}) if (fs::exists(fs::symlink_status(p))) return "Use a fresh private smoke-test directory.";
    { std::ofstream f(cpp); f<<"#include <stdint.h>\n#include <stddef.h>\nextern \"C\" int fixture(uint32_t x) { return int(x ^ sizeof(size_t)); }\n"; if (!f) return "Failed to write the fixture."; }
    std::string report; llvm::raw_string_ostream log(report);
    bool compiled=run_driver({(dir/"clang++").string(),"--driver-mode=g++","--no-default-config","--target=aarch64-linux-android29",
        "--sysroot="+sysroot.string(),"-resource-dir",resources.string(),"-std=c++17","-fPIC","-O2",
        "-fno-exceptions","-fno-rtti","-c",cpp.string(),"-o",obj.string()},log);
    if (!compiled) return "Clang failed: "+report.substr(0,4000);
    std::string in=obj.string(),out=so.string();
    const char* argv[]={"ld.lld","-shared","--no-undefined","-z","max-page-size=16384","-soname","libfixture.so","-o",out.c_str(),in.c_str()};
    auto result=lld::lldMain(argv,log,log,{{lld::Gnu,&lld::elf::link}});
    linker_reusable=result.canRunAgain;
    if (result.retCode!=0 || !fs::is_regular_file(so)) return "LLD failed: "+report.substr(0,4000);
    return {};
}

std::string read(JNIEnv* env,jstring value) {
    if (!value) return {};
    const char* bytes=env->GetStringUTFChars(value,nullptr);
    if (!bytes) return {};
    std::string copy(bytes);
    env->ReleaseStringUTFChars(value,bytes);
    return copy;
}
} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_blashted_unorecomp_setup_NativeCompilerProof_run(JNIEnv* env,jclass,jstring job,jstring sysroot,jstring resources) {
    try {
        auto result=run(read(env,job),read(env,sysroot),read(env,resources));
        if (env->ExceptionCheck()) return nullptr;
        return env->NewStringUTF(result.c_str());
    } catch (const std::exception&) {
        return env->NewStringUTF("The compiler could not use the private fixture directories.");
    }
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_blashted_unorecomp_setup_LocalUnoCompiler_runTrusted(JNIEnv* env,jclass,jstring driver_name,jobjectArray arguments,jboolean link) {
    try {
        if (!driver_name || !arguments) return env->NewStringUTF("No verified UNO build plan.");
        const auto count=env->GetArrayLength(arguments);
        if (count<1 || count>4096) return env->NewStringUTF("Invalid UNO build plan size.");
        const auto name=read(env,driver_name);
        const fs::path driver_path(name);
        if (!driver_path.is_absolute() || driver_path.filename()!="clang++")
            return env->NewStringUTF("Invalid internal compiler path.");
        std::vector<std::string> argv{name,"--driver-mode=g++","--no-default-config"};
        argv.reserve(count+2);
        size_t bytes=0;
        for (jsize i=0;i<count;i++) {
            auto item=static_cast<jstring>(env->GetObjectArrayElement(arguments,i));
            if (env->ExceptionCheck()) return nullptr;
            auto arg=read(env,item);
            env->DeleteLocalRef(item);
            if (env->ExceptionCheck()) return nullptr;
            if (arg.empty() || arg.front()=='@' || (bytes+=arg.size())>1024*1024)
                return env->NewStringUTF("Invalid internal compiler argument.");
            argv.push_back(std::move(arg));
        }
        std::lock_guard guard(lock);
        std::string report;
        llvm::raw_string_ostream log(report);
        bool ok=run_driver(argv,log,link);
        // JNI strings use modified UTF-8, so sanitize compiler diagnostics.
        if (ok) return env->NewStringUTF("");
        if (report.empty()) report=link ? "The internal linker rejected the build plan." : "The internal compiler rejected the build plan.";
        if (report.size()>4000) report=report.substr(report.size()-4000);
        for (auto& c:report) if (static_cast<unsigned char>(c)>=127 || (c<32 && c!='\n' && c!='\r' && c!='\t')) c='?';
        return env->NewStringUTF(report.c_str());
    } catch (...) {
        return env->NewStringUTF("Could not use the internal UNO compiler.");
    }
}