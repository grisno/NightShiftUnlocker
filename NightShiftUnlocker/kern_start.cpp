//
//  kern_start.cpp
//  NightShiftUnlocker
//
//  Created by FireWolf on 2017-05-19.
//  Copyright © 2017 FireWolf. All rights reserved.
//

#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_file.hpp>
#include <Headers/kern_mach.hpp>
#include <sys/vnode.h>
#include <mach-o/fat.h>
#include <mach-o/loader.h>
#include <libkern/OSByteOrder.h>

/**
    Read bytes from the given path.

    @param fromPath The path of a file
    @param atOffset Start to read at the given offset
    @param numBytes Total number of bytes to read
    @return An array of bytes on success, `NULL` otherwise.
 */
static uint8_t* readBytes(const char* fromPath, off_t atOffset, size_t numBytes)
{
    if (fromPath == NULL || atOffset < 0 || numBytes == 0)
    {
        IOLog("NightShiftUnlocker::readBytes() Error: Invalid arguments.\n");
        return NULL;
    }

    vnode_t node = NULL;
    vfs_context_t context = vfs_context_create(NULL);

    if (context == NULL)
    {
        IOLog("NightShiftUnlocker::readBytes() Error: Failed to create a VFS context.\n");
        return NULL;
    }

    if (vnode_lookup(fromPath, 0, &node, context) != 0)
    {
        IOLog("NightShiftUnlocker::readBytes() Error: Failed to look up the file.\n");
        vfs_context_rele(context);
        return NULL;
    }

    uint8_t* buffer = new uint8_t[numBytes];

    if (buffer == NULL)
    {
        IOLog("NightShiftUnlocker::readBytes() Error: Failed to allocate %zu bytes.\n", numBytes);
        vnode_put(node);
        vfs_context_rele(context);
        return NULL;
    }

    if (FileIO::readFileData(buffer, atOffset, numBytes, node, context) != 0)
    {
        IOLog("NightShiftUnlocker::readBytes() Error: Failed to read bytes.\n");
        delete [] buffer;
        buffer = NULL;
    }

    vnode_put(node);
    vfs_context_rele(context);

    return buffer;
}

static void lmemcpy(void* dst, const void* src, size_t length)
{
    for (size_t index = 0; index < length; ++index)
    {
        ((uint8_t*) dst)[index] = ((const uint8_t*) src)[index];
    }
}

/**
    Translate a Mach-O virtual address into a file offset for the x86_64 slice.

    The old implementation passed the value returned by MachInfo::solveSymbol()
    directly to FileIO as an on-disk offset. That only works when the relevant
    segment happens to have matching VM/file offsets. This routine performs the
    correct segment-relative translation and also accounts for FAT binaries.

    @param fromPath Mach-O path
    @param vmAddress Symbol virtual address returned without a slide
    @param fileOffset Resulting absolute file offset
    @return true on success, false otherwise
 */
