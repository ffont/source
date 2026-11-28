/*
  ==============================================================================

    SourceSystemStats.h

    Memory used by the process (for the CPU/memory meter of the native UI):
    the physical footprint on macOS/iOS (what Activity Monitor shows), the
    resident set size on Linux and the working set on Windows.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>

#if JUCE_MAC || JUCE_IOS
 #include <mach/mach.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX  // windows.h must not define min/max macros
 #endif
 #include <windows.h>
 #include <psapi.h>
#endif

namespace SourceSystemStats
{
    /** Bytes of memory used by this process, or -1 if unknown. */
    inline juce::int64 getProcessMemoryBytes()
    {
       #if JUCE_MAC || JUCE_IOS
        task_vm_info_data_t info {};
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        if (task_info (mach_task_self(), TASK_VM_INFO, (task_info_t) &info, &count) == KERN_SUCCESS)
            return (juce::int64) info.phys_footprint;
        return -1;
       #elif JUCE_LINUX || JUCE_BSD
        // /proc/self/statm: total and resident pages
        const auto fields = juce::StringArray::fromTokens (juce::File ("/proc/self/statm").loadFileAsString(), " ", {});
        if (fields.size() < 2)
            return -1;
        return fields[1].getLargeIntValue() * (juce::int64) juce::jmax (1, (int) sysconf (_SC_PAGESIZE));
       #elif JUCE_WINDOWS
        PROCESS_MEMORY_COUNTERS counters {};
        if (K32GetProcessMemoryInfo (GetCurrentProcess(), &counters, sizeof (counters)))
            return (juce::int64) counters.WorkingSetSize;
        return -1;
       #else
        return -1;
       #endif
    }
}
