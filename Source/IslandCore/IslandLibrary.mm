#include "IslandLibrary.h"
#include "IslandXML.h"
#include "IslandAnalysis.h"
#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <string_view>
#include <sys/stat.h>
#include <sys/mount.h>
#include <unistd.h>
#include <vector>

// Examine XML structure without constructing the collection or opening audio.
// Large files are probed only through the start of their COLLECTION.
@interface IslandExportProbe : NSObject <NSXMLParserDelegate> {
@public
    NSUInteger depth;
    BOOL found, partial;
}
@end
@implementation IslandExportProbe

- (void)parser:(NSXMLParser*)parser
    didStartElement:(NSString*)tag
       namespaceURI:(NSString*)uri
      qualifiedName:(NSString*)name
         attributes:(NSDictionary<NSString*, NSString*>*)attributes {
    ++depth;
    if ((depth == 1 && ![tag isEqual:@"DJ_PLAYLISTS"]) || depth > 128) {
        [parser abortParsing];
    } else if (depth == 2 && [tag isEqual:@"COLLECTION"]) {
        found = YES;
        if (partial)
            [parser abortParsing];
    }
}

- (void)parser:(NSXMLParser*)parser
    didEndElement:(NSString*)tag
     namespaceURI:(NSString*)uri
    qualifiedName:(NSString*)name {
    if (depth)
        --depth;
}

@end

namespace {
NSString* String(const std::string& bytes) {
    return [NSString stringWithUTF8String:bytes.c_str()];
}

NSString* Canonical(NSString* file) {
    return file.stringByStandardizingPath.precomposedStringWithCanonicalMapping;
}

NSString* Searchable(NSString* text) {
    return [[text stringByFoldingWithOptions:NSDiacriticInsensitiveSearch | NSWidthInsensitiveSearch
                                      locale:nil] lowercaseString];
}

NSString* KeyFor(NSString* file) {
    // Stable, path-scoped numeric IDs. Kept apart from the reserved opening track.
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char* p = (const unsigned char*)file.UTF8String; *p; ++p)
        h = (h ^ *p) * 1099511628211ULL;
    return [NSString stringWithFormat:@"7%018llu", (unsigned long long)(h % 1000000000000000000ULL)];
}
enum class AudioAccess {
    Ready,
    Skipped,
    Denied
};

AudioAccess OpenFailure() {
    return errno == EPERM || errno == EACCES ? AudioAccess::Denied : AudioAccess::Skipped;
}

bool AudioFormat(NSString* file) {
    static NSSet* formats = [[NSSet alloc] initWithObjects:@"mp3", @"m4a", @"aac", @"aiff", @"aif", @"aifc", @"wav",
                                                           @"wave", @"flac", @"alac", @"caf", @"mp4", nil];
    return [formats containsObject:file.pathExtension.lowercaseString];
}

bool AllowedPath(NSString* file, NSString* home) {
    return file.isAbsolutePath && ([file hasPrefix:[home stringByAppendingString:@"/"]] ||
                                   [file hasPrefix:@"/Volumes/"] || [file hasPrefix:@"/Users/Shared/"]);
}

// Session-only identity. A drive can be exchanged while a song is still
// visible in the menu. A replacement at that path needs a fresh scan.
NSData* Signature(const struct stat& s) {
    const uint64_t fields[] = {uint64_t(s.st_dev), uint64_t(s.st_ino), uint64_t(s.st_size),
                               uint64_t(s.st_mtimespec.tv_sec), uint64_t(s.st_mtimespec.tv_nsec)};
    return [NSData dataWithBytes:fields length:sizeof(fields)];
}

AudioAccess CheckAudio(NSString* file, NSString* home, NSData** signature) {
    if (!AllowedPath(file, home) || !AudioFormat(file))
        return AudioAccess::Skipped;
    struct stat st{};
    struct statfs volume{};
    const char* path = file.fileSystemRepresentation;
    if (!path)
        return AudioAccess::Skipped;
    if (lstat(path, &st))
        return OpenFailure();
    if (!S_ISREG(st.st_mode) || st.st_size <= 0 || (st.st_flags & SF_DATALESS))
        return AudioAccess::Skipped;
    if (statfs(path, &volume))
        return OpenFailure();
    if (!(volume.f_flags & MNT_LOCAL) || !AllowedPath(Canonical(file.stringByResolvingSymlinksInPath), home))
        return AudioAccess::Skipped;

    // access(R_OK) checks Unix permissions but can succeed before macOS has
    // asked about Downloads, Desktop, Documents or a removable volume. Ask by
    // actually opening each indexed file, serially, without reading its audio.
    // macOS groups decisions by protected location. Never request a parent
    // directory or assume a grant for one file covers all its neighbours.
    int fd;
    do {
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0)
        return OpenFailure();
    struct stat opened{};
    const bool same = fstat(fd, &opened) == 0 && opened.st_dev == st.st_dev && opened.st_ino == st.st_ino;
    close(fd);
    if (same && signature)
        *signature = Signature(opened);
    return same ? AudioAccess::Ready : AudioAccess::Skipped;
}

