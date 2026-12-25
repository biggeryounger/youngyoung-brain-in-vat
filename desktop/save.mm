#import <Foundation/Foundation.h>

#include "save.hpp"

#include <charconv>
#include <cmath>
#include <limits>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace vat::desktop {
namespace {

bool scalar(id value, double& result) {
    if (![value isKindOfClass:[NSNumber class]] ||
        CFGetTypeID((CFTypeRef)value) == CFBooleanGetTypeID()) return false;
    result = [value doubleValue];
    return std::isfinite(result);
}

bool number(id value, unsigned& result) {
    double parsed = 0;
    if (!scalar(value, parsed) || parsed < 0 ||
        parsed > std::numeric_limits<unsigned>::max() || std::floor(parsed) != parsed) return false;
    result = static_cast<unsigned>(parsed);
    return true;
}

bool timeValue(id value, std::uint64_t& result) {
    if (![value isKindOfClass:[NSString class]]) return false;
    const char* utf8 = [value UTF8String];
    if (!utf8) return false;
    const std::string digits = utf8;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size();
}

bool decode(id raw, Snapshot& result) {
    if (![raw isKindOfClass:[NSDictionary class]]) return false;
    NSDictionary* object = raw;
    if (!number(object[@"version"], result.version) || result.version != 2 ||
        !number(object[@"mood"], result.mood) || !number(object[@"vitality"], result.vitality) ||
        !number(object[@"feedCount"], result.feedCount) ||
        !timeValue(object[@"quotaUpdatedAt"], result.quotaUpdatedAt)) return false;
    id moodAvailable = object[@"moodAvailable"];
    id vitalityAvailable = object[@"vitalityAvailable"];
    if (![moodAvailable isKindOfClass:[NSNumber class]] ||
        ![vitalityAvailable isKindOfClass:[NSNumber class]]) return false;
    result.moodAvailable = [moodAvailable boolValue];
    result.vitalityAvailable = [vitalityAvailable boolValue];
    return true;
}

NSDictionary* encode(const Snapshot& snapshot) {
    return @{
        @"version": @(snapshot.version),
        @"mood": @(snapshot.mood),
        @"vitality": @(snapshot.vitality),
        @"moodAvailable": @(snapshot.moodAvailable),
        @"vitalityAvailable": @(snapshot.vitalityAvailable),
        @"quotaUpdatedAt": @(std::to_string(snapshot.quotaUpdatedAt).c_str()),
        @"feedCount": @(snapshot.feedCount),
    };
}

NSURL* fileURL(const std::string& path) {
    if (path.empty()) return nil;
    NSString* name = [NSString stringWithUTF8String:path.c_str()];
    return name ? [NSURL fileURLWithPath:name] : nil;
}

} // namespace

SaveLock::SaveLock(const std::string& path) {
    const auto* save = fileURL(path);
    if (!save || ![[NSFileManager defaultManager] createDirectoryAtURL:[save URLByDeletingLastPathComponent]
          withIntermediateDirectories:YES attributes:nil error:nullptr]) return;

    const auto lock = path + ".lock";
    const int descriptor = open(lock.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (descriptor < 0) return;
    if (flock(descriptor, LOCK_EX | LOCK_NB) == 0) {
        descriptor_ = descriptor;
    } else {
        close(descriptor);
    }
}

SaveLock::~SaveLock() {
    if (descriptor_ >= 0) close(descriptor_);
}

std::string defaultSavePath() {
    auto* root = [[[NSFileManager defaultManager]
        URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask] firstObject];
    auto* directory = [root URLByAppendingPathComponent:@"Brain in Glass" isDirectory:YES];
    auto* file = [directory URLByAppendingPathComponent:@"tank.json"];
    const auto* path = [file fileSystemRepresentation];
    return path ? path : "";
}

std::string defaultDiagnosticsLogPath() {
    auto* root = [[[NSFileManager defaultManager]
        URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask] firstObject];
    auto* logs = [root URLByAppendingPathComponent:@"Logs" isDirectory:YES];
    auto* directory = [logs URLByAppendingPathComponent:@"Brain in Glass" isDirectory:YES];
    auto* file = [directory URLByAppendingPathComponent:@"diagnostics.log"];
    const auto* path = [file fileSystemRepresentation];
    return path ? path : "";
}

SaveLoad loadSnapshot(const std::string& path, Snapshot& snapshot) {
    auto* file = fileURL(path);
    if (!file) return SaveLoad::invalid;
    NSError* error = nil;
    auto* contents = [NSData dataWithContentsOfURL:file options:0 error:&error];
    if (!contents) {
        return [error.domain isEqualToString:NSCocoaErrorDomain] &&
            (error.code == NSFileReadNoSuchFileError || error.code == NSFileNoSuchFileError)
            ? SaveLoad::missing : SaveLoad::invalid;
    }

    Snapshot candidate;
    id object = [NSJSONSerialization JSONObjectWithData:contents options:0 error:nullptr];
    if ([object isKindOfClass:[NSDictionary class]]) {
        id version = object[@"version"];
        if ([version isKindOfClass:[NSNumber class]] && [version unsignedIntValue] < 2) {
            return SaveLoad::missing;
        }
    }
    Brain validator;
    if (!decode(object, candidate) || !validator.restore(candidate)) return SaveLoad::invalid;
    snapshot = candidate;
    return SaveLoad::ready;
}

bool writeSnapshot(const std::string& path, const Snapshot& snapshot) {
    auto* file = fileURL(path);
    if (!file) return false;
    auto* manager = [NSFileManager defaultManager];
    if (![manager createDirectoryAtURL:[file URLByDeletingLastPathComponent]
            withIntermediateDirectories:YES attributes:nil error:nullptr]) return false;
    auto* object = encode(snapshot);
    if (![NSJSONSerialization isValidJSONObject:object]) return false;
    auto* contents = [NSJSONSerialization dataWithJSONObject:object options:0 error:nullptr];
    return contents && [contents writeToURL:file options:NSDataWritingAtomic error:nullptr];
}

} // namespace vat::desktop