static bool vmAddressToFileOffset(const char* fromPath,
                                  mach_vm_address_t vmAddress,
                                  off_t& fileOffset)
{
    fileOffset = 0;

    if (fromPath == NULL || vmAddress == 0)
    {
        IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Invalid arguments.\n");
        return false;
    }

    vnode_t node = NULL;
    vfs_context_t context = vfs_context_create(NULL);

    if (context == NULL)
    {
        IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Failed to create a VFS context.\n");
        return false;
    }

    if (vnode_lookup(fromPath, 0, &node, context) != 0)
    {
        IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Failed to look up the Mach-O file.\n");
        vfs_context_rele(context);
        return false;
    }

    uint8_t* headerBuffer = new uint8_t[MachInfo::HeaderSize];
    if (headerBuffer == NULL)
    {
        IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Failed to allocate the Mach-O header buffer.\n");
        vnode_put(node);
        vfs_context_rele(context);
        return false;
    }

    bool success = false;
    off_t sliceOffset = 0;

    do
    {
        if (FileIO::readFileData(headerBuffer, 0, MachInfo::HeaderSize, node, context) != 0)
        {
            IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Failed to read the Mach-O header.\n");
            break;
        }

        uint32_t magic = *reinterpret_cast<uint32_t*>(headerBuffer);

        if (magic == FAT_MAGIC || magic == FAT_CIGAM)
        {
            fat_header* fatHeader = reinterpret_cast<fat_header*>(headerBuffer);
            uint32_t numArchitectures = magic == FAT_CIGAM
                ? OSSwapInt32(fatHeader->nfat_arch)
                : fatHeader->nfat_arch;

            size_t architectureTableSize = sizeof(fat_header) +
                static_cast<size_t>(numArchitectures) * sizeof(fat_arch);

            if (architectureTableSize > MachInfo::HeaderSize)
            {
                IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: FAT architecture table exceeds the header buffer.\n");
                break;
            }

            fat_arch* architectures = reinterpret_cast<fat_arch*>(headerBuffer + sizeof(fat_header));
            bool foundX8664 = false;

            for (uint32_t index = 0; index < numArchitectures; ++index)
            {
                cpu_type_t cpu = magic == FAT_CIGAM
                    ? static_cast<cpu_type_t>(OSSwapInt32(architectures[index].cputype))
                    : architectures[index].cputype;

                if (cpu == CPU_TYPE_X86_64)
                {
                    uint32_t rawOffset = magic == FAT_CIGAM
                        ? OSSwapInt32(architectures[index].offset)
                        : architectures[index].offset;

                    sliceOffset = static_cast<off_t>(rawOffset);
                    foundX8664 = true;
                    break;
                }
            }

            if (!foundX8664)
            {
                IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: No x86_64 slice was found.\n");
                break;
            }

            if (FileIO::readFileData(headerBuffer, sliceOffset, MachInfo::HeaderSize, node, context) != 0)
            {
                IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Failed to read the x86_64 Mach-O header.\n");
                break;
            }

            magic = *reinterpret_cast<uint32_t*>(headerBuffer);
        }

        if (magic != MH_MAGIC_64)
        {
            IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Unsupported Mach-O magic 0x%08X.\n", magic);
            break;
        }

        mach_header_64* machHeader = reinterpret_cast<mach_header_64*>(headerBuffer);
        uint8_t* commandPointer = headerBuffer + sizeof(mach_header_64);
        uint8_t* headerEnd = headerBuffer + MachInfo::HeaderSize;

        for (uint32_t index = 0; index < machHeader->ncmds; ++index)
        {
            if (commandPointer + sizeof(load_command) > headerEnd)
            {
                IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Load command header is out of bounds.\n");
                break;
            }

            load_command* command = reinterpret_cast<load_command*>(commandPointer);

            if (command->cmdsize < sizeof(load_command) || commandPointer + command->cmdsize > headerEnd)
            {
                IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: Invalid Mach-O load command size.\n");
                break;
            }

            if (command->cmd == LC_SEGMENT_64 && command->cmdsize >= sizeof(segment_command_64))
            {
                segment_command_64* segment = reinterpret_cast<segment_command_64*>(command);

                if (vmAddress >= segment->vmaddr)
                {
                    uint64_t delta = static_cast<uint64_t>(vmAddress - segment->vmaddr);

                    // Only file-backed bytes can be read from disk.
                    if (delta < segment->filesize)
                    {
                        uint64_t absoluteOffset = static_cast<uint64_t>(sliceOffset) +
                                                  segment->fileoff + delta;

                        if (absoluteOffset > static_cast<uint64_t>(INT64_MAX))
                        {
                            IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: File offset is out of range.\n");
                            break;
                        }

                        fileOffset = static_cast<off_t>(absoluteOffset);
                        success = true;
                        break;
                    }
                }
            }

            commandPointer += command->cmdsize;
        }

        if (!success)
        {
            IOLog("NightShiftUnlocker::vmAddressToFileOffset() Error: No file-backed segment contains VM address 0x%llX.\n",
                  static_cast<unsigned long long>(vmAddress));
        }
    }
    while (false);

    delete [] headerBuffer;
    vnode_put(node);
    vfs_context_rele(context);

    return success;
}

// MARK: Boot Arguments
static const char* bootArgDisable[] = {"-nsuoff"};
static const char* bootArgDebug[] = {"-nsudbg"};
static const char* bootArgBeta[] = {"-nsubeta"};

// MARK: Night Shift Unlocker
static const uint32_t SectionActive = 1;
static const char CoreBrightnessBinaryPathAA[] = "/System/Library/PrivateFrameworks/CoreBrightness.framework/Versions/A/CoreBrightness";
static const char* CoreBrightnessBinaryAA = CoreBrightnessBinaryPathAA;
static const char symbolAA[] = "_CBU_IsNightShiftSupported";

static const char CoreBrightnessDaemonAA[] = "/usr/libexec/corebrightnessd";
static const char NotificationCenterAA[] = "/System/Library/CoreServices/NotificationCenter.app/Contents/MacOS/NotificationCenter";
static const char SystemPreferencesAA[] = "/Applications/System Preferences.app/Contents/MacOS/System Preferences";

static const size_t numProcessesAA = 3;

using ProcFlags = UserPatcher::ProcInfo::ProcFlags;
static UserPatcher::ProcInfo processesAA[] =
{
    {CoreBrightnessDaemonAA, static_cast<uint32_t>(sizeof(CoreBrightnessDaemonAA) - 1), SectionActive, UserPatcher::ProcInfo::ProcFlags::MatchExact},
    {NotificationCenterAA, static_cast<uint32_t>(sizeof(NotificationCenterAA) - 1), SectionActive, UserPatcher::ProcInfo::ProcFlags::MatchExact},
    {SystemPreferencesAA, static_cast<uint32_t>(sizeof(SystemPreferencesAA) - 1), SectionActive, UserPatcher::ProcInfo::ProcFlags::MatchExact}
};