// The on-disk index remembers what to reconnect at launch. Only a successful
// scan in this process can authorize a track lookup. Keep this immutable view
// alive for in-flight decodes if the user connects a different collection.
std::mutex sessionMutex;
NSDictionary* session = nil;

void UpdateSession(NSString* directory, NSDictionary* publish, NSString* home = nil, NSDictionary* stamps = nil) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    if (!publish && ![directory isEqualToString:session[@"directory"]])
        return;
    [session autorelease];
    session = publish ? [@{
        @"directory" : directory,
        @"songs" : publish[@"songs"],
        @"lookup" : publish[@"lookup"],
        @"source" : publish[@"source"],
        @"home" : home,
        @"stamps" : stamps
    } retain]
                      : nil;
}

NSDictionary* SessionCatalog(NSString* directory) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    return [directory isEqualToString:session[@"directory"]] ? [[session retain] autorelease] : nil;
}

NSDictionary* ReadJSON(NSString* path) {
    NSData* data = [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nil];
    id object = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    return [object isKindOfClass:[NSDictionary class]] ? object : nil;
}

// Copy just the connection settings. Release the previous on-disk catalog
// before walking the library, even if it contains hundreds of thousands of rows.
NSDictionary* Connection(NSString* path) {
    NSMutableDictionary* settings = [NSMutableDictionary dictionary];
    @autoreleasepool {
        NSDictionary* prior = ReadJSON(path);
        for (NSString* key in @[ @"source", @"analysis", @"analysisOnly", @"xml", @"xmlOnly", @"local" ]) {
            id value = prior[key];
            settings[key] = [value isKindOfClass:NSString.class] ? value : @"";
        }
    }
    return settings;
}

// Source detection probes known metadata locations only. Never open a song,
// enumerate a protected directory, launch a DJ app or traverse attached drives.
bool Present(NSString* path, bool directory = false) {
    struct stat st{};
    const char* raw = path.fileSystemRepresentation;
    return raw && !lstat(raw, &st) && (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}

bool LocalItem(NSString* file, bool directory, off_t maximum = 0) {
    struct stat st{};
    struct statfs volume{};
    const char* path = file.fileSystemRepresentation;
    if (!file.isAbsolutePath || [file hasPrefix:@"//"] || !path || lstat(path, &st) ||
        (st.st_flags & SF_DATALESS) || statfs(path, &volume) || !(volume.f_flags & MNT_LOCAL))
        return false;
    if (directory)
        return S_ISDIR(st.st_mode);
    return S_ISREG(st.st_mode) && st.st_size > 0 && (!maximum || st.st_size <= maximum);
}

NSArray* RekordboxRoots(NSString* home) {
    NSMutableArray* roots = [NSMutableArray array];
    for (NSString* folder in @[
             @"Library/Pioneer/rekordbox", @"Library/Application Support/Pioneer/rekordbox",
             @"Library/Application Support/Pioneer/rekordbox6", @"Library/Application Support/AlphaTheta/rekordbox",
             @"Music/rekordbox"
         ])
        [roots addObject:[home stringByAppendingPathComponent:folder]];
    return roots;
}

NSString* DefaultXML(NSString* home) {
    NSString* path = [home stringByAppendingPathComponent:@"Music/rekordbox.xml"];
    if (Present(path))
        return path;
    for (NSString* root in RekordboxRoots(home)) {
        path = [root stringByAppendingPathComponent:@"rekordbox.xml"];
        if (Present(path))
            return path;
    }
    return @"";
}

struct XMLCandidate {
    timespec modified;
    std::string path;
};

// This is separate from Detect: listing protected folders can prompt for
// permission. Only inspect direct children and exact, known library paths.
void CollectXML(NSString* home, NSString* folder, bool exact, std::vector<XMLCandidate>& candidates) {
    NSString* dir = home;
    for (NSString* part in [[folder substringFromIndex:home.length + 1] pathComponents]) {
        dir = [dir stringByAppendingPathComponent:part];
        if (!LocalItem(dir, true))
            return;
    }
    const int fd = open(dir.fileSystemRepresentation, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW_ANY);
    if (fd < 0)
        return;
    DIR* entries = fdopendir(fd);
    if (!entries) {
        close(fd);
        return;
    }
    const auto inspect = [&](const char* name) {
        struct stat s{};
        if (fstatat(fd, name, &s, AT_SYMLINK_NOFOLLOW) || !S_ISREG(s.st_mode) || s.st_size <= 0 ||
            s.st_size > 256u * 1024 * 1024 || (s.st_flags & SF_DATALESS))
            return;
        NSString* file = [NSString stringWithUTF8String:name];
        if (!file)
            return;
        NSString* path = [dir stringByAppendingPathComponent:file.precomposedStringWithCanonicalMapping];
        candidates.push_back({s.st_mtimespec, path.UTF8String});
    };
    inspect("rekordbox.xml");
    if (!exact)
        for (unsigned i = 0; i < 12000; ++i) {
            const dirent* entry = readdir(entries);
            if (!entry)
                break;
            const char* name = entry->d_name;
            if (*name == '.' || entry->d_namlen <= 4 || strcasecmp(name + entry->d_namlen - 4, ".xml") ||
                !strcmp(name, "rekordbox.xml"))
                continue;
            @autoreleasepool {
                inspect(name);
            }
        }
    closedir(entries);
}

bool LooksLikeExport(const std::string& path) {
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW_ANY);
    if (fd < 0)
        return false;
    struct stat s{};
    struct statfs volume{};
    char head[32768], tail[4096];
    const bool local = !fstat(fd, &s) && S_ISREG(s.st_mode) && !(s.st_flags & SF_DATALESS) && s.st_size > 0 &&
                       s.st_size <= 256u * 1024 * 1024 && !fstatfs(fd, &volume) && (volume.f_flags & MNT_LOCAL);
    const ssize_t n = local ? read(fd, head, sizeof(head)) : -1;
    const bool partial = s.st_size > off_t(sizeof(head));
    const ssize_t end = local && partial ? pread(fd, tail, sizeof(tail), s.st_size - sizeof(tail)) : 0;
    close(fd);
    if (n <= 0 || (!partial && n != s.st_size))
        return false;
    if (partial && (end <= 0 || std::string_view(tail, end).find("</DJ_PLAYLISTS>") == std::string_view::npos))
        return false;
    const std::string_view prefix(head, n);
    if (prefix.find("<DJ_PLAYLISTS") == prefix.npos || prefix.find('\0') != prefix.npos ||
        prefix.find("<!DOCTYPE") != prefix.npos || prefix.find("<!ENTITY") != prefix.npos)
        return false;
    NSXMLParser* parser = [[[NSXMLParser alloc] initWithData:[NSData dataWithBytes:head length:n]] autorelease];
    IslandExportProbe* probe = [[[IslandExportProbe alloc] init] autorelease];
    probe->partial = partial;
    parser.shouldResolveExternalEntities = NO;
    parser.externalEntityResolvingPolicy = NSXMLParserResolveExternalEntitiesNever;
    parser.delegate = probe;
    const bool parsed = [parser parse] && !parser.parserError;
    parser.delegate = nil;
    return probe->found && (partial || parsed);
}

