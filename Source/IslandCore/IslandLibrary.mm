#include "IslandLibrary.h"
#include "IslandXML.h"
#include "IslandAnalysis.h"
#import <Foundation/Foundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <pwd.h>
#include <set>
#include <string_view>
#include <sys/stat.h>
#include <sys/mount.h>
#include <unistd.h>
#include <vector>
#ifndef ISLAND_DATALESS
#define ISLAND_DATALESS SF_DATALESS
#endif

// Examine XML structure without constructing the collection or opening audio.
// Large files are probed only through the start of their COLLECTION.
@interface IslandExportProbe : NSObject <NSXMLParserDelegate> {
@public
    NSUInteger depth;
    BOOL found, partial, rekordbox, empty;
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
    } else if (depth == 2 && [tag isEqual:@"PRODUCT"]) {
        rekordbox = [attributes[@"Name"].lowercaseString hasPrefix:@"rekordbox"];
    } else if (depth == 2 && [tag isEqual:@"COLLECTION"]) {
        found = YES;
        empty = [attributes[@"Entries"] isEqual:@"0"];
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
struct {
    std::string found;
    std::string xml;
    std::string linked, advice;
    std::string warning, detail;
    std::set<std::string> asked;
    std::set<std::string> closed;
} report;

void UpdateSession(NSString* directory, NSDictionary* publish, NSString* home = nil, NSDictionary* stamps = nil) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    if (!publish && ![directory isEqualToString:session[@"directory"]])
        return;
    if (!publish)
        report.xml = report.linked = "";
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

// The protected folder, iCloud Drive or drive that holds a file. Empty elsewhere.
NSString* PlaceOf(NSString* file, NSString* home) {
    NSString* inside =
        [file hasPrefix:[home stringByAppendingString:@"/"]] ? [file substringFromIndex:home.length + 1] : nil;
    for (NSString* name in @[ @"Downloads", @"Desktop", @"Documents" ])
        if ([inside hasPrefix:[name stringByAppendingString:@"/"]])
            return name;
    if ([inside hasPrefix:@"Library/Mobile Documents/"])
        return @"iCloud Drive";
    NSArray* parts = file.pathComponents;
    return [file hasPrefix:@"/Volumes/"] && parts.count > 3 ? [@"/Volumes/" stringByAppendingString:parts[2]] : @"";
}

// Copy just the connection settings. Release the previous on-disk catalog
// before walking the library, even if it contains hundreds of thousands of rows.
NSDictionary* Connection(NSString* path, NSString* home) {
    NSMutableDictionary* settings = [NSMutableDictionary dictionary];
    @autoreleasepool {
        NSDictionary* prior = ReadJSON(path);
        for (NSString* key in @[
                 @"source", @"analysis", @"analysisOnly", @"xml", @"xmlOnly", @"xmlBy", @"xmlAt", @"xmlDate",
                 @"asked", @"local"
             ]) {
            id value = prior[key];
            settings[key] = [value isKindOfClass:NSString.class] ? value : @"";
        }
        NSDictionary* lookup = prior[@"lookup"];
        NSMutableSet* asked = [NSMutableSet setWithArray:[settings[@"asked"] componentsSeparatedByString:@"|"]];
        if ([lookup isKindOfClass:NSDictionary.class])
            for (id entry in lookup.objectEnumerator)
                if ([entry isKindOfClass:NSArray.class] && [entry count] && [entry[0] isKindOfClass:NSString.class])
                    [asked addObject:PlaceOf(entry[0], home)];
        [asked removeObject:@""];
        settings[@"asked"] =
            [[asked.allObjects sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@"|"];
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
        (st.st_flags & ISLAND_DATALESS) || statfs(path, &volume) || !(volume.f_flags & MNT_LOCAL))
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

constexpr off_t MaxXML = 256 * 1024 * 1024;
struct Export {
    std::string path;
    timespec modified{};
    bool rekordbox = false, empty = false, read = false;
    std::vector<uint64_t> ids, files;
    std::vector<int> days;
    std::pair<dev_t, ino_t> disk;
};

double Seconds(const timespec& t) {
    return double(t.tv_sec) + t.tv_nsec * 1e-9;
}
bool Later(const Export& a, const Export& b) {
    return a.modified.tv_sec != b.modified.tv_sec ? a.modified.tv_sec > b.modified.tv_sec
                                                  : a.modified.tv_nsec > b.modified.tv_nsec;
}
NSString* Day(const timespec& t, bool full) {
    NSDate* date = [NSDate dateWithTimeIntervalSince1970:t.tv_sec];
    NSDateFormatter* format = [[NSDateFormatter new] autorelease];
    format.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    format.dateFormat = @"yyyy";
    full |= ![[format stringFromDate:date] isEqual:[format stringFromDate:NSDate.date]];
    format.dateFormat = full ? @"d MMM yyyy" : @"d MMM";
    return [format stringFromDate:date];
}
void ForgetSearch() {
    std::lock_guard<std::mutex> lock(sessionMutex);
    report.found.clear();
    report.warning.clear();
    report.detail.clear();
    report.closed.clear();
}
bool ByFindXML(const std::string& path) {
    @autoreleasepool {
        std::lock_guard<std::mutex> lock(sessionMutex);
        return !report.found.empty() && [Canonical(String(path)) isEqual:Canonical(String(report.found))];
    }
}
NSString* AskedPlaces(NSString* before) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    NSMutableSet* all = [NSMutableSet setWithArray:[before componentsSeparatedByString:@"|"]];
    for (const auto& name : report.asked)
        [all addObject:String(name)];
    [all removeObject:@""];
    return [[all.allObjects sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@"|"];
}
NSString* Linked(NSString* xml, const timespec& modified, NSCountedSet* refused) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    report.xml = xml ? xml.UTF8String : "";
    report.linked =
        xml ? [NSString stringWithFormat:@"%@, %@", xml.lastPathComponent, Day(modified, true)].UTF8String : "";
    report.advice = report.detail;
    NSString* place = nil;
    for (NSString* name in refused)
        if (name.length && (!place || [refused countForObject:name] > [refused countForObject:place]))
            place = name;
    if (report.advice.empty() || (place && report.closed.count(place.UTF8String)))
        if (place) {
            const NSUInteger n = [refused countForObject:place];
            report.advice = [NSString stringWithFormat:@"macOS blocks %@ (%lu song%s). See Files & Folders.",
                                                       place.lastPathComponent, n, n == 1 ? "" : "s"]
                                .UTF8String;
        }
    return String(report.warning);
}
struct Place {
    std::string name, path;
    int levels;
    bool guarded;
};
struct Hunt {
    std::vector<Export> files, cloud;
    double spent = 0;
};
bool Package(const char* name) {
    static const char* kinds[] = {"app",           "bundle",    "framework", "musiclibrary",
                                  "photoslibrary", "tvlibrary", "fcpbundle", "imovielibrary",
                                  "sparsebundle",  "logicx",    "band",      "xcodeproj"};
    const char* dot = strrchr(name, '.');
    if (dot)
        for (const char* kind : kinds)
            if (!strcasecmp(dot + 1, kind))
                return true;
    return false;
}

// Lists XML files a few folders deep within a time limit. Skips hidden items,
// links, app packages and other disks.
int Walk(const Place& place, double seconds, Hunt& hunt) {
    double from = 0, until = 0;
    const auto done = [&] {
        hunt.spent += CFAbsoluteTimeGetCurrent() - from;
        return 0;
    };
    struct Folder {
        std::string path;
        int level;
    };
    std::vector<Folder> queue{{place.path, 0}};
    dev_t device = 0;
    unsigned seen = 0;
    for (size_t at = 0; at < queue.size(); ++at) {
        const Folder here = queue[at];
        const int fd = open(here.path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW_ANY);
        if (fd < 0) {
            if (!at)
                return errno;
            continue;
        }
        struct stat top{};
        DIR* entries = fstat(fd, &top) || (at && top.st_dev != device) ? nullptr : fdopendir(fd);
        if (!entries) {
            close(fd);
            continue;
        }
        if (!at) {
            device = top.st_dev;
            from = CFAbsoluteTimeGetCurrent();
            until = from + seconds;
        }
        while (const dirent* entry = readdir(entries)) {
            const char* name = entry->d_name;
            if (++seen > 200000 || (!(seen & 63) && CFAbsoluteTimeGetCurrent() > until)) {
                closedir(entries);
                return done();
            }
            if (*name == '.')
                continue;
            const bool xml = entry->d_namlen > 4 && !strcasecmp(name + entry->d_namlen - 4, ".xml");
            const bool folder =
                here.level < place.levels && (entry->d_type == DT_DIR || entry->d_type == DT_UNKNOWN);
            if (!xml && (!folder || Package(name)))
                continue;
            struct stat s{};
            if (fstatat(fd, name, &s, AT_SYMLINK_NOFOLLOW))
                continue;
            if (S_ISDIR(s.st_mode)) {
                const bool apple =
                    !at && place.name == "Music" && (!strcasecmp(name, "Music") || !strcasecmp(name, "iTunes"));
                if (folder && !apple && !(s.st_flags & ISLAND_DATALESS))
                    queue.push_back({here.path + "/" + name, here.level + 1});
            } else if (xml && S_ISREG(s.st_mode) && s.st_size > 0 && s.st_size <= MaxXML)
                @autoreleasepool {
                    NSString* path = [NSString stringWithUTF8String:(here.path + "/" + name).c_str()];
                    if (!path)
                        continue;
                    Export file;
                    file.path = path.precomposedStringWithCanonicalMapping.UTF8String;
                    file.modified = s.st_mtimespec;
                    file.disk = {s.st_dev, s.st_ino};
                    (s.st_flags & ISLAND_DATALESS ? hunt.cloud : hunt.files).push_back(std::move(file));
                }
        }
        closedir(entries);
        if (CFAbsoluteTimeGetCurrent() > until)
            break;
    }
    return done();
}

// Listing a protected folder can prompt for permission. Unless the person chose
// Find XML, only return protected places that they were already asked about.
std::vector<Place> Places(NSString* home, bool ask, NSString* asked) {
    std::vector<Place> places;
    NSArray* before = [asked componentsSeparatedByString:@"|"];
    const auto add = [&](NSString* name, NSString* path, int levels, bool guarded) {
        if (guarded && !ask && ![before containsObject:name])
            return;
        if (LocalItem(path, true))
            places.push_back({name.UTF8String, path.UTF8String, levels, guarded});
    };
    for (NSString* name in @[ @"Music", @"Downloads", @"Desktop", @"Documents" ])
        add(name, [home stringByAppendingPathComponent:name], 3, ![name isEqual:@"Music"]);
    for (NSString* root in RekordboxRoots(home))
        add(@"rekordbox", root, 0, false);
    add(@"home", home, 0, false);
    add(@"iCloud Drive", [home stringByAppendingPathComponent:@"Library/Mobile Documents/com~apple~CloudDocs"], 2,
        true);
    const passwd* user = getpwuid(getuid());
    const bool real = user && user->pw_dir && [Canonical(String(user->pw_dir)) isEqual:home];
    if (real)
        add(@"Shared", @"/Users/Shared", 1, false);
    NSString* drives = real ? @"/Volumes" : [home stringByAppendingPathComponent:@"Volumes"];
    struct stat own{}, drive{};
    int count = 0;
    if (!stat(home.fileSystemRepresentation, &own))
        if (DIR* entries = opendir(drives.fileSystemRepresentation)) {
            while (const dirent* entry = readdir(entries)) {
                NSString* name = *entry->d_name == '.' ? nil : [NSString stringWithUTF8String:entry->d_name];
                NSString* path = name ? [drives stringByAppendingPathComponent:name] : nil;
                if (!path || lstat(path.fileSystemRepresentation, &drive) || (real && drive.st_dev == own.st_dev))
                    continue;
                if (count < 6 && (ask || [before containsObject:[@"/Volumes/" stringByAppendingString:name]])) {
                    add([@"/Volumes/" stringByAppendingString:name], path, 1, true);
                    ++count;
                }
            }
            closedir(entries);
        }
    return places;
}
enum class Look {
    No,
    Cut,
    Yes
};
Look LooksLikeExport(Export& file) {
    const int fd = open(file.path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW_ANY);
    if (fd < 0)
        return Look::No;
    struct stat s{};
    struct statfs volume{};
    char head[32768], tail[4096];
    const bool local = !fstat(fd, &s) && S_ISREG(s.st_mode) && !(s.st_flags & ISLAND_DATALESS) && s.st_size > 0 &&
                       s.st_size <= MaxXML && !fstatfs(fd, &volume) && (volume.f_flags & MNT_LOCAL);
    const ssize_t n = local ? read(fd, head, sizeof(head)) : -1;
    const bool partial = s.st_size > off_t(sizeof(head));
    const ssize_t end = local && partial ? pread(fd, tail, sizeof(tail), s.st_size - sizeof(tail)) : 0;
    close(fd);
    if (n <= 0 || (!partial && n != s.st_size) || (partial && end <= 0))
        return Look::No;
    const std::string_view prefix(head, n), rest = partial ? std::string_view(tail, end) : prefix;
    if (prefix.find("<DJ_PLAYLISTS") == prefix.npos || prefix.find('\0') != prefix.npos ||
        prefix.find("<!DOCTYPE") != prefix.npos || prefix.find("<!ENTITY") != prefix.npos)
        return Look::No;
    NSXMLParser* parser = [[[NSXMLParser alloc] initWithData:[NSData dataWithBytes:head length:n]] autorelease];
    IslandExportProbe* probe = [[[IslandExportProbe alloc] init] autorelease];
    probe->partial = partial;
    parser.shouldResolveExternalEntities = NO;
    parser.externalEntityResolvingPolicy = NSXMLParserResolveExternalEntitiesNever;
    parser.delegate = probe;
    const bool parsed = [parser parse] && !parser.parserError;
    parser.delegate = nil;
    if (!probe->found)
        return Look::No;
    if (rest.find("</DJ_PLAYLISTS>") == rest.npos)
        return Look::Cut;
    file.rekordbox = probe->rekordbox;
    file.empty = probe->empty;
    return partial || parsed ? Look::Yes : Look::No;
}

// Reads just enough of each track to tell whether two exports hold the same library.
void ReadSongs(Export& file) {
    if (std::exchange(file.read, true))
        return;
    NSData* data = [NSData dataWithContentsOfFile:String(file.path) options:NSDataReadingUncached error:nil];
    const std::string_view all(static_cast<const char*>(data.bytes), data.length);
    constexpr std::string_view mark = "<TRACK";
    const auto hash = [](std::string_view text, uint64_t h = 14695981039346656037ULL) {
        for (const unsigned char c : text)
            h = (h ^ c) * 1099511628211ULL;
        return h;
    };
    for (size_t at = all.find(mark); at != all.npos; at = all.find(mark, at)) {
        at += mark.size();
        if (at >= all.size() || !all[at] || !strchr(" \t\r\n", all[at]))
            continue;
        std::string_view id, place, added;
        while (at < all.size()) {
            while (at < all.size() && strchr(" \t\r\n", all[at]) && all[at])
                ++at;
            const size_t equals = all.find_first_of("=>/", at);
            if (equals == all.npos || all[equals] != '=' || equals + 1 >= all.size())
                break;
            const size_t close = all.find(all[equals + 1], equals + 2);
            if (close == all.npos)
                break;
            const auto name = all.substr(at, equals - at), value = all.substr(equals + 2, close - equals - 2);
            if (name == "TrackID")
                id = value;
            else if (name == "Location")
                place = value;
            else if (name == "DateAdded")
                added = value;
            at = close + 1;
        }
        if (id.empty() || place.empty())
            continue;
        file.ids.push_back(hash(id, hash(place.substr(place.rfind('/') + 1))));
        file.files.push_back(hash(place));
        if (added.size() == 10 && added[4] == '-' && added[7] == '-') {
            int day = 0;
            for (const char c : added)
                if (c >= '0' && c <= '9')
                    day = day * 10 + c - '0';
            if (day > 19000000 && day < 21000000)
                file.days.push_back(day);
        }
    }
    for (auto* list : {&file.ids, &file.files}) {
        std::sort(list->begin(), list->end());
        list->erase(std::unique(list->begin(), list->end()), list->end());
    }
    std::sort(file.days.begin(), file.days.end());
}
bool SameLibrary(const Export& a, const Export& b) {
    const auto shares = [](const std::vector<uint64_t>& x, const std::vector<uint64_t>& y) {
        size_t both = 0;
        for (size_t i = 0, j = 0; i < x.size() && j < y.size();)
            if (x[i] == y[j]) {
                ++both;
                ++i;
                ++j;
            } else if (x[i] < y[j])
                ++i;
            else
                ++j;
        return both && both * 2 >= std::min(x.size(), y.size());
    };
    return shares(a.ids, b.ids) || shares(a.files, b.files);
}
bool Outdated(const Export& a, const Export& b) {
    if (!SameLibrary(a, b))
        return false;
    const int last = a.days.empty() ? 0 : a.days.back(), other = b.days.empty() ? 0 : b.days.back();
    if (last && b.days.end() - std::upper_bound(b.days.begin(), b.days.end(), last) >= 3)
        return true;
    if (a.files.size() * 10 < b.files.size() && last <= other)
        return true;
    return Seconds(a.modified) - Seconds(b.modified) <= 2. &&
           (other != last ? other > last : b.files.size() > a.files.size());
}
template <typename T> void Prefer(std::vector<Export>& all, T&& good) {
    if (std::any_of(all.begin(), all.end(), good))
        all.erase(std::remove_if(all.begin(), all.end(), [&](const Export& e) { return !good(e); }), all.end());
}

// The file date alone can mislead after a copy. Prefer an export of the same
// library that holds tracks added later.
std::string Newest(std::vector<Export> all) {
    Prefer(all, [](const Export& e) { return !e.empty; });
    Prefer(all, [](const Export& e) { return e.rekordbox; });
    if (all.empty())
        return {};
    if (all.size() > 8)
        all.resize(8);
    size_t best = 0;
    if (all.size() > 1)
        for (auto& file : all)
            @autoreleasepool {
                ReadSongs(file);
            }
    for (size_t i = 1; i < all.size(); ++i) {
        const auto last = [&](size_t k) {
            return all[k].days.empty() ? 0 : all[k].days.back();
        };
        if (Outdated(all[0], all[i]) && (!best || last(i) > last(best)))
            best = i;
    }
    return all[best].path;
}
bool InCloud(NSString* path) {
    struct stat s{};
    const char* raw = path.fileSystemRepresentation;
    return raw && !lstat(raw, &s) && S_ISREG(s.st_mode) && (s.st_flags & ISLAND_DATALESS);
}
bool Download(const std::vector<std::string>& paths, double seconds) {
    @autoreleasepool {
        for (const auto& path : paths)
            [NSFileManager.defaultManager startDownloadingUbiquitousItemAtURL:[NSURL fileURLWithPath:String(path)
                                                                                         isDirectory:NO]
                                                                        error:nil];
        const double until = CFAbsoluteTimeGetCurrent() + seconds;
        for (;;) {
            if (std::none_of(paths.begin(), paths.end(), [](const std::string& p) { return InCloud(String(p)); }))
                return true;
            if (CFAbsoluteTimeGetCurrent() > until)
                return false;
            usleep(100000);
        }
    }
}
std::vector<Export> Exports(NSString* home, bool ask, NSString* asked, const std::string& also) {
    Hunt hunt;
    std::set<std::string> opened, closed;
    std::vector<Place> places = Places(home, ask, asked);
    NSArray* answered = [asked componentsSeparatedByString:@"|"];
    const auto quiet = [&](const Place& p) {
        return !p.guarded || [answered containsObject:String(p.name)];
    };
    if (ask)
        std::stable_partition(places.begin(), places.end(), quiet);
    const auto holds = [&](bool fresh) {
        std::stable_sort(hunt.files.begin(), hunt.files.end(), Later);
        size_t looked = 0;
        for (auto& file : hunt.files)
            @autoreleasepool {
                if (++looked > 1024)
                    break;
                if (fresh && std::llabs((long long)time(nullptr) - (long long)file.modified.tv_sec) > 86400)
                    continue;
                if (LooksLikeExport(file) == Look::Yes && file.rekordbox && !file.empty)
                    return true;
            }
        return false;
    };
    for (const Place& place : places) {
        if (ask && !quiet(place)) {
            if (holds(true))
                break;
            const bool usual = place.name == "Downloads" || place.name == "Desktop" || place.name == "Documents";
            if (!usual && hunt.cloud.empty() && !holds(false))
                break;
        }
        const int problem = Walk(place, std::max(.2, std::min(ask ? 2. : .6, (ask ? 6. : 2.) - hunt.spent)), hunt);
        if (!place.guarded)
            continue;
        if (ask)
            opened.insert(place.name);
        if ((problem == EPERM || problem == EACCES) && place.name.front() != '/')
            closed.insert(place.name);
    }
    struct stat s{};
    char direct[PATH_MAX];
    if (!also.empty() && realpath(also.c_str(), direct) && !lstat(direct, &s) && S_ISREG(s.st_mode)) {
        Export file;
        file.path = direct;
        file.modified = s.st_mtimespec;
        file.disk = {s.st_dev, s.st_ino};
        auto& list = s.st_flags & ISLAND_DATALESS ? hunt.cloud : hunt.files;
        list.insert(list.begin(), file);
    }
    std::vector<Export> good;
    std::string cut;
    const auto sift = [&](std::vector<Export>& files) {
        std::stable_sort(files.begin(), files.end(), Later);
        std::set<std::pair<dev_t, ino_t>> done;
        size_t looked = 0;
        for (auto& file : files)
            @autoreleasepool {
                if (!done.insert(file.disk).second)
                    continue;
                if (good.size() >= 12 || ++looked > 1024)
                    break;
                const Look look = LooksLikeExport(file);
                if (look == Look::Yes)
                    good.push_back(file);
                else if (look == Look::Cut && good.empty() && cut.empty())
                    cut = file.path;
            }
        std::stable_sort(good.begin(), good.end(), Later);
    };
    sift(hunt.files);
    std::stable_sort(hunt.cloud.begin(), hunt.cloud.end(), Later);
    std::vector<std::string> wanted;
    for (const auto& file : hunt.cloud)
        if (wanted.size() < 3 && (good.empty() || Later(file, good.front())))
            wanted.push_back(file.path);
    std::string missing;
    if (!wanted.empty()) {
        Download(wanted, ask ? 6. : 1.5);
        std::vector<Export> arrived;
        for (const auto& file : hunt.cloud)
            if (std::find(wanted.begin(), wanted.end(), file.path) != wanted.end()) {
                if (!InCloud(String(file.path)))
                    arrived.push_back(file);
                else if (missing.empty())
                    missing = file.path;
            }
        sift(arrived);
    }
    std::lock_guard<std::mutex> lock(sessionMutex);
    report.asked.insert(opened.begin(), opened.end());
    report.closed = closed;
    report.warning.clear();
    report.detail.clear();
    const auto name = [](const std::string& path) {
        return path.substr(path.rfind('/') + 1);
    };
    if (!missing.empty()) {
        report.warning = "NEWER XML IN ICLOUD";
        report.detail = name(missing) + " is still in iCloud. Wait a bit, then Find XML again.";
    } else if (!cut.empty()) {
        report.warning = "NEWEST XML INCOMPLETE";
        report.detail = name(cut) + " is incomplete. Export it again in rekordbox.";
    } else if (!closed.empty()) {
        std::string all;
        for (const auto& place : closed)
            all += (all.empty() ? "" : ", ") + place;
        report.warning = [String(all) uppercaseString].UTF8String + std::string(" BLOCKED");
        report.detail = "macOS blocks " + all + ". See Files & Folders.";
    }
    return good;
}
NSString* SearchHome(const std::string& homeOverride) {
    NSString* home = homeOverride.empty() ? NSHomeDirectory() : String(homeOverride);
    if (homeOverride.find('\0') != std::string::npos || !home.isAbsolutePath || [home hasPrefix:@"//"] ||
        [home.pathComponents containsObject:@".."])
        return nil;
    home = Canonical(home);
    if ([home isEqual:@"/"])
        return nil;
    if ([home hasPrefix:@"/var/"] || [home hasPrefix:@"/tmp/"])
        home = [@"/private" stringByAppendingString:home];
    return LocalItem(home, true) ? home : nil;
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

// Look for a fresher export of the connected library before a normal scan.
static std::string NewerExport(const std::string& directory, const std::string& homeOverride) {
    @autoreleasepool {
        NSString* home = SearchHome(homeOverride);
        if (!home)
            return {};
        NSString* plain = Canonical(home);
        NSDictionary* prior = Connection([String(directory) stringByAppendingPathComponent:@"crate.json"], plain);
        NSString *xml = prior[@"xml"], *root = prior[@"analysis"], *only = prior[@"analysisOnly"];
        if (!xml.length && root.length &&
            ([root isEqual:only] || (!only.length && ![AnalysisPaths(plain) containsObject:root])))
            return {};
        const bool picked = xml.length && [xml isEqual:prior[@"xmlOnly"]];
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            for (NSString* name in [prior[@"asked"] componentsSeparatedByString:@"|"])
                if (name.length)
                    report.asked.insert(name.UTF8String);
        }
        auto exports = Exports(home, false, prior[@"asked"], picked ? xml.UTF8String : "");
        if (!picked)
            return Newest(exports);
        struct stat s{};
        const bool present = !stat(xml.fileSystemRepresentation, &s);
        const auto saved = std::find_if(exports.begin(), exports.end(), [&](const Export& e) {
            return present && e.disk.first == s.st_dev && e.disk.second == s.st_ino;
        });
        const bool there = saved != exports.end(), byHand = [prior[@"xmlBy"] isEqual:@"hand"];
        if (!there && ![prior[@"xmlDate"] length])
            return {};
        const double choice = byHand ? [prior[@"xmlAt"] doubleValue] : 0;
        const double since = there ? choice : std::max(choice, [prior[@"xmlDate"] doubleValue]);
        std::vector<Export> all;
        Export now;
        if (there) {
            ReadSongs(*saved);
            now = *saved;
        }
        for (auto& e : exports)
            @autoreleasepool {
                if (there && e.disk == now.disk) {
                    all.push_back(e);
                    continue;
                }
                if (e.empty || Seconds(e.modified) <= since)
                    continue;
                if (there) {
                    if (now.rekordbox != e.rekordbox && (now.rekordbox || byHand))
                        continue;
                    ReadSongs(e);
                    if (!SameLibrary(now, e))
                        continue;
                }
                all.push_back(e);
            }
        const std::string newest = Newest(all);
        return there && newest == now.path ? std::string() : newest;
    }
}

std::string IslandLibrary::FindXML(const std::string& homeOverride) {
    @autoreleasepool {
        NSString* home = SearchHome(homeOverride);
        if (!home)
            return {};
        std::string connected;
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            connected = report.xml;
        }
        const std::string newest = Newest(Exports(home, true, AskedPlaces(@""), connected));
        std::lock_guard<std::mutex> lock(sessionMutex);
        report.found = newest;
        report.advice = report.detail;
        return newest;
    }
}

IslandLibrary::Detected IslandLibrary::Detect(const std::string& homeOverride) {
    @autoreleasepool {
        NSString* home = Canonical(homeOverride.empty() ? NSHomeDirectory() : String(homeOverride));
        Detected found;
        found.xml = DefaultXML(home).length != 0;
        if (NSString* open = found.xml ? nil : SearchHome(homeOverride)) {
            Hunt hunt;
            Walk({"Music", [open stringByAppendingPathComponent:@"Music"].UTF8String, 0, false}, .05, hunt);
            std::stable_sort(hunt.files.begin(), hunt.files.end(), Later);
            if (hunt.files.size() > 16)
                hunt.files.resize(16);
            for (auto& file : hunt.files)
                @autoreleasepool {
                    if (LooksLikeExport(file) == Look::Yes) {
                        found.xml = true;
                        break;
                    }
                }
        }
        found.analysis = DefaultAnalysis(home).length != 0;
        found.rekordbox = found.xml || found.analysis;
        for (NSString* root in RekordboxRoots(home)) {
            if (Present([root stringByAppendingPathComponent:@"master.db"]) ||
                Present([root stringByAppendingPathComponent:@"datafile.edb"]))
                found.rekordbox = true;
        }
        std::lock_guard<std::mutex> lock(sessionMutex);
        found.linked = report.linked;
        found.advice = report.advice;
        return found;
    }
}

static IslandLibrary::Result ScanSource(const std::string& directory, const std::string& homeOverride,
                                        const std::string& chosen, IslandLibrary::Source source, bool useDefaults,
                                        const std::string& newest) {
    using namespace IslandLibrary;
    @autoreleasepool {
        NSString* home = Canonical(homeOverride.empty() ? NSHomeDirectory() : String(homeOverride));
        NSString* dir = String(directory);
        NSString* path = [dir stringByAppendingPathComponent:@"crate.json"];
        if (source != Source::Rekordbox && source != Source::Local) {
            UpdateSession(dir, nil);
            return {source == Source::Demo ? "DEMO" : "CHOOSE A MUSIC LIBRARY", false, true};
        }
        NSFileManager* fm = NSFileManager.defaultManager;
        NSDictionary* prior = Connection(path, home);
        NSString* xml = prior[@"xml"];
        NSString* root = prior[@"analysis"];
        NSString* local = prior[@"local"];
        const bool rb = source == Source::Rekordbox;
        NSString* kind = rb ? @"rekordbox" : @"local";
        NSString* selected = chosen.empty() ? @"" : Canonical(String(chosen));
        NSString* current = SessionCatalog(dir)[@"source"];
        const bool same = current ? [current isEqual:kind] : [prior[@"source"] isEqual:kind];
        useDefaults = useDefaults && chosen.empty();
        if (useDefaults && !rb)
            selected = [home stringByAppendingPathComponent:@"Music"];
        bool retry =
            (chosen.empty() && !useDefaults) || [selected isEqual:(rb ? (xml.length ? xml : root) : prior[kind])];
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
        NSString *xmlBy = prior[@"xmlBy"], *xmlAt = prior[@"xmlAt"], *xmlDate = prior[@"xmlDate"];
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
                    xmlBy = ByFindXML(file.UTF8String) ? @"find" : @"hand";
                    xmlAt = [NSString stringWithFormat:@"%.3f", NSDate.date.timeIntervalSince1970];
                }
            } else if (useDefaults) {
                root = DefaultAnalysis(home);
                retry = !xml.length && [root isEqual:prior[@"analysis"]];
                if (!root.length)
                    return fail("NO ANALYZED TRACKS FOUND. EXPORT REKORDBOX XML");
                xml = xmlOnly = @"";
                analysisOnly = root;
            } else if (xml.length && [xml isEqual:xmlOnly]) {
                if (!newest.empty())
                    xml = xmlOnly = Canonical(String(newest));
                root = @"";
            } else if (!xml.length && root.length &&
                       ([root isEqual:analysisOnly] ||
                        (!analysisOnly.length && ![AnalysisPaths(home) containsObject:root]))) {
                // Older indexes did not tag a manually selected analysis
                // folder. Preserve non-default roots, even when disconnected.
                analysisOnly = root;
            } else {
                // A tracks-only first run must pick up a subsequent XML export.
                xml = newest.empty() ? DefaultXML(home) : Canonical(String(newest));
                root = DefaultAnalysis(home);
                xmlOnly = analysisOnly = @"";
            }
            if (xml.length) {
                if (InCloud(xml) && !Download({xml.UTF8String}, 8.))
                    return fail("XML IS STILL IN ICLOUD. TRY AGAIN SOON");
                if ([xml.pathExtension.lowercaseString isEqual:@"xml"] && LocalItem(xml, false, MaxXML))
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
                if (AllowedPath(key, IslandRelocationKey(home)) && ![key isEqual:IslandRelocationKey(actual)] &&
                    !Present(origin))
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
        NSCountedSet* refused = [NSCountedSet set];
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
                    if (check == AudioAccess::Denied) {
                        ++denied;
                        [refused addObject:PlaceOf(file, home)];
                    } else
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
        struct stat exported{};
        const bool dated = exportData && !stat(xml.fileSystemRepresentation, &exported);
        if (dated)
            xmlDate = [NSString stringWithFormat:@"%.3f", Seconds(exported.st_mtimespec)];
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
            @"xmlBy" : xmlBy,
            @"xmlAt" : xmlAt,
            @"xmlDate" : xmlDate,
            @"asked" : AskedPlaces(prior[@"asked"]),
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
        NSString* warning = Linked(dated ? xml : nil, exported.st_mtimespec, refused);
        if (dated)
            status =
                [status stringByAppendingFormat:@"   XML %@", Day(exported.st_mtimespec, false).uppercaseString];
        if (denied)
            status = [status stringByAppendingFormat:@"   %lu NO ACCESS", denied];
        else if (rb && warning.length)
            status = [status stringByAppendingFormat:@"   %@", warning];
        if (missed)
            status = [status stringByAppendingFormat:@"   %lu SKIPPED", missed];
        return {status.UTF8String, true};
    }
}
IslandLibrary::Result IslandLibrary::Scan(const std::string& directory, const std::string& homeOverride,
                                          const std::string& chosen, Source source, bool useDefaults) {
    if (source == Source::Rekordbox && chosen.empty() && !useDefaults) {
        const std::string newest = NewerExport(directory, homeOverride);
        if (!newest.empty())
            if (const Result now = ScanSource(directory, homeOverride, chosen, source, useDefaults, newest);
                now.updated)
                return now;
    } else if (source != Source::Rekordbox || useDefaults || !ByFindXML(chosen))
        ForgetSearch();
    return ScanSource(directory, homeOverride, chosen, source, useDefaults, {});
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