static const size_t numBytesBufferAA = 32;
static const size_t numBytesPatchAA = 5;
static_assert(numBytesPatchAA <= numBytesBufferAA, "Patch prefix cannot exceed the search buffer.");

static uint8_t findBytesAA[numBytesBufferAA] = {};

// TODO: MORE TEST REQUIRED
static uint8_t replBytesAA[numBytesBufferAA] =
{
    0x31, 0xC0,     // xor eax, eax
    0xFF, 0xC0,     // inc eax
    0xC3            // ret
};

static UserPatcher::BinaryModPatch patchAA =
{
    CPU_TYPE_X86_64,
    findBytesAA,
    replBytesAA,
    numBytesBufferAA,
    0,
    1,
    UserPatcher::FileSegment::SegmentTextText,
    SectionActive
};

static const size_t numModsAA = 1;

// Keep the modification disabled until generatePatches() has built a valid
// search/replace buffer. This makes failures fail-safe instead of leaving a
// zero-filled search pattern registered with Lilu.
static UserPatcher::BinaryModInfo modAA =
{
    CoreBrightnessBinaryAA,
    &patchAA,
    0
};

/**
    Dynamically generate binary patches for CoreBrightness.

    @param unused Unused user context
    @param patcher The kernel patcher instance
 */
static void generatePatches(void* unused, KernelPatcher &patcher)
{
    (void) unused;
    (void) patcher;

    IOLog("NightShiftUnlocker::generatePatches() Patcher callback started.\n");

    // Fail safe on every invocation. The patch is enabled only after all
    // validation and file reads complete successfully.
    modAA.count = 0;

    MachInfo* info = MachInfo::create();

    if (info == NULL)
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to create the Mach info; patch disabled.\n");
        return;
    }

    if (info->init(&CoreBrightnessBinaryAA) != KERN_SUCCESS)
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to initialize the Mach info; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    // Setting a zero slide makes solveSymbol() return the original Mach-O
    // virtual address rather than a runtime address.
    if (info->setRunningAddresses(0) != KERN_SUCCESS)
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to set the running address; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    mach_vm_address_t address = info->solveSymbol(symbolAA);
    if (address == 0)
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to resolve the symbol; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    IOLog("NightShiftUnlocker::generatePatches() Found symbol @ 0x%llX.\n",
          static_cast<unsigned long long>(address));

    off_t fileOffset = 0;
    if (!vmAddressToFileOffset(CoreBrightnessBinaryAA, address, fileOffset))
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to translate the symbol address to a file offset; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    IOLog("NightShiftUnlocker::generatePatches() Symbol file offset: 0x%llX.\n",
          static_cast<unsigned long long>(fileOffset));

    size_t length = numBytesBufferAA;
    uint8_t* buffer = readBytes(CoreBrightnessBinaryAA, fileOffset, length);

    if (buffer == NULL)
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to read CoreBrightness; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    IOLog("NightShiftUnlocker::generatePatches() %zu bytes have been read.\n", length);

    size_t offset = numBytesPatchAA;
    lmemcpy(findBytesAA, buffer, length);
    lmemcpy(replBytesAA + offset, buffer + offset, length - offset);

    delete [] buffer;

    // Enable the single binary modification only after a complete patch was
    // generated. No recoverable failure above can cause a kernel panic.
    modAA.count = numModsAA;

    IOLog("NightShiftUnlocker::generatePatches() Binary patch generated and enabled.\n");

    info->deinit();
    MachInfo::deleter(info);
}

static bool unlock()
{
    IOLog("NSUnlocker::unlock() Attempt to unlock the Night Shift...\n");

    // Register the patch generator.
    LiluAPI::Error retVal = lilu.onPatcherLoad(generatePatches);

    if (retVal != LiluAPI::Error::NoError)
    {
        IOLog("NSUnlocker::unlock() Error: Unable to register the patch generator.\n");
        return false;
    }

    retVal = lilu.onProcLoad(processesAA, numProcessesAA, NULL, NULL, &modAA, numModsAA);

    if (retVal != LiluAPI::Error::NoError)
    {
        IOLog("NSUnlocker::unlock() Error: Unable to register the process patches.\n");
        return false;
    }

    return true;
}

// MARK: Start the unlocker
static void startUnlocker()
{
    IOLog("NightShiftUnlocker::startUnlocker() Started...\n");

    if (unlock())
    {
        IOLog("NightShiftUnlocker: Unlock request has been submitted.\n");
    }
    else
    {
        // A plugin registration failure must not take the whole OS down.
        IOLog("NightShiftUnlocker: Failed to submit the unlock request; plugin disabled.\n");
    }
}

// MARK: Define the plugin configuration
PluginConfiguration ADDPR(config) =
{
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::Requirements::AllowNormal,
    bootArgDisable,
    1,
    bootArgBeta,
    1,
    bootArgDebug,
    1,
    KernelVersion::Sierra,
    KernelVersion::HighSierra,
    startUnlocker
};