NSArray* AnalysisPaths(NSString* home) {
    NSMutableArray* paths = [NSMutableArray array];
    for (NSString* root in RekordboxRoots(home)) {
        [paths addObject:[root stringByAppendingPathComponent:@"share/PIONEER/USBANLZ"]];
    }
    return paths;
}

NSString* DefaultAnalysis(NSString* home) {
    for (NSString* path in AnalysisPaths(home))
        if (Present(path, true))
            return path;
    return @"";
}

// Accept the selected drive, its PIONEER folder or the analysis folder
// itself. Check only fixed descendants, never enumerate unrelated folders.
NSString* SelectedAnalysis(NSString* folder) {
    if ([folder.lastPathComponent caseInsensitiveCompare:@"USBANLZ"] == NSOrderedSame)
        return folder;
    for (NSString* relative in @[ @"PIONEER/USBANLZ", @"USBANLZ", @"share/PIONEER/USBANLZ" ]) {
        NSString* path = folder;
        for (NSString* part in relative.pathComponents) {
            path = [path stringByAppendingPathComponent:part];
            if (!LocalItem(path, true)) {
                path = nil;
                break;
            }
        }
        if (path)
            return path;
    }
    return @"";
}

// Probe audio headers only after the normal file-access check. Full PCM,
// waveform and tempo work are deferred until a deck loads this song.
NSDictionary* ReadTags(NSString* path) {
    AudioFileID reader = nullptr;
    if (AudioFileOpenURL((__bridge CFURLRef)[NSURL fileURLWithPath:path isDirectory:NO], kAudioFileReadPermission,
                         0, &reader))
        return nil;
    Float64 seconds = 0;
    AudioStreamBasicDescription format{};
    UInt32 n = sizeof(seconds), f = sizeof(format);
    if (AudioFileGetProperty(reader, kAudioFilePropertyEstimatedDuration, &n, &seconds) ||
        !(seconds > 1 && seconds <= 1800) ||
        AudioFileGetProperty(reader, kAudioFilePropertyDataFormat, &f, &format) ||
        !(format.mSampleRate >= 8000 && format.mSampleRate <= 384000) || !format.mChannelsPerFrame ||
        format.mChannelsPerFrame > 8) {
        AudioFileClose(reader);
        return nil;
    }
    NSDictionary* tags = nil;
    CFDictionaryRef info = nullptr;
    n = sizeof(info);
    if (!AudioFileGetProperty(reader, kAudioFilePropertyInfoDictionary, &n, &info) && info)
        tags = [(NSDictionary*)info autorelease];
    AudioFileClose(reader);
    const auto field = [tags](NSString* key) -> NSString* {
        id value = tags[key];
        return [value isKindOfClass:NSString.class] && [value length] <= 1024 ? value : @"";
    };
    NSString* title = field(@kAFInfoDictionary_Title);
    NSString* artist = field(@kAFInfoDictionary_Artist);
    if (!title.length) {
        title = path.lastPathComponent.stringByDeletingPathExtension;
        NSRange split = [title rangeOfString:@" - "];
        if (!artist.length && split.location != NSNotFound && split.location && NSMaxRange(split) < title.length) {
            artist = [title substringToIndex:split.location];
            title = [title substringFromIndex:NSMaxRange(split)];
        }
    }
    return @{
        @"title" : title,
        @"artist" : artist,
        @"genre" : field(@kAFInfoDictionary_Genre),
        @"seconds" : @(seconds)
    };
}

