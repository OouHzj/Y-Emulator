// core_registry.cpp —— R1306: 核 id 的唯一数据源
#include "core_registry.h"

const char* const kAllCoreIds[] = {
    "nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc",
    "n64", "dos", "ss", "cps1", "sms", "psx", "msx", "zx",
    "neogeo", "cps2", "ngp", "vb", "psp",
};
const int kAllCoreCount = (int)(sizeof(kAllCoreIds) / sizeof(kAllCoreIds[0]));

int CoreRegistryCount() { return kAllCoreCount; }

const char* CoreIdAt(int idx)
{
    if (idx < 0 || idx >= kAllCoreCount) return nullptr;
    return kAllCoreIds[idx];
}
