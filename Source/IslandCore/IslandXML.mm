#import "IslandXML.h"
#include <cmath>
#include <string_view>

namespace {
enum class Part {
    Document,
    Collection,
    Track,
    Playlists,
    Root,
    Folder,
    ByID,
    ByLocation,
    Skip
};
constexpr NSUInteger MaxBytes = 256u * 1024 * 1024;

bool SafeDocument(NSData* data) {
    if (!data.length || data.length > MaxBytes)
        return false;
    // Screen the exact bytes given to Foundation. Only the UTF-8 export format
    // is supported. A NUL also rules out UTF-16 and UTF-32 declarations.
    std::string_view s(static_cast<const char*>(data.bytes), data.length);
    if (s.find('\0') != s.npos || s.find("<!DOCTYPE") != s.npos || s.find("<!ENTITY") != s.npos)
        return false;
    if (s.substr(0, 3) == "\xEF\xBB\xBF")
        s.remove_prefix(3);
    if (s.empty() || s.front() == '\x4c' || (unsigned char)s.front() > 127)
        return false;
    if (s.substr(0, 5) == "<?xml") {
        auto end = s.find("?>");
        if (end == s.npos || end > 1024)
            return false;
        auto decl = s.substr(0, end);
        auto pos = decl.find("encoding");
        if (pos != s.npos) {
            auto begin = decl.find_first_of("\"'", pos + 8);
            if (begin == decl.npos)
                return false;
            auto name = decl.substr(begin + 1, decl.find(decl[begin], begin + 1) - begin - 1);
            if (name.size() != 5 || strncasecmp(name.data(), "UTF-8", 5))
                return false;
        }
    }
    return true;
}

NSString* LocalFile(NSString* location) {
    if (!location.length || location.length > 32768)
        return nil;
    NSString* path = location;
    if (![location hasPrefix:@"/"]) {
        NSURLComponents* url = [NSURLComponents componentsWithString:location];
        if (![url.scheme.lowercaseString isEqualToString:@"file"] || url.user || url.password || url.port ||
            url.query || url.fragment ||
            (url.host.length && ![url.host.lowercaseString isEqualToString:@"localhost"]))
            return nil;
        path = url.percentEncodedPath.stringByRemovingPercentEncoding;
    }
    if (![path hasPrefix:@"/"] || [path hasPrefix:@"//"] || [path hasSuffix:@"/"] ||
        [path rangeOfCharacterFromSet:[NSCharacterSet controlCharacterSet]].location != NSNotFound)
        return nil;
    if ([path.pathComponents containsObject:@".."])
        return nil;
    return path.stringByStandardizingPath.precomposedStringWithCanonicalMapping;
}

double Number(NSString* s, double missing = 0) {
    if (!s.length || s.length > 36)
        return missing;
    NSScanner* scan = [NSScanner scannerWithString:[s stringByReplacingOccurrencesOfString:@"," withString:@"."]];
    double value;
    return [scan scanDouble:&value] && scan.isAtEnd && std::isfinite(value) ? value : missing;
}
}

@interface IslandXMLReader : NSObject <NSXMLParserDelegate> {
    Part stack[128];
    NSUInteger depth, elements, skipped;
    BOOL hadCollection, hadLists, hadRoot, failed;
    NSMutableArray *tracks, *nodes, *locationLists;
    NSMutableDictionary* byPath;
    // Borrowed references, kept alive by the track and node arrays.
    NSMutableArray *marks, *tempo, *keys;
    double seconds;
    int cue[8];
}
- (NSDictionary*)result;
@end

@implementation IslandXMLReader

- (instancetype)init {
    if ((self = [super init])) {
        tracks = [NSMutableArray new];
        nodes = [NSMutableArray new];
        locationLists = [NSMutableArray new];
        byPath = [NSMutableDictionary new];
    }
    return self;
}

- (void)dealloc {
    [tracks release];
    [nodes release];
    [locationLists release];
    [byPath release];
    [super dealloc];
}