constexpr NSUInteger TrackLimit = 300000;

bool FindMusic(NSString* root, NSMutableOrderedSet* files, NSMutableDictionary* folders, NSUInteger& denied) {
    __block NSUInteger failures = 0;
    NSDirectoryEnumerator* it =
        [[NSFileManager defaultManager] enumeratorAtURL:[NSURL fileURLWithPath:root isDirectory:YES]
                             includingPropertiesForKeys:@[ NSURLIsDirectoryKey, NSURLIsSymbolicLinkKey ]
                                                options:NSDirectoryEnumerationSkipsHiddenFiles |
                                                        NSDirectoryEnumerationSkipsPackageDescendants
                                           errorHandler:^BOOL(NSURL*, NSError* error) {
                                               if (error.code == NSFileReadNoPermissionError)
                                                   ++failures;
                                               return YES;
                                           }];
    for (NSURL* url in it)
        @autoreleasepool {
            NSNumber *folder = nil, *link = nil;
            [url getResourceValue:&link forKey:NSURLIsSymbolicLinkKey error:nil];
            if (link.boolValue)
                continue; // The enumerator never descends symlinks. skipDescendants on a leaf can skip the next
                          // real folder.
            [url getResourceValue:&folder forKey:NSURLIsDirectoryKey error:nil];
            if (folder.boolValue) {
                if (!LocalItem(url.path, true))
                    [it skipDescendants];
                continue;
            }
            if (!AudioFormat(url.path))
                continue;
            if (files.count >= TrackLimit)
                return false;
            [files addObject:Canonical(url.path)];
        }
    denied += failures;
    [files sortUsingComparator:^NSComparisonResult(NSString* a, NSString* b) {
        return [a localizedStandardCompare:b];
    }];
    for (NSString* path in files)
        @autoreleasepool {
            NSString* parent = path.stringByDeletingLastPathComponent;
            NSString* name =
                parent.length > root.length ? [parent substringFromIndex:root.length + 1] : root.lastPathComponent;
            if (!folders[name])
                folders[name] = [NSMutableArray array];
            [folders[name] addObject:path];
        }
    return true;
}
}

std::string IslandLibrary::FindXML(const std::string& homeOverride) {
    @autoreleasepool {
        NSString* home = homeOverride.empty() ? NSHomeDirectory() : String(homeOverride);
        if (homeOverride.find('\0') != std::string::npos || !home.isAbsolutePath || [home hasPrefix:@"//"] ||
            [home.pathComponents containsObject:@".."])
            return {};
        home = Canonical(home);
        if ([home isEqual:@"/"])
            return {};
        // macOS exposes /var and /tmp as aliases of their /private paths.
        if ([home hasPrefix:@"/var/"] || [home hasPrefix:@"/tmp/"])
            home = [@"/private" stringByAppendingString:home];
        if (!LocalItem(home, true))
            return {};
        std::vector<XMLCandidate> candidates;
        for (NSString* name in @[ @"Music", @"Downloads", @"Desktop", @"Documents" ])
            CollectXML(home, [home stringByAppendingPathComponent:name], false, candidates);
        for (NSString* folder in RekordboxRoots(home))
            CollectXML(home, folder, true, candidates);
        // Preserve search order for matching timestamps. Rebuild from disk
        // each time so an export overwritten in place is immediately visible.
        std::stable_sort(candidates.begin(), candidates.end(), [](const XMLCandidate& a, const XMLCandidate& b) {
            return a.modified.tv_sec != b.modified.tv_sec ? a.modified.tv_sec > b.modified.tv_sec
                                                          : a.modified.tv_nsec > b.modified.tv_nsec;
        });
        const size_t limit = std::min<size_t>(candidates.size(), 1024);
        for (size_t i = 0; i < limit; ++i)
            @autoreleasepool {
                if (LooksLikeExport(candidates[i].path))
                    return candidates[i].path;
            }
        return {};
    }
}

