#import "IslandAnalysis.h"
#import <AudioToolbox/AudioToolbox.h>
#include <cmath>
#include <cstring>
#include <sys/stat.h>
#include <sys/mount.h>

namespace {
using Byte = unsigned char;

unsigned Read16(const Byte* p) {
    return (unsigned(p[0]) << 8) | p[1];
}

unsigned Read32(const Byte* p) {
    return (Read16(p) << 16) | Read16(p + 2);
}

bool LocalFile(NSString* path, off_t maxSize = 0) {
    if (![path isAbsolutePath] || [path hasPrefix:@"//"])
        return false;
    const char* file = [path fileSystemRepresentation];
    struct stat s{};
    struct statfs volume{};
    return file && lstat(file, &s) == 0 && S_ISREG(s.st_mode) && s.st_size > 0 &&
           (!maxSize || s.st_size <= maxSize) && !(s.st_flags & SF_DATALESS) && statfs(file, &volume) == 0 &&
           (volume.f_flags & MNT_LOCAL);
}

// Exported rekordbox PPTH entries can be relative to the device. A folder
// copied into the Music folder is not evidence that this Mac is the original device.
NSString* MountedExport(NSString* root) {
    NSArray<NSString*>* parts = root.pathComponents;
    if (parts.count != 5 || ![parts[1] isEqual:@"Volumes"] || ![parts[3].uppercaseString isEqual:@"PIONEER"] ||
        ![parts[4].uppercaseString isEqual:@"USBANLZ"])
        return nil;
    struct statfs fs{};
    const char* directory = root.fileSystemRepresentation;
    if (!directory || statfs(directory, &fs) || !(fs.f_flags & MNT_LOCAL))
        return nil;
    NSString* mount = [NSString stringWithUTF8String:fs.f_mntonname];
    NSString* expected = root.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent;
    if (![mount.precomposedStringWithCanonicalMapping isEqual:expected.precomposedStringWithCanonicalMapping] ||
        ![root.stringByResolvingSymlinksInPath.precomposedStringWithCanonicalMapping
            isEqual:root.precomposedStringWithCanonicalMapping])
        return nil;
    return expected;
}

// Resolve each exact component on the same filesystem. Never follow an alias
// or nested mount into another library, even if the target's duration agrees.
NSString* ExportAudio(NSString* mount, NSString* reference) {
    if (!mount.length || !reference.length || [reference hasPrefix:@"//"])
        return nil;
    NSString* relative = [reference hasPrefix:@"/"] ? [reference substringFromIndex:1] : reference;
    NSArray<NSString*>* parts = [relative componentsSeparatedByString:@"/"];
    if (parts.count < 2 || ![parts.firstObject.lowercaseString isEqual:@"contents"])
        return nil;
    struct stat base{};
    const char* origin = mount.fileSystemRepresentation;
    if (!origin || lstat(origin, &base) || !S_ISDIR(base.st_mode))
        return nil;
    NSString* candidate = mount;
    for (NSString* part in parts) {
        if (!part.length || [part isEqual:@"."] || [part isEqual:@".."])
            return nil;
        candidate = [candidate stringByAppendingPathComponent:part];
        const char* name = candidate.fileSystemRepresentation;
        struct stat item{};
        if (!name || lstat(name, &item) || item.st_dev != base.st_dev || S_ISLNK(item.st_mode) ||
            (item.st_flags & SF_DATALESS))
            return nil;
    }
    return LocalFile(candidate) ? candidate : nil;
}

struct Info {
    NSString* path = nil;
    double bpm = 0, seconds = 0;
};

// A PMAI container and every section start with magic, header size, total size.
// Work with remaining lengths so even a bogus 32-bit length cannot wrap an offset.
bool ReadDat(NSString* path, Info& info, NSMutableArray* grid) {
    constexpr NSUInteger Limit = 8 * 1024 * 1024;
    if (![[path.pathExtension lowercaseString] isEqualToString:@"dat"] || !LocalFile(path, Limit))
        return false;
    NSData* data = [NSData dataWithContentsOfFile:path];
    const auto* p = static_cast<const Byte*>(data.bytes);
    const NSUInteger n = data.length;
    if (n < 12 || n > Limit || std::memcmp(p, "PMAI", 4) || Read32(p + 8) != n)
        return false;
    NSUInteger at = Read32(p + 4);
    if (at < 12 || at > n)
        return false;
    bool haveGrid = false;
    while (at < n) {
        if (n - at < 12)
            return false;
        const Byte* t = p + at;
        const unsigned header = Read32(t + 4), total = Read32(t + 8);
        if (header < 12 || header > total || total > n - at)
            return false;
        if (!std::memcmp(t, "PPTH", 4)) {
            if (header < 16 || info.path)
                return false;
            unsigned bytes = Read32(t + 12);
            if ((bytes & 1) || bytes > total - header || bytes > 65536)
                return false;
            const Byte* name = t + header;
            if (bytes >= 2 && !Read16(name + bytes - 2))
                bytes -= 2;
            for (unsigned i = 0; i < bytes; i += 2)
                if (!Read16(name + i))
                    return false;
            info.path = [[[NSString alloc] initWithBytes:name length:bytes
                                                encoding:NSUTF16BigEndianStringEncoding] autorelease];
            if (!info.path)
                return false;
        } else if (!std::memcmp(t, "PQTZ", 4)) {
            if (header < 24 || haveGrid)
                return false;
            const unsigned count = Read32(t + 20);
            if (count < 2 || count > 200000 || count > (total - header) / 8)
                return false;
            unsigned first = 0, last = 0;
            for (unsigned i = 0; i < count; ++i) {
                const Byte* b = t + header + i * 8;
                const unsigned beat = Read16(b), ms = Read32(b + 4);
                if (beat < 1 || beat > 4 || (i && ms <= last))
                    return false;
                if (!i)
                    first = ms;
                last = ms;
                if (grid)
                    [grid addObject:@[ @(beat), @(ms * .001) ]];
            }
            const double measured = 60000. * (count - 1) / (last - first);
            const double tempo = Read16(t + header + 2) * .01;
            info.bpm = tempo > 0 && std::abs(tempo - measured) < .05 ? tempo : measured;
            if (info.bpm < 10 || info.bpm > 600)
                return false;
            info.seconds = last * .001 + 60. / info.bpm;
            haveGrid = true;
        }
        at += total;
    }
    return haveGrid;
}

NSString* Key(NSString* path) {
    return [[path precomposedStringWithCanonicalMapping] lowercaseString];
}

bool HasAudioExtension(NSString* path) {
    static NSSet* formats = [[NSSet alloc] initWithObjects:@"wav", @"wave", @"aif", @"aiff", @"mp3", @"flac",
                                                           @"m4a", @"aac", @"alac", @"aifc", @"caf", @"mp4", nil];
    return [formats containsObject:path.pathExtension.lowercaseString];
}

NSDictionary* Track(NSString* path, NSDictionary* row, BOOL tags, bool relocated) {
    if (!LocalFile(path))
        return nil;
    NSString* title = path.lastPathComponent.stringByDeletingPathExtension;
    NSString* artist = @"";
    double seconds = [row[@"seconds"] doubleValue];
    if (tags) {
        AudioFileID file = nullptr;
        if (AudioFileOpenURL((CFURLRef)[NSURL fileURLWithPath:path], kAudioFileReadPermission, 0, &file))
            return nil;
        AudioStreamBasicDescription format{};
        UInt32 fmtSize = sizeof(format);
        if (AudioFileGetProperty(file, kAudioFilePropertyDataFormat, &fmtSize, &format) ||
            !(format.mSampleRate >= 8000 && format.mSampleRate <= 384000) || !format.mChannelsPerFrame ||
            format.mChannelsPerFrame > 8) {
            AudioFileClose(file);
            return nil;
        }
        Float64 duration = 0;
        UInt32 size = sizeof(duration);
        if (!AudioFileGetProperty(file, kAudioFilePropertyEstimatedDuration, &size, &duration) &&
            std::isfinite(duration) && duration > 1 && duration <= 1800) {
            if (relocated && std::abs(duration - seconds) > std::fmax(2.0, seconds * .015)) {
                AudioFileClose(file);
                return nil;
            }
            seconds = duration;
        } else {
            AudioFileClose(file);
            return nil;
        }
        CFDictionaryRef dict = nullptr;
        size = sizeof(dict);
        if (!AudioFileGetProperty(file, kAudioFilePropertyInfoDictionary, &size, &dict) && dict) {
            NSDictionary* values = (NSDictionary*)[(id)dict autorelease];
            id s = values[@kAFInfoDictionary_Title];
            id a = values[@kAFInfoDictionary_Artist];
            if ([s isKindOfClass:[NSString class]] && [s length])
                title = s;
            if ([a isKindOfClass:[NSString class]] && [a length])
                artist = a;
        }
        AudioFileClose(file);
    }
    return @{
        @"file" : path,
        @"dat" : row[@"dat"],
        @"bpm" : row[@"bpm"],
        @"seconds" : @(seconds),
        @"title" : title,
        @"artist" : artist,
        @"origin" : row[@"origin"]
    };
}

void IndexFiles(NSString* root, NSDictionary* needed, NSMutableDictionary* matches, bool recursive) {
    if (!root.length || ![root isAbsolutePath] || [root isEqualToString:@"/"] || [root hasPrefix:@"//"])
        return;
    NSDirectoryEnumerationOptions opts =
        NSDirectoryEnumerationSkipsHiddenFiles | NSDirectoryEnumerationSkipsPackageDescendants;
    if (!recursive)
        opts |= NSDirectoryEnumerationSkipsSubdirectoryDescendants;
    NSDirectoryEnumerator* entries = [[NSFileManager defaultManager] enumeratorAtURL:[NSURL fileURLWithPath:root
                                                                                                isDirectory:YES]
                                                          includingPropertiesForKeys:@[]
                                                                             options:opts
                                                                        errorHandler:nil];
    for (NSURL* url in entries)
        @autoreleasepool {
            NSString* name = Key(url.lastPathComponent);
            if (!needed[name] || !LocalFile(url.path))
                continue;
            if (!matches[name])
                matches[name] = [NSMutableOrderedSet orderedSet];
            [matches[name] addObject:url.path];
        }
}
} // namespace

