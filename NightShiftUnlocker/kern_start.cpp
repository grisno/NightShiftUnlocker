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
#include <stdint.h>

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

static bool safeAddU64(uint64_t left, uint64_t right, uint64_t& result)
{
    if (right > UINT64_MAX - left)
        return false;

    result = left + right;
    return true;
}

static bool fixedNameEquals(const char field[16], const char* expected)
{
    if (expected == NULL)
        return false;

    size_t index = 0;
    for (; index < 16 && expected[index] != '\0'; ++index)
    {
        if (field[index] != expected[index])
            return false;
    }

    if (expected[index] != '\0')
        return false;

    for (; index < 16; ++index)
    {
        if (field[index] != '\0')
            return false;
    }

    return true;
}

struct TextLocation
{
    off_t symbolFileOffset;
    off_t textFileOffset;
    uint64_t textFileSize;
};

/**
    Locate the x86_64 Mach-O slice. Thin Mach-O files use offset zero.
 */
static bool findX8664SliceOffset(const char* fromPath, off_t& sliceOffset)
{
    sliceOffset = 0;

    uint8_t* headerBytes = readBytes(fromPath, 0, sizeof(fat_header));
    if (headerBytes == NULL)
        return false;

    fat_header* header = reinterpret_cast<fat_header*>(headerBytes);
    uint32_t magic = header->magic;

    if (magic == MH_MAGIC_64)
    {
        delete [] headerBytes;
        return true;
    }

    // Lilu 1.2.0 UserPatcher::findSectionBounds() only follows the classic
    // universal-binary path when the host sees FAT_CIGAM. Although MachInfo
    // can parse FAT_MAGIC too, accepting it here would create a false
    // end-to-end compatibility claim: the later user patcher would not find
    // __TEXT,__text. Fail closed and mirror the actual Lilu 1.2.0 path.
    if (magic != FAT_CIGAM)
    {
        IOLog("NightShiftUnlocker::findX8664SliceOffset() Error: Unsupported Mach-O magic 0x%08X. Lilu 1.2.0 user patching supports MH_MAGIC_64 and classic FAT_CIGAM for this plugin.\n",
              magic);
        delete [] headerBytes;
        return false;
    }

    uint32_t numArchitectures = OSSwapInt32(header->nfat_arch);
    delete [] headerBytes;

    // A universal system binary is expected to contain only a few slices.
    // Refuse absurd values before performing allocation arithmetic.
    if (numArchitectures == 0 || numArchitectures > 64)
    {
        IOLog("NightShiftUnlocker::findX8664SliceOffset() Error: Invalid FAT architecture count %u.\n",
              numArchitectures);
        return false;
    }

    size_t tableSize = static_cast<size_t>(numArchitectures) * sizeof(fat_arch);
    uint8_t* tableBytes = readBytes(fromPath, sizeof(fat_header), tableSize);
    if (tableBytes == NULL)
        return false;

    fat_arch* architectures = reinterpret_cast<fat_arch*>(tableBytes);
    bool found = false;

    for (uint32_t index = 0; index < numArchitectures; ++index)
    {
        cpu_type_t cpu = static_cast<cpu_type_t>(
            OSSwapInt32(static_cast<uint32_t>(architectures[index].cputype)));

        if (cpu == CPU_TYPE_X86_64)
        {
            uint32_t rawOffset = OSSwapInt32(architectures[index].offset);

            sliceOffset = static_cast<off_t>(rawOffset);
            found = true;
            break;
        }
    }

    delete [] tableBytes;

    if (!found)
    {
        IOLog("NightShiftUnlocker::findX8664SliceOffset() Error: No x86_64 FAT slice was found.\n");
        return false;
    }

    return true;
}

// Lilu 1.2.0's x86_64 user patcher operates on 4 KiB pages. ASLR slides are
// page-aligned, so validating the unslid symbol address preserves its offset
// within the page used when the process is actually patched.
static const uint64_t LiluX8664PageSize = 4096;

