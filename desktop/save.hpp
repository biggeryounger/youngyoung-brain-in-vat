#pragma once

#include "brain.hpp"

#include <string>

namespace vat::desktop {

enum class SaveLoad { missing, ready, invalid };

class SaveLock {
public:
    explicit SaveLock(const std::string& path);
    ~SaveLock();
    SaveLock(const SaveLock&) = delete;
    SaveLock& operator=(const SaveLock&) = delete;
    bool acquired() const { return descriptor_ >= 0; }

private:
    int descriptor_ = -1;
};

std::string defaultSavePath();
std::string defaultDiagnosticsLogPath();
SaveLoad loadSnapshot(const std::string& path, Snapshot& snapshot);
bool writeSnapshot(const std::string& path, const Snapshot& snapshot);

} // namespace vat::desktop