NSArray* IslandGrid(NSString* datPath) {
    Info info;
    NSMutableArray* beats = [NSMutableArray array];
    return ReadDat(datPath, info, beats) ? beats : @[];
}

NSArray<NSDictionary*>* IslandScanAnalysis(NSString* analysisRoot, NSString* musicRoot, BOOL readMetadata) {
    analysisRoot = analysisRoot.stringByExpandingTildeInPath.stringByStandardizingPath;
    musicRoot = musicRoot.stringByExpandingTildeInPath.stringByStandardizingPath;
    if (!analysisRoot.length || !analysisRoot.isAbsolutePath || [analysisRoot isEqualToString:@"/"])
        return @[];
    NSString* mount = MountedExport(analysisRoot);
    const bool external = [analysisRoot.lowercaseString hasPrefix:@"/volumes/"];
    NSString* homePrefix = [musicRoot.stringByDeletingLastPathComponent stringByAppendingString:@"/"];
    NSMutableDictionary* resolved = [NSMutableDictionary dictionary];
    NSMutableDictionary* pending = [NSMutableDictionary dictionary];
    NSMutableSet* directories = [NSMutableSet set];
    NSDirectoryEnumerator* entries =
        [[NSFileManager defaultManager] enumeratorAtURL:[NSURL fileURLWithPath:analysisRoot isDirectory:YES]
                             includingPropertiesForKeys:@[]
                                                options:NSDirectoryEnumerationSkipsHiddenFiles |
                                                        NSDirectoryEnumerationSkipsPackageDescendants
                                           errorHandler:nil];
    for (NSURL* url in entries)
        @autoreleasepool {
            if (![url.lastPathComponent.uppercaseString isEqualToString:@"ANLZ0000.DAT"])
                continue;
            Info info;
            if (!ReadDat(url.path, info, nil) || !info.path.length)
                continue;
            NSString* path = [info.path stringByReplacingOccurrencesOfString:@"\\" withString:@"/"];
            if (!HasAudioExtension(path) || [path hasPrefix:@"//"] || [path.pathComponents containsObject:@".."] ||
                [path containsString:@"://"] ||
                [path rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location != NSNotFound)
                continue;
            NSDictionary* row =
                @{@"bpm" : @(info.bpm),
                  @"seconds" : @(info.seconds),
                  @"dat" : url.path,
                  @"origin" : path};
            NSString* lower = path.lowercaseString;
            const bool contents = [lower hasPrefix:@"/contents/"] || [lower hasPrefix:@"contents/"];
            if (contents) {
                path = ExportAudio(mount, path);
                if (!path)
                    continue;
            } else if (!path.isAbsolutePath)
                continue;
            path = path.stringByStandardizingPath;
            const bool volumePath = [path.lowercaseString hasPrefix:@"/volumes/"];
            if (external && !contents) {
                // Absolute references in a USB export must also point at this
                // device, never at a similarly named drive or the host library.
                NSString* prefix = [mount stringByAppendingString:@"/"];
                if (!prefix || ![path hasPrefix:prefix])
                    continue;
                path = ExportAudio(mount, [path substringFromIndex:prefix.length]);
                if (!path)
                    continue;
            }
            const bool allowed = [path hasPrefix:homePrefix] || volumePath || [path hasPrefix:@"/Users/Shared/"];
            if (allowed && LocalFile(path)) {
                NSString* key = Key(path);
                if (!resolved[key]) {
                    NSDictionary* item = Track(path, row, readMetadata, false);
                    if (item) {
                        resolved[key] = item;
                        if (!volumePath)
                            [directories addObject:path.stringByDeletingLastPathComponent];
                    }
                }
            } else if (!volumePath && !external && !contents &&
                       (allowed || [IslandRelocationKey(path) hasPrefix:IslandRelocationKey(homePrefix)])) {
                NSString* name = Key(path.lastPathComponent);
                if (!pending[name])
                    pending[name] = [NSMutableArray array];
                [pending[name] addObject:row];
            }
        }
    if (pending.count) {
        NSMutableDictionary* matches = [NSMutableDictionary dictionary];
        IndexFiles(musicRoot, pending, matches, true);
        NSString* prefix = musicRoot.length ? [musicRoot stringByAppendingString:@"/"] : nil;
        for (NSString* dir in directories)
            @autoreleasepool {
                if (prefix && ([dir hasPrefix:prefix] || [dir isEqualToString:musicRoot]))
                    continue;
                IndexFiles(dir, pending, matches, false);
            }
        for (NSString* name in pending)
            for (NSDictionary* row in pending[name])
                @autoreleasepool {
                    // Never guess between two different tracks with the same filename.
                    NSOrderedSet* candidates = matches[name];
                    // Bound the work for a pathological collection of repeated names.
                    if (candidates.count && [pending[name] count] > 1024 / candidates.count)
                        continue;
                    if (!readMetadata && candidates.count != 1)
                        continue;
                    NSDictionary* found = nil;
                    for (NSString* path in candidates) {
                        NSDictionary* item = Track(path, row, readMetadata, true);
                        if (!item)
                            continue;
                        if (found) {
                            found = nil;
                            break;
                        }
                        found = item;
                    }
                    if (found && !resolved[Key(found[@"file"])])
                        resolved[Key(found[@"file"])] = found;
                }
    }
    return [[resolved allValues] sortedArrayUsingDescriptors:@[ [NSSortDescriptor sortDescriptorWithKey:@"file"
                                                                                              ascending:YES] ]];
}
