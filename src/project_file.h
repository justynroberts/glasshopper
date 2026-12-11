// MIT License - Copyright (c) fintonlabs.com
#pragma once
#include <FS.h>

#include "pattern.h"

// The project file, the same in internal flash and on the TF card: "CYD5",
// then revision, device, raw size, packed size and CRC-32 of the packed data
// (all LE32), then the packed Project. Older unpacked files (v4) still load.
namespace project_file {

bool write(fs::File &f, const Project &p, uint32_t revision);
// False leaves `p` untouched. Old files report revision 0 and device 0.
bool read(fs::File &f, Project &p, uint32_t *revision = nullptr, uint32_t *device = nullptr);
uint32_t deviceId();

}  // namespace project_file