- (void)parser:(NSXMLParser*)parser
    didStartElement:(NSString*)tag
       namespaceURI:(NSString*)uri
      qualifiedName:(NSString*)qname
         attributes:(NSDictionary<NSString*, NSString*>*)a {
    @autoreleasepool {
        if (depth >= 128 || ++elements > 4000000) {
            failed = YES;
            [parser abortParsing];
            return;
        }
        Part parent = depth ? stack[depth - 1] : Part::Skip;
        Part& kind = stack[depth++];
        kind = Part::Skip;
        if (depth == 1) {
            if (![tag isEqual:@"DJ_PLAYLISTS"]) {
                failed = YES;
                [parser abortParsing];
                return;
            }
            kind = Part::Document;
        } else if (parent == Part::Document && [tag isEqual:@"COLLECTION"]) {
            if (hadCollection) {
                failed = YES;
                [parser abortParsing];
                return;
            }
            hadCollection = YES;
            kind = Part::Collection;
        } else if (parent == Part::Document && [tag isEqual:@"PLAYLISTS"]) {
            if (hadLists) {
                failed = YES;
                [parser abortParsing];
                return;
            }
            hadLists = YES;
            kind = Part::Playlists;
        } else if (parent == Part::Collection && [tag isEqual:@"TRACK"]) {
            NSString *key = a[@"TrackID"], *path = LocalFile(a[@"Location"]);
            if (tracks.count + skipped >= 300000) {
                failed = YES;
                [parser abortParsing];
                return;
            }
            if (!key.length || key.length > 128 || !path) {
                ++skipped;
                return;
            }
            kind = Part::Track;
            if (!byPath[path])
                byPath[path] = key;
            marks = [NSMutableArray array];
            tempo = [NSMutableArray array];
            for (int& c : cue)
                c = -1;
            seconds = Number(a[@"TotalTime"]);
            if (seconds < 0 || seconds > 2147483647.)
                seconds = 0;
            double bpm = Number(a[@"AverageBpm"]);
            if (bpm < 0 || bpm > 1000)
                bpm = 0;
            int stars = int(std::lround(fmin(255., fmax(0., Number(a[@"Rating"]))) / 51.));
            NSString* title = a[@"Name"];
            if (!title.length)
                title = path.lastPathComponent.stringByDeletingPathExtension;
            [tracks addObject:@{
                @"id" : key,
                @"file" : path,
                @"title" : title,
                @"artist" : a[@"Artist"] ?: @"",
                @"key" : a[@"Tonality"] ?: @"",
                @"date" : a[@"DateAdded"] ?: @"",
                @"genre" : a[@"Genre"] ?: @"",
                @"note" : a[@"Comments"] ?: @"",
                @"bpm" : @(bpm),
                @"seconds" : @(seconds),
                @"stars" : @(stars),
                @"marks" : marks,
                @"tempo" : tempo
            }];
        } else if (parent == Part::Track && [tag isEqual:@"TEMPO"]) {
            double at = Number(a[@"Inizio"], NAN), bpm = Number(a[@"Bpm"]), beat = Number(a[@"Battito"], 1);
            if (!std::isfinite(at) || at < -30 || at > 1800 || bpm < 30 || bpm > 350 || tempo.count >= 11000 ||
                (tempo.count && at <= [tempo.lastObject[0] doubleValue]))
                return;
            if (beat < 1 || beat > 4 || beat != floor(beat))
                beat = 1;
            [tempo addObject:@[ @(at), @(bpm), @(int(beat)) ]];
        } else if (parent == Part::Track && [tag isEqual:@"POSITION_MARK"]) {
            double n = Number(a[@"Num"], -1), start = Number(a[@"Start"], NAN), type = Number(a[@"Type"]);
            if (n < 0 || n > 7 || n != floor(n) || !std::isfinite(start) || seconds <= 0 ||
                (type != 0 && type != 4))
                return;
            cue[int(n)] = int(std::lround(1000. * fmin(1., fmax(0., start / seconds))));
        } else if (parent == Part::Playlists && [tag isEqual:@"NODE"]) {
            if (hadRoot || ![a[@"Type"] isEqual:@"0"]) {
                failed = YES;
                [parser abortParsing];
                return;
            }
            hadRoot = YES;
            kind = Part::Root;
        } else if ((parent == Part::Root || parent == Part::Folder) && [tag isEqual:@"NODE"]) {
            BOOL folder = [a[@"Type"] isEqual:@"0"];
            if (!folder && ![a[@"Type"] isEqual:@"1"])
                return;
            kind = folder ? Part::Folder : [a[@"KeyType"] isEqual:@"1"] ? Part::ByLocation : Part::ByID;
            keys = [NSMutableArray array];
            if (kind == Part::ByLocation)
                [locationLists addObject:keys];
            [nodes addObject:@{
                @"name" : a[@"Name"] ?: @"",
                @"depth" : @(depth - 4),
                @"folder" : @(folder),
                @"ids" : keys
            }];
        } else if ((parent == Part::ByID || parent == Part::ByLocation) && [tag isEqual:@"TRACK"]) {
            NSString* key = parent == Part::ByLocation ? LocalFile(a[@"Key"]) : a[@"Key"];
            // Keep a placeholder for a missing track so playlist numbers stay
            // faithful to the export, even on disconnected or streaming rows.
            [keys addObject:key ?: @""];
        }
    }
}

- (void)parser:(NSXMLParser*)parser
    didEndElement:(NSString*)tag
     namespaceURI:(NSString*)uri
    qualifiedName:(NSString*)qname {
    if (!depth) {
        failed = YES;
        [parser abortParsing];
        return;
    }
    if (stack[--depth] == Part::Track) {
        for (int k = 0; k < 8; ++k)
            if (cue[k] >= 0)
                [marks addObject:@[ @(k), @(cue[k]) ]];
    }
}

- (NSDictionary*)result {
    if (failed || depth || !hadCollection)
        return nil;
    // Resolve after parsing so PLAYLISTS may precede COLLECTION. Preserve repeats.
    for (NSMutableArray* list in locationLists) {
        for (NSUInteger src = 0; src < list.count; ++src) {
            NSString* key = byPath[list[src]];
            list[src] = key ?: @"";
        }
    }
    return @{@"tracks" : tracks, @"nodes" : nodes, @"skipped" : @(skipped)};
}

@end

NSDictionary* IslandReadXML(NSString* file) {
    NSDictionary* out = nil;
    @autoreleasepool {
        if (!file.length)
            return nil;
        NSDictionary* info = [[NSFileManager defaultManager] attributesOfItemAtPath:file error:nil];
        if (![info.fileType isEqual:NSFileTypeRegular] || info.fileSize > MaxBytes)
            return nil;
        NSData* data = [NSData dataWithContentsOfFile:file options:NSDataReadingUncached error:nil];
        if (!SafeDocument(data))
            return nil;
        NSXMLParser* parser = [[[NSXMLParser alloc] initWithData:data] autorelease];
        IslandXMLReader* reader = [[[IslandXMLReader alloc] init] autorelease];
        parser.shouldResolveExternalEntities = NO;
        parser.externalEntityResolvingPolicy = NSXMLParserResolveExternalEntitiesNever;
        parser.delegate = reader;
        if ([parser parse] && !parser.parserError)
            out = [[reader result] retain];
        parser.delegate = nil;
    }
    return [out autorelease];
}