static bool isPatchWindowSupportedByLilu(mach_vm_address_t vmAddress,
                                         uint64_t sectionAddress,
                                         uint64_t sectionSize,
                                         size_t requiredBytes)
{
    if (requiredBytes == 0 || vmAddress < sectionAddress)
        return false;

    uint64_t delta = static_cast<uint64_t>(vmAddress - sectionAddress);
    if (delta >= sectionSize)
        return false;

    uint64_t bytesRemaining = sectionSize - delta;
    uint64_t required = static_cast<uint64_t>(requiredBytes);

    // Lilu 1.2.0 searches while start < (sectionSize - patchSize), so a patch
    // beginning at the exact final legal byte position is never examined.
    // Requiring strictly more bytes than the pattern mirrors that behaviour.
    if (required >= bytesRemaining)
        return false;

    uint64_t lastAddress = 0;
    if (!safeAddU64(static_cast<uint64_t>(vmAddress), required - 1, lastAddress))
        return false;

    // Lilu applies a patch through a single mapped page. Reject signatures
    // that would straddle two pages even when the Mach-O section itself is valid.
    if ((static_cast<uint64_t>(vmAddress) / LiluX8664PageSize) !=
        (lastAddress / LiluX8664PageSize))
    {
        return false;
    }

    return true;
}

/**
    Resolve a symbol VM address specifically inside __TEXT,__text and translate
    it to an absolute file offset. The complete requested byte window must be
    file-backed by the same section.
 */