IslandLibrary::Detected IslandLibrary::Detect(const std::string& homeOverride) {
    @autoreleasepool {
        NSString* home = Canonical(homeOverride.empty() ? NSHomeDirectory() : String(homeOverride));
        Detected found;
        found.xml = DefaultXML(home).length != 0;
        found.analysis = DefaultAnalysis(home).length != 0;
        found.rekordbox = found.xml || found.analysis;
        for (NSString* root in RekordboxRoots(home)) {
            if (Present([root stringByAppendingPathComponent:@"master.db"]) ||
                Present([root stringByAppendingPathComponent:@"datafile.edb"]))
                found.rekordbox = true;
        }
        return found;
    }
}

IslandLibrary::Result IslandLibrary::Scan(const std::string& directory, const std::string& homeOverride,
                                          const std::string& chosen, Source source) {
    @autoreleasepool {
        NSString* home = Canonical(homeOverride.empty() ? NSHomeDirectory() : String(homeOverride));
        NSString* dir = String(directory);
        NSString* path = [dir stringByAppendingPathComponent:@"crate.json"];
        if (source != Source::Rekordbox && source != Source::Local) {
            UpdateSession(dir, nil);
            return {source == Source::Demo ? "DEMO" : "CHOOSE A MUSIC LIBRARY", false, true};
        }
        NSFileManager* fm = NSFileManager.defaultManager;
        NSDictionary* prior = Connection(path);
        NSString* xml = prior[@"xml"];
        NSString* root = prior[@"analysis"];
        NSString* local = prior[@"local"];
        const bool rb = source == Source::Rekordbox;
        NSString* kind = rb ? @"rekordbox" : @"local";
        NSString* selected = chosen.empty() ? @"" : Canonical(String(chosen));
        NSString* current = SessionCatalog(dir)[@"source"];
        const bool same = current ? [current isEqual:kind] : [prior[@"source"] isEqual:kind];
        bool retry = chosen.empty() || [selected isEqual:(rb ? (xml.length ? xml : root) : prior[kind])];
        auto fail = [&](const char* message) -> Result {
            // A rejected replacement leaves the current collection alone. A failed
            // rescan must revoke the checked session rather than play a stale index.
            const bool clear = same && retry;
            if (clear)
                UpdateSession(dir, nil);
            return {message, false, clear};
        };
        if (!chosen.empty() &&
            (!selected.length || !selected.isAbsolutePath || chosen.find('\0') != std::string::npos))
            return fail("CHOOSE A LOCAL FILE OR FOLDER");
        const char* tooMany = "COLLECTION TOO LARGE. CHOOSE A SMALLER FOLDER";
        NSDictionary* exportData = nil;
        NSMutableDictionary* byPath = [NSMutableDictionary dictionary];
        NSMutableDictionary* moved = [NSMutableDictionary dictionary];
        NSMutableDictionary* groups = [NSMutableDictionary dictionary];
        NSArray* rows = nil;
        NSUInteger missed = 0, denied = 0;
        NSString* xmlOnly = prior[@"xmlOnly"];
        NSString* analysisOnly = prior[@"analysisOnly"];
        bool badDefaultXML = false;
        if (rb) {
            if (selected.length) {
                BOOL folder = NO;
                if (![fm fileExistsAtPath:selected isDirectory:&folder])
                    return fail("FILE NOT FOUND");
                if (folder && !LocalItem(selected, true))
                    return fail("CHECK THE FOLDER OR DRIVE");
                NSString* file = folder ? [selected stringByAppendingPathComponent:@"rekordbox.xml"] : selected;
                if (folder && !Present(file)) {
                    root = SelectedAnalysis(selected);
                    if (!root.length)
                        return fail("CHOOSE REKORDBOX XML OR A REKORDBOX USB DRIVE");
                    retry = !xml.length && [root isEqual:prior[@"analysis"]];
                    analysisOnly = root;
                    xml = xmlOnly = @"";
                } else {
                    // An explicit export is a self-contained source. Do not
                    // append songs from an unrelated installed collection.
                    retry = [file isEqual:xml];
                    xml = xmlOnly = file;
                    root = analysisOnly = @"";
                }
            } else if (xml.length && [xml isEqual:xmlOnly]) {
                root = @"";
            } else if (!xml.length && root.length &&
                       ([root isEqual:analysisOnly] ||
                        (!analysisOnly.length && ![AnalysisPaths(home) containsObject:root]))) {
                // Older indexes did not tag a manually selected analysis
                // folder. Preserve non-default roots, even when disconnected.
                analysisOnly = root;
            } else {
                // A tracks-only first run must pick up a subsequent XML export.
                xml = DefaultXML(home);
                root = DefaultAnalysis(home);
                xmlOnly = analysisOnly = @"";
            }
            if (xml.length) {
                if ([xml.pathExtension.lowercaseString isEqual:@"xml"] && LocalItem(xml, false, 256u * 1024 * 1024))
                    exportData = IslandReadXML(xml);
                if (!exportData) {
                    if (xmlOnly.length || !root.length)
                        return fail("CHECK THE REKORDBOX XML OR CHOOSE ANOTHER");
                    badDefaultXML = true;
                }
                missed += [exportData[@"skipped"] unsignedIntegerValue];
            }
            if (root.length && !LocalItem(root, true)) {
                if (!exportData)
                    return fail("CHECK THE USBANLZ FOLDER OR DRIVE");
                root = @"";
            }
            NSArray* analyzed =
                root.length ? IslandScanAnalysis(root, [home stringByAppendingPathComponent:@"Music"], YES) : @[];
            for (NSDictionary* a in analyzed) {
                NSString* actual = Canonical(a[@"file"]);
                NSString* origin = Canonical(a[@"origin"]);
                byPath[actual] = a;
                // The analysis reader resolves an offline entry only when a
                // unique candidate also fits its grid length. Keep the original
                // XML's playlist membership, tags and cue points in that case.
                NSString* key = IslandRelocationKey(origin);
                if (AllowedPath(key, IslandRelocationKey(home)) &&
                    ![key isEqual:IslandRelocationKey(actual)] && !Present(origin))
                    moved[key] = moved[key] ? @"" : actual;
            }
            rows = exportData ? [exportData[@"tracks"] arrayByAddingObjectsFromArray:analyzed] : analyzed;
        } else {
            NSMutableOrderedSet* files = [NSMutableOrderedSet orderedSet];
            if (selected.length)
                local = selected;
            if (!local.length)
                local = [home stringByAppendingPathComponent:@"Music"];
            if (!AllowedPath(local, home) || !LocalItem(local, true) ||
                !AllowedPath(Canonical(local.stringByResolvingSymlinksInPath), home))
                return fail("CHOOSE A LOCAL MUSIC FOLDER OR CHECK THE DRIVE");
            if (!FindMusic(local, files, groups, denied))
                return fail(tooMany);
            rows = files.array;
        }
        NSMutableDictionary *songs = [NSMutableDictionary dictionary], *lookup = [NSMutableDictionary dictionary],
                            *keys = [NSMutableDictionary dictionary], *byFile = [NSMutableDictionary dictionary];
        NSMutableArray *ids = [NSMutableArray array], *lists = [NSMutableArray array],
                       *tree = [NSMutableArray array];
        NSMutableSet* unavailable = [NSMutableSet set];
        NSMutableDictionary* stamps = [NSMutableDictionary dictionary];
        for (id item in rows)
            @autoreleasepool {
                NSDictionary* row = rb ? item : nil;
                NSString* file = rb ? Canonical(row[@"file"]) : item;
                NSString* original = row[@"id"];
                NSString* candidate = original && moved.count ? moved[IslandRelocationKey(file)] : nil;
                if (candidate.length) {
                    const double exported = [row[@"seconds"] doubleValue];
                    const double actual = [byPath[candidate][@"seconds"] doubleValue];
                    if (exported <= 0 || std::abs(actual - exported) <= std::fmax(2., exported * .015))
                        file = candidate;
                }
                if (!file.length || [unavailable containsObject:file])
                    continue;
                if (NSString* previous = byFile[file]) {
                    if (original)
                        keys[original] = previous;
                    continue;
                }
                NSDictionary* analysis = byPath[file];
                double seconds = [row[@"seconds"] doubleValue], bpm = [row[@"bpm"] doubleValue];
                if (seconds <= 0)
                    seconds = [analysis[@"seconds"] doubleValue];
                if (seconds > 1800 && !original) {
                    ++missed;
                    continue;
                }
                if (!(bpm >= 30 && bpm <= 350))
                    bpm = [analysis[@"bpm"] doubleValue];
                NSArray* tempo = row[@"tempo"] ?: @[];
                if (!(bpm >= 30 && bpm <= 350) && tempo.count)
                    bpm = [tempo.firstObject[1] doubleValue];
                if (!(bpm >= 30 && bpm <= 350))
                    bpm = 0;
                NSData* stamp = nil;
                const AudioAccess check = CheckAudio(file, home, &stamp);
                if (check != AudioAccess::Ready) {
                    [unavailable addObject:file];
                    if (check == AudioAccess::Denied)
                        ++denied;
                    else
                        ++missed;
                    continue;
                }
                // XML durations may be rounded or stale and an extension alone
                // does not establish that a referenced file contains audio.
                // The analysis scanner already read headers for verified matches.
                NSDictionary* tags = analysis ?: ReadTags(file);
                seconds = [tags[@"seconds"] doubleValue];
                if (!(seconds > 1 && seconds <= 1800)) {
                    [unavailable addObject:file];
                    ++missed;
                    continue;
                }
                if (!rb)
                    row = tags;
                NSString* key = KeyFor(file);
                if (lookup[key]) {
                    ++missed;
                    continue;
                }
                NSString* title =
                    [row[@"title"] length] ? row[@"title"] : file.lastPathComponent.stringByDeletingPathExtension;
                NSString* artist = [row[@"artist"] length] ? row[@"artist"] : tags[@"artist"] ?: @"";
                songs[key] = @[
                    title, artist, @(bpm), row[@"key"] ?: @"", @(seconds),
                    Searchable([NSString stringWithFormat:@"%@ %@", title, artist]), row[@"date"] ?: @"",
                    row[@"stars"] ?: @0, row[@"genre"] ?: @"", row[@"note"] ?: @"", Searchable(artist),
                    row[@"marks"] ?: @[]
                ];
                lookup[key] = @[ file, analysis[@"dat"] ?: @"", tempo ];
                stamps[key] = stamp;
                if (original)
                    keys[original] = key;
                byFile[file] = key;
                [ids addObject:key];
            }
        if (!ids.count) {
            const char* message = denied                    ? "NO SONG ACCESS. CHECK FILES & FOLDERS"
                                  : source == Source::Local ? "NO PLAYABLE SONGS. CHOOSE A MUSIC FOLDER"
                                  : badDefaultXML           ? "CHECK THE REKORDBOX XML OR CHOOSE ANOTHER"
                                  : exportData && ![exportData[@"tracks"] count]
                                      ? (missed ? "NO LOCAL FILES IN XML. EXPORT DOWNLOADED TRACKS"
                                                : "EMPTY XML. EXPORT YOUR REKORDBOX COLLECTION")
                                  : exportData  ? "NO LOCAL SONGS IN THAT XML. CHECK THE DRIVE"
                                  : root.length ? "NO LOCAL AUDIO FOUND. CHECK THE DRIVE"
                                                : "EXPORT REKORDBOX XML TO ADD PLAYLISTS";
            return fail(message);
        }
        [lists addObject:@{@"name" : @"All songs", @"ids" : ids}];
        auto addList = [&](NSString* name, NSArray* ordered, NSNumber* depth, bool folder) {
            NSInteger index = -1;
            if (!folder) {
                NSMutableArray* items = [NSMutableArray array];
                NSMutableArray* order = [NSMutableArray array];
                NSInteger number = 0;
                for (NSString* old in ordered) {
                    ++number;
                    NSString* key = rb ? keys[old] : byFile[old];
                    if (key) {
                        [items addObject:key];
                        [order addObject:@(number)];
                    }
                }
                if (!rb && !items.count)
                    return;
                index = (NSInteger)lists.count;
                [lists addObject:@{@"name" : name, @"ids" : items, @"no" : order}];
            }
            [tree addObject:@[ name, depth, @(folder ? 1 : 0), @(index) ]];
        };
        for (NSDictionary* node in exportData[@"nodes"])
            addList(node[@"name"], node[@"ids"], node[@"depth"], [node[@"folder"] boolValue]);
        for (NSString* name in [groups.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)])
            addList(name, groups[name], @0, false);
        NSDictionary* catalog = @{
            @"songs" : songs,
            @"lists" : lists,
            @"tree" : tree,
            @"lookup" : lookup,
            @"source" : kind,
            @"analysis" : root,
            @"analysisOnly" : analysisOnly,
            @"xml" : xml,
            @"xmlOnly" : xmlOnly,
            @"local" : local
        };
        if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil] ||
            ![[NSJSONSerialization dataWithJSONObject:catalog options:0 error:nil] writeToFile:path atomically:YES])
            return fail("CANNOT SAVE THE LOCAL MUSIC INDEX");
        UpdateSession(dir, catalog, home, stamps);
        NSString* noun = rb ? @"PLAYLIST" : @"FOLDER";
        NSString* status = [NSString stringWithFormat:@"%lu SONG%@", ids.count, ids.count == 1 ? @"" : @"S"];
        if (badDefaultXML)
            status = [status stringByAppendingString:@"   CHECK XML FOR PLAYLISTS"];
        else if (rb && !exportData)
            status = [status stringByAppendingString:@"   ADD XML FOR PLAYLISTS"];
        else
            status = [status
                stringByAppendingFormat:@"   %lu %@%@", lists.count - 1, noun, lists.count == 2 ? @"" : @"S"];
        if (denied)
            status = [status stringByAppendingFormat:@"   %lu NO ACCESS", denied];
        if (missed)
            status = [status stringByAppendingFormat:@"   %lu SKIPPED", missed];
        return {status.UTF8String, true};
    }
}

