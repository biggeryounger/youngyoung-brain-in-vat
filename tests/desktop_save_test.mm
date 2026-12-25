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
            Brain brain(7, {1, 20});
            brain.advance(0, 14);
            brain.care(Care::feed);
            brain.care(Care::feed);
            brain.care(Care::wake);
            brain.advance(630, 14);
            brain.hear({"下雨了", 1});
            const auto reply = brain.hear({"水", 2});
            brain.playbackFinished(reply.id);
            brain.hear({"没错"});
            const auto state = brain.save();
            if (!writeSnapshot(path, state) || loadSnapshot(path, restored) != SaveLoad::ready) {
                return false;
            }
            if (restored.weights != state.weights || restored.growth != state.growth ||
                restored.ageSeconds != state.ageSeconds || restored.mood != state.mood ||
                restored.vitality != state.vitality || restored.lastCare != state.lastCare ||
                restored.careMultiplier != state.careMultiplier || !restored.lastAffirmedPath ||
                restored.lastAffirmedPath->end != state.lastAffirmedPath->end) return false;

            if (![@"{\"version\":" writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nullptr]) {
                return false;
            }
            if (loadSnapshot(path, restored) != SaveLoad::invalid || restored.weights != state.weights) return false;
            return writeSnapshot(path, state) && loadSnapshot(path, restored) == SaveLoad::ready;
        };

        const bool passed = check();
        [[NSFileManager defaultManager] removeItemAtPath:directory error:nullptr];
        if (!passed) std::fputs("Snapshot round-trip or rejection failed\n", stderr);
        return passed ? 0 : 1;
    }
}
