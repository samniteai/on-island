// Standalone adapter for run.py. Always pass the test home to the production
// code, even though the runner also sets HOME and CFFIXED_USER_HOME.
#include "IslandLibrary.h"
#include "IslandAudio.h"
#import <Foundation/Foundation.h>
#include <cassert>
#include <cstdio>

static NSDictionary* Index(NSString* dir) {
    NSData* data = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"crate.json"]];
    return data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
}

int main(int argc, char** argv) {
    assert(argc >= 3 && argv[1][0] == '/');
    @autoreleasepool {
        const std::string home(argv[1]), dir = home + "/Index";
        if (std::string(argv[2]) == "--find") {
            const auto path = IslandLibrary::FindXML(home);
            printf("%s", path.c_str());
            return 0;
        }
        NSString* folder = [NSString stringWithUTF8String:dir.c_str()];
        const auto d = IslandLibrary::Detect(home);
        NSMutableArray* results = [NSMutableArray array];
        // Neither an old catalog nor detection alone should arm a deck.
        for (NSString* key in Index(folder)[@"songs"])
            assert(IslandLibrary::Track(dir, key.UTF8String).empty());
        for (int i = 2; i < argc; ++i)
            @autoreleasepool {
                NSDictionary* before = Index(folder);
                const std::string choice(argv[i]);
                auto source = IslandLibrary::Source::Rekordbox;
                if (choice == "--general")
                    source = IslandLibrary::Source::Local;
                else if (choice == "--retired")
                    source = static_cast<IslandLibrary::Source>(1);
                else if (choice == "--demo")
                    source = IslandLibrary::Source::Demo;
                auto s = IslandLibrary::Scan(dir, home, source == IslandLibrary::Source::Rekordbox ? choice : "",
                                             source);
                NSDictionary* catalog = Index(folder);
                if (!s.updated)
                    assert((!before && !catalog) || [catalog isEqual:before]);
                NSMutableArray* decoded = [NSMutableArray array];
                for (NSString* key in catalog[@"lists"][0][@"ids"]) {
                    auto json = IslandLibrary::Track(dir, key.UTF8String);
                    if (json.empty()) {
                        assert(!s.updated);
                        continue;
                    }
                    assert(!s.invalidated);
                    NSData* bytes = [NSData dataWithBytes:json.data() length:json.size()];
                    NSDictionary* song = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
                    std::vector<int16_t> samples;
                    std::vector<uint8_t> waveform;
                    assert(IslandAudio::Decode([song[@"localFile"] UTF8String], samples, waveform));
                    assert(samples.size() == 2 * 44100 * 8 && !waveform.empty());
                    [decoded addObject:song];
                }
                [results addObject:@{
                    @"message" : [NSString stringWithUTF8String:s.message.c_str()],
                    @"updated" : @(s.updated),
                    @"invalidated" : @(s.invalidated),
                    @"decoded" : decoded
                }];
            }
        NSDictionary* output =
            @{@"rekordbox" : @(d.rekordbox),
              @"xml" : @(d.xml),
              @"analysis" : @(d.analysis),
              @"scans" : results};
        NSData* data = [NSJSONSerialization dataWithJSONObject:output options:0 error:nil];
        assert(data.length && fwrite(data.bytes, 1, data.length, stdout) == data.length);
    }
}
