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
    if (!number(object[@"version"], result.version) ||
        !number(object[@"mood"], result.mood) || !number(object[@"vitality"], result.vitality) ||
        !scalar(object[@"growth"], result.growth) || !timeValue(object[@"ageSeconds"], result.ageSeconds) ||
        !number(object[@"seenConcepts"], result.seenConcepts) ||
        !number(object[@"confusion"], result.confusion) ||
        !scalar(object[@"careMultiplier"], result.careMultiplier) ||
        !scalar(object[@"affirmationMultiplier"], result.affirmationMultiplier)) {
        return false;
    }
    if ([object[@"lastCare"] isEqual:@"feed"]) {
        result.lastCare = Care::feed;
    } else if ([object[@"lastCare"] isEqual:@"wake"]) {
        result.lastCare = Care::wake;
    } else if (![object[@"lastCare"] isEqual:[NSNull null]]) {
        return false;
    }

    if ((object[@"nightRecoverySeconds"] && !number(object[@"nightRecoverySeconds"], result.nightRecoverySeconds)) ||
        (object[@"dayActivitySeconds"] && !number(object[@"dayActivitySeconds"], result.dayActivitySeconds))) {
        return false;
    }

    id rawPath = object[@"lastAffirmedPath"];
    if (![rawPath isEqual:[NSNull null]]) {
        if (![rawPath isKindOfClass:[NSArray class]] || [rawPath count] != 2) return false;
        NSArray* path = rawPath;
        unsigned start = 0;
        unsigned end = 0;
        if (!number(path[0], start) || !number(path[1], end) ||
            start >= conceptCount || end >= conceptCount) return false;
        result.lastAffirmedPath = Path{static_cast<Concept>(start), static_cast<Concept>(end)};
    }

    id rawRows = object[@"weights"];
    if (![rawRows isKindOfClass:[NSArray class]] || [rawRows count] != conceptCount) return false;
    NSArray* rows = rawRows;
    for (unsigned start = 0; start < conceptCount; ++start) {
        if (![rows[start] isKindOfClass:[NSArray class]] || [rows[start] count] != conceptCount) return false;
        NSArray* row = rows[start];
        for (unsigned end = 0; end < conceptCount; ++end) {
            if (!number(row[end], result.weights[start][end])) return false;
        }
    }
    return true;
}

NSDictionary* encode(const Snapshot& snapshot) {
    NSMutableArray* rows = [NSMutableArray arrayWithCapacity:conceptCount];
    for (const auto& weights : snapshot.weights) {
        NSMutableArray* row = [NSMutableArray arrayWithCapacity:conceptCount];
        for (const auto weight : weights) [row addObject:@(weight)];
        [rows addObject:row];
    }
    id care = [NSNull null];
    if (snapshot.lastCare == Care::feed) care = @"feed";
    if (snapshot.lastCare == Care::wake) care = @"wake";
    id path = [NSNull null];
    if (snapshot.lastAffirmedPath) {
        path = @[@(static_cast<unsigned>(snapshot.lastAffirmedPath->start)),
                 @(static_cast<unsigned>(snapshot.lastAffirmedPath->end))];
    }
    return @{
        @"version": @(snapshot.version),
        @"mood": @(snapshot.mood),
        @"vitality": @(snapshot.vitality),
        @"growth": @(snapshot.growth),
        @"ageSeconds": @(std::to_string(snapshot.ageSeconds).c_str()),
        @"seenConcepts": @(snapshot.seenConcepts),
        @"confusion": @(snapshot.confusion),
        @"lastCare": care,
        @"careMultiplier": @(snapshot.careMultiplier),
        @"weights": rows,
        @"lastAffirmedPath": path,
        @"affirmationMultiplier": @(snapshot.affirmationMultiplier),
        @"nightRecoverySeconds": @(snapshot.nightRecoverySeconds),
        @"dayActivitySeconds": @(snapshot.dayActivitySeconds),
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
    Brain validator(0);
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