static bool resolveTextLocation(const char* fromPath,
                                mach_vm_address_t vmAddress,
                                size_t requiredBytes,
                                TextLocation& location)
{
    location.symbolFileOffset = 0;
    location.textFileOffset = 0;
    location.textFileSize = 0;

    if (fromPath == NULL || vmAddress == 0 || requiredBytes == 0)
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Invalid arguments.\n");
        return false;
    }

    off_t sliceOffset = 0;
    if (!findX8664SliceOffset(fromPath, sliceOffset))
        return false;

    uint8_t* headerBytes = readBytes(fromPath, sliceOffset, sizeof(mach_header_64));
    if (headerBytes == NULL)
        return false;

    mach_header_64* header = reinterpret_cast<mach_header_64*>(headerBytes);
    if (header->magic != MH_MAGIC_64 || header->cputype != CPU_TYPE_X86_64)
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: The selected slice is not x86_64 MH_MAGIC_64.\n");
        delete [] headerBytes;
        return false;
    }

    uint32_t numCommands = header->ncmds;
    uint32_t commandsSize32 = header->sizeofcmds;
    delete [] headerBytes;

    if (numCommands == 0 || commandsSize32 < sizeof(load_command))
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Invalid Mach-O load-command metadata.\n");
        return false;
    }

    // MachInfo 1.2.0 reads at most HeaderSize (two 64-bit pages) when it
    // resolves symbols. Mirror that same end-to-end ceiling here instead of
    // claiming support for a load-command table that MachInfo cannot consume.
    const size_t maxLoadCommandsSize = MachInfo::HeaderSize - sizeof(mach_header_64);
    size_t commandsSize = static_cast<size_t>(commandsSize32);
    if (commandsSize > maxLoadCommandsSize)
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Load-command table exceeds the Lilu 1.2.0 MachInfo header window.\n");
        return false;
    }

    uint64_t commandsOffset64 = 0;
    if (!safeAddU64(static_cast<uint64_t>(sliceOffset), sizeof(mach_header_64), commandsOffset64) ||
        commandsOffset64 > static_cast<uint64_t>(INT64_MAX))
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Load-command file offset overflow.\n");
        return false;
    }

    uint8_t* commands = readBytes(fromPath, static_cast<off_t>(commandsOffset64), commandsSize);
    if (commands == NULL)
        return false;

    uint8_t* commandPointer = commands;
    size_t remaining = commandsSize;
    bool success = false;
    bool malformed = false;

    for (uint32_t index = 0; index < numCommands; ++index)
    {
        if (remaining < sizeof(load_command))
        {
            malformed = true;
            break;
        }

        load_command* command = reinterpret_cast<load_command*>(commandPointer);
        size_t commandSize = static_cast<size_t>(command->cmdsize);

        if (commandSize < sizeof(load_command) || commandSize > remaining)
        {
            malformed = true;
            break;
        }

        if (command->cmd == LC_SEGMENT_64)
        {
            if (commandSize < sizeof(segment_command_64))
            {
                malformed = true;
                break;
            }

            segment_command_64* segment = reinterpret_cast<segment_command_64*>(command);

            if (fixedNameEquals(segment->segname, "__TEXT"))
            {
                size_t sectionBytesAvailable = commandSize - sizeof(segment_command_64);
                if (segment->nsects > sectionBytesAvailable / sizeof(section_64))
                {
                    malformed = true;
                    break;
                }

                section_64* sections = reinterpret_cast<section_64*>(commandPointer + sizeof(segment_command_64));

                for (uint32_t sectionIndex = 0; sectionIndex < segment->nsects; ++sectionIndex)
                {
                    section_64* section = &sections[sectionIndex];

                    if (!fixedNameEquals(section->sectname, "__text") ||
                        !fixedNameEquals(section->segname, "__TEXT"))
                    {
                        continue;
                    }

                    if ((section->flags & SECTION_TYPE) != S_REGULAR)
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: __TEXT,__text is not an S_REGULAR section.\n");
                        malformed = true;
                        break;
                    }

                    if (vmAddress < section->addr)
                        continue;

                    uint64_t delta = static_cast<uint64_t>(vmAddress - section->addr);
                    if (!isPatchWindowSupportedByLilu(vmAddress,
                                                      section->addr,
                                                      section->size,
                                                      requiredBytes))
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Symbol patch window is incompatible with Lilu 1.2.0 section/page search limits.\n");
                        malformed = true;
                        break;
                    }

                    uint64_t segmentFileEnd = 0;
                    uint64_t segmentVmEnd = 0;
                    uint64_t sectionFileEnd = 0;
                    uint64_t sectionVmEnd = 0;
                    if (!safeAddU64(segment->fileoff, segment->filesize, segmentFileEnd) ||
                        !safeAddU64(segment->vmaddr, segment->vmsize, segmentVmEnd) ||
                        !safeAddU64(static_cast<uint64_t>(section->offset), section->size, sectionFileEnd) ||
                        !safeAddU64(section->addr, section->size, sectionVmEnd))
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Segment/section range overflow.\n");
                        malformed = true;
                        break;
                    }

                    if (static_cast<uint64_t>(section->offset) < segment->fileoff ||
                        sectionFileEnd > segmentFileEnd ||
                        section->addr < segment->vmaddr ||
                        sectionVmEnd > segmentVmEnd)
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: __TEXT,__text is outside its segment bounds.\n");
                        malformed = true;
                        break;
                    }

                    // A regular file-backed section must describe the same bytes in
                    // VM space and file space. Lilu derives segOff from VM addresses
                    // while this plugin reads the signature from section.offset, so
                    // reject any image where those mappings disagree.
                    uint64_t sectionVmDelta = section->addr - segment->vmaddr;
                    uint64_t sectionFileDelta = static_cast<uint64_t>(section->offset) - segment->fileoff;
                    if (sectionVmDelta != sectionFileDelta)
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Incoherent VM/file mapping for __TEXT,__text.\n");
                        malformed = true;
                        break;
                    }

                    // Lilu 1.2.0 snapshots an entire PAGE_SIZE page starting at
                    // sectionptr + pageOff, not merely patch.size bytes. Validate the
                    // exact VM page containing the symbol and require all 4 KiB to be
                    // backed by the same __TEXT file segment before enabling a patch.
                    uint64_t symbolVm = static_cast<uint64_t>(vmAddress);
                    uint64_t pageVmStart = (symbolVm / LiluX8664PageSize) * LiluX8664PageSize;
                    uint64_t pageVmEnd = 0;
                    if (pageVmStart < segment->vmaddr ||
                        !safeAddU64(pageVmStart, LiluX8664PageSize, pageVmEnd) ||
                        pageVmEnd > segmentVmEnd)
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Lilu patch page is outside the __TEXT VM segment.\n");
                        malformed = true;
                        break;
                    }

                    uint64_t pageDeltaFromSegment = pageVmStart - segment->vmaddr;
                    uint64_t pageFileStart = 0;
                    uint64_t pageFileEnd = 0;
                    if (!safeAddU64(segment->fileoff, pageDeltaFromSegment, pageFileStart) ||
                        !safeAddU64(pageFileStart, LiluX8664PageSize, pageFileEnd) ||
                        pageFileEnd > segmentFileEnd)
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Lilu patch page is not fully file-backed by __TEXT.\n");
                        malformed = true;
                        break;
                    }

                    uint64_t absolutePageStart = 0;
                    if (!safeAddU64(static_cast<uint64_t>(sliceOffset), pageFileStart, absolutePageStart) ||
                        absolutePageStart > static_cast<uint64_t>(INT64_MAX) ||
                        LiluX8664PageSize - 1 > static_cast<uint64_t>(INT64_MAX) - absolutePageStart)
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Lilu patch page file offset overflow.\n");
                        malformed = true;
                        break;
                    }

                    uint64_t textOffset64 = 0;
                    uint64_t symbolOffset64 = 0;
                    if (!safeAddU64(static_cast<uint64_t>(sliceOffset),
                                    static_cast<uint64_t>(section->offset),
                                    textOffset64) ||
                        !safeAddU64(textOffset64, delta, symbolOffset64) ||
                        textOffset64 > static_cast<uint64_t>(INT64_MAX) ||
                        symbolOffset64 > static_cast<uint64_t>(INT64_MAX))
                    {
                        IOLog("NightShiftUnlocker::resolveTextLocation() Error: File offset overflow.\n");
                        malformed = true;
                        break;
                    }

                    location.textFileOffset = static_cast<off_t>(textOffset64);
                    location.textFileSize = section->size;
                    location.symbolFileOffset = static_cast<off_t>(symbolOffset64);
                    success = true;
                    break;
                }
            }
        }

        if (success || malformed)
            break;

        commandPointer += commandSize;
        remaining -= commandSize;
    }

    delete [] commands;

    if (malformed)
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Malformed Mach-O metadata.\n");
        return false;
    }

    if (!success)
    {
        IOLog("NightShiftUnlocker::resolveTextLocation() Error: Symbol 0x%llX is not inside file-backed __TEXT,__text.\n",
              static_cast<unsigned long long>(vmAddress));
    }

    return success;
}