namespace {
// Use the same priming adjustment as the creator's afconvert path. Core Audio
// removes these compressed-audio frames before the mixer sees the recording.
double EncoderLead(NSString* file) {
    NSString* ext = file.pathExtension.lowercaseString;
    if (![@[ @"mp3", @"m4a", @"aac", @"mp4" ] containsObject:ext])
        return 0;
    AudioFileID reader = nullptr;
    if (AudioFileOpenURL((__bridge CFURLRef)[NSURL fileURLWithPath:file], kAudioFileReadPermission, 0, &reader))
        return 0;
    AudioFilePacketTableInfo table{};
    AudioStreamBasicDescription format{};
    UInt32 n = sizeof(table), m = sizeof(format);
    bool valid = !AudioFileGetProperty(reader, kAudioFilePropertyPacketTableInfo, &n, &table) &&
                 !AudioFileGetProperty(reader, kAudioFilePropertyDataFormat, &m, &format);
    AudioFileClose(reader);
    if (!valid || table.mPrimingFrames <= 0 || !(format.mSampleRate >= 8000))
        return 0;
    double seconds =
        (double(table.mPrimingFrames) + ([ext isEqualToString:@"mp3"] ? 529. : 0.)) / format.mSampleRate;
    return seconds < .150 ? seconds : 0.;
}

NSArray* TempoGrid(NSArray* markers, double bpm, double seconds) {
    if (!(seconds > 0 && seconds <= 1800))
        seconds = 1800;
    NSMutableArray* beats = [NSMutableArray array];
    if (!markers.count)
        markers = @[ @[ @0, @(bpm), @1 ] ];
    for (NSUInteger i = 0; i < markers.count && beats.count < 11000; ++i) {
        double start = [markers[i][0] doubleValue], speed = [markers[i][1] doubleValue];
        if (!(speed >= 30 && speed <= 350) || start < -30 || start > seconds)
            continue;
        double end = i + 1 < markers.count ? fmin(seconds, [markers[i + 1][0] doubleValue]) : seconds;
        NSInteger beat = [markers[i][2] integerValue] - 1;
        for (int k = 0; k < 11000 && beats.count < 11000; ++k) {
            double t = start + k * 60.0 / speed;
            if (t >= end - .03)
                break;
            if (t < 0 || (beats.count && t <= [beats.lastObject[1] doubleValue] + .08))
                continue;
            [beats addObject:@[ @(1 + ((beat + k) % 4)), @(t) ]];
        }
    }
    return beats;
}
}

