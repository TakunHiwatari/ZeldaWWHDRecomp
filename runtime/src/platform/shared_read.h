// Reads a small file that another process replaces atomically while we read it (issue #282).
// Setup publishes code-mods-status.json, guest-sdk.json and the shader-preparation manifests with a
// write-to-temporary-then-rename; the game polls them. On Windows the handle allows FILE_SHARE_DELETE:
// setup's POSIX-semantics rename (FileRenameInfoEx, tools/installer/code_mods.py atomic_replace) can then
// replace the file while it is open here, and this read keeps the old contents. The handle is held only
// for the read itself.
#pragma once
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>

namespace host {
// false: missing, unreadable, or larger than `limit` bytes (also a file that grows past it while read)
inline bool read_shared(const std::filesystem::path& path, std::string& data, size_t limit) {
    data.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    data.resize(limit + 1);
    file.read(data.data(), std::streamsize(data.size()));
    data.resize(size_t(file.gcount()));
    if (file.bad() || data.size() > limit) { data.clear(); return false; }
    return true;
}
}