static bool bytesEqual(const uint8_t* left, const uint8_t* right, size_t length)
{
    for (size_t index = 0; index < length; ++index)
    {
        if (left[index] != right[index])
            return false;
    }

    return true;
}

/**
    Count occurrences of a generated patch signature inside a bounded file
    range. The scanner keeps patternLength-1 bytes between chunks so matches
    spanning a chunk boundary are still detected. Scanning stops after the
    second match because the caller only needs to distinguish 0, 1 and >1.
 */
static bool countPatternOccurrences(const char* fromPath,
                                    off_t rangeOffset,
                                    uint64_t rangeLength,
                                    const uint8_t* pattern,
                                    size_t patternLength,
                                    size_t& occurrences)
{
    occurrences = 0;

    if (fromPath == NULL || rangeOffset < 0 || pattern == NULL || patternLength == 0)
        return false;

    // Lilu 1.2.0 searches with `start < sectionStart + sectionSize -
    // patchSize`. Therefore no position is examined when size <= patchSize,
    // and the final section byte can never participate in a searched match.
    // Scan sectionSize-1 bytes to reproduce exactly the same candidate starts.
    if (rangeLength <= patternLength)
        return true;

    uint64_t scanLength = rangeLength - 1;
    uint64_t rangeEnd = 0;
    if (!safeAddU64(static_cast<uint64_t>(rangeOffset), scanLength, rangeEnd) ||
        rangeEnd > static_cast<uint64_t>(INT64_MAX))
    {
        IOLog("NightShiftUnlocker::countPatternOccurrences() Error: Scan range overflow.\n");
        return false;
    }

    vnode_t node = NULL;
    vfs_context_t context = vfs_context_create(NULL);
    if (context == NULL)
        return false;

    if (vnode_lookup(fromPath, 0, &node, context) != 0)
    {
        vfs_context_rele(context);
        return false;
    }

    static const size_t ChunkSize = 4096;
    if (patternLength - 1 > SIZE_MAX - ChunkSize)
    {
        vnode_put(node);
        vfs_context_rele(context);
        return false;
    }

    size_t bufferSize = ChunkSize + patternLength - 1;
    uint8_t* buffer = new uint8_t[bufferSize];
    if (buffer == NULL)
    {
        vnode_put(node);
        vfs_context_rele(context);
        return false;
    }

    bool success = true;
    size_t overlap = 0;
    uint64_t processed = 0;

    while (processed < scanLength && occurrences < 2)
    {
        uint64_t bytesRemaining = scanLength - processed;
        size_t readSize = bytesRemaining < ChunkSize
            ? static_cast<size_t>(bytesRemaining)
            : ChunkSize;

        uint64_t readOffset64 = 0;
        if (!safeAddU64(static_cast<uint64_t>(rangeOffset), processed, readOffset64) ||
            readOffset64 > static_cast<uint64_t>(INT64_MAX))
        {
            success = false;
            break;
        }

        if (FileIO::readFileData(buffer + overlap,
                                 static_cast<off_t>(readOffset64),
                                 readSize,
                                 node,
                                 context) != 0)
        {
            success = false;
            break;
        }

        size_t combinedSize = overlap + readSize;
        if (combinedSize >= patternLength)
        {
            size_t lastStart = combinedSize - patternLength;
            for (size_t start = 0; start <= lastStart; ++start)
            {
                if (bytesEqual(buffer + start, pattern, patternLength))
                {
                    ++occurrences;
                    if (occurrences >= 2)
                        break;
                }
            }
        }

        if (occurrences >= 2)
            break;

        overlap = patternLength > 1 ? patternLength - 1 : 0;
        if (overlap > combinedSize)
            overlap = combinedSize;

        if (overlap != 0)
            lmemcpy(buffer, buffer + combinedSize - overlap, overlap);

        processed += readSize;
    }

    delete [] buffer;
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

    TextLocation location = {};
    if (!resolveTextLocation(CoreBrightnessBinaryAA, address, numBytesBufferAA, location))
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to resolve __TEXT,__text location; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    IOLog("NightShiftUnlocker::generatePatches() Symbol file offset: 0x%llX.\n",
          static_cast<unsigned long long>(location.symbolFileOffset));

    size_t length = numBytesBufferAA;
    uint8_t* buffer = readBytes(CoreBrightnessBinaryAA, location.symbolFileOffset, length);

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

    size_t occurrences = 0;
    if (!countPatternOccurrences(CoreBrightnessBinaryAA,
                                 location.textFileOffset,
                                 location.textFileSize,
                                 findBytesAA,
                                 numBytesBufferAA,
                                 occurrences))
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Failed to validate the generated signature; patch disabled.\n");
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    if (occurrences != 1)
    {
        IOLog("NightShiftUnlocker::generatePatches() Error: Signature occurs %zu times in __TEXT,__text; patch disabled.\n",
              occurrences);
        info->deinit();
        MachInfo::deleter(info);
        return;
    }

    // Enable the single binary modification only after a complete patch was
    // generated and its 32-byte signature was proven unique in __TEXT,__text.
    modAA.count = numModsAA;

    IOLog("NightShiftUnlocker::generatePatches() Binary patch generated, validated and enabled.\n");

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