std::string IslandLibrary::Track(const std::string& directory, const std::string& idString) {
    @autoreleasepool {
        if (idString.size() != 19 || idString.front() != '7' ||
            idString.find_first_not_of("0123456789") != std::string::npos)
            return {};
        NSString* key = String(idString);
        NSDictionary* catalog = SessionCatalog(String(directory));
        NSArray *record = catalog[@"songs"][key], *entry = catalog[@"lookup"][key];
        if (entry.count != 3 || record.count < 5)
            return {};
        NSData* stamp = nil;
        if (CheckAudio(entry[0], catalog[@"home"], &stamp) != AudioAccess::Ready ||
            ![stamp isEqual:catalog[@"stamps"][key]])
            return {};
        const bool autoGrid = [record[2] doubleValue] == 0;
        NSArray* beats = [entry[1] length] ? IslandGrid(entry[1]) : @[];
        if (!autoGrid && beats.count < 2)
            beats = TempoGrid(entry[2], [record[2] doubleValue], [record[4] doubleValue]);
        const double lead = autoGrid ? 0 : EncoderLead(entry[0]);
        if (lead > 0) {
            NSMutableArray* adjusted = [NSMutableArray arrayWithCapacity:beats.count];
            for (NSArray* beat in beats) {
                const double time = [beat[1] doubleValue] - lead;
                if (time >= 0)
                    [adjusted addObject:@[ beat[0], @(time) ]];
            }
            beats = adjusted;
        }
        if (beats.count < 2)
            beats = @[];
        NSMutableDictionary* json = [@{
            @"id" : key,
            @"title" : record[0],
            @"artist" : record[1],
            @"bpm" : record[2],
            @"key" : record[3],
            @"seconds" : record[4],
            @"localFile" : entry[0],
            @"beats" : beats,
            @"phrases" : @[]
        } mutableCopy];
        [json autorelease];
        if (autoGrid || !beats.count)
            json[@"autoGrid"] = @YES;
        NSData* bytes = [NSJSONSerialization dataWithJSONObject:json options:0 error:nil];
        if (!bytes)
            return {};
        return std::string(static_cast<const char*>(bytes.bytes), bytes.length);
    }
}
