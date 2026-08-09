#pragma once
#include <cstddef>
#include <cstdint>
#include <sys/types.h>
#include <new>
using mach_vm_address_t = uint64_t;
using vm_address_t = uintptr_t;
using cpu_type_t = int32_t;
using kern_return_t = int;
static constexpr kern_return_t KERN_SUCCESS = 0;
static constexpr cpu_type_t CPU_TYPE_X86_64 = 0x01000007;
inline int IOLog(const char*, ...) { return 0; }
class KernelPatcher {};
namespace UserPatcher {
struct ProcInfo {
    enum ProcFlags : uint32_t { MatchExact=1, MatchPrefix=2, MatchSuffix=3, MatchAny=4, MatchMask=7 };
    const char *path; uint32_t len; uint32_t section; ProcFlags flags;
};
enum class FileSegment : uint32_t { SegmentTextText=0 };
struct BinaryModPatch {
    cpu_type_t cpu; uint8_t *find; uint8_t *replace; size_t size; size_t skip; size_t count; FileSegment segment; uint32_t section;
};
struct BinaryModInfo { const char *path; BinaryModPatch *patches; size_t count; };
}
namespace LiluAPI {
enum class Error { NoError, Error };
enum class Requirements { AllowNormal };
}
struct LiluStub {
    template<typename T> LiluAPI::Error onPatcherLoad(T) { return LiluAPI::Error::NoError; }
    template<typename... T> LiluAPI::Error onProcLoad(T...) { return LiluAPI::Error::NoError; }
};
static LiluStub lilu;
class MachInfo {
public:
    static constexpr size_t HeaderSize = 8192;
    static MachInfo* create() { return nullptr; }
    static void deleter(MachInfo*) {}
    kern_return_t init(const char**) { return KERN_SUCCESS; }
    void deinit() {}
    kern_return_t setRunningAddresses(mach_vm_address_t) { return KERN_SUCCESS; }
    mach_vm_address_t solveSymbol(const char*) { return 0; }
};
struct PluginConfiguration {
    const char *name; uint32_t version; LiluAPI::Requirements req;
    const char **disable; size_t disableNum; const char **beta; size_t betaNum;
    const char **debug; size_t debugNum; int minKernel; int maxKernel; void (*start)();
};
inline uint32_t parseModuleVersion(const char*) { return 0; }
#define CAT2(a,b) a##b
#define CAT(a,b) CAT2(a,b)
#define ADDPR(x) x
#define STR2(x) #x
#define xStringify(x) STR2(x)
namespace KernelVersion { static constexpr int Sierra=16; static constexpr int HighSierra=17; }
