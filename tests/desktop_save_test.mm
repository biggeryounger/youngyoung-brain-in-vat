#import <Foundation/Foundation.h>

#include "save.hpp"

#include <cstdio>

using namespace vat;
using namespace vat::desktop;

int main() {
    @autoreleasepool {
        const auto directory = [NSTemporaryDirectory()
            stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
        const auto file = [directory stringByAppendingPathComponent:@"tank.json"];
        const std::string path = [file fileSystemRepresentation];
        const auto check = [file, &path] {
            const SaveLock first(path);
            const SaveLock duplicate(path);
            if (!first.acquired() || duplicate.acquired()) return false;
            Snapshot restored;
            if (loadSnapshot(path, restored) != SaveLoad::missing) return false;
            Brain brain;
            brain.quotaSnapshot(63, 89, 77);
            brain.care(Care::feed);
            const auto state = brain.save();
            if (!writeSnapshot(path, state) || loadSnapshot(path, restored) != SaveLoad::ready) {
                return false;
            }
            if (restored.mood != state.mood || restored.vitality != state.vitality ||
                restored.moodAvailable != state.moodAvailable ||
                restored.vitalityAvailable != state.vitalityAvailable ||
                restored.quotaUpdatedAt != state.quotaUpdatedAt ||
                restored.feedCount != state.feedCount) return false;
            if (![ @"{\"version\":" writeToFile:file atomically:YES
                encoding:NSUTF8StringEncoding error:nullptr]) return false;
            if (loadSnapshot(path, restored) != SaveLoad::invalid) return false;
            if (![ @"{\"version\":1}" writeToFile:file atomically:YES
                encoding:NSUTF8StringEncoding error:nullptr] ||
                loadSnapshot(path, restored) != SaveLoad::missing) return false;
            return writeSnapshot(path, state) && loadSnapshot(path, restored) == SaveLoad::ready;
        };
        const bool passed = check();
        [[NSFileManager defaultManager] removeItemAtPath:directory error:nullptr];
        if (!passed) std::fputs("Snapshot round-trip or rejection failed\n", stderr);
        return passed ? 0 : 1;
    }
}
