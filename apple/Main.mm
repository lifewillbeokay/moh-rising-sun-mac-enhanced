// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#include "Classic.hpp"

#include <charconv>
#include <stdexcept>
#include <cstdio>

// Use the runtime's NSApplication subclass before presenting a file panel.
@interface Application : NSApplication
- (void)shutdown;
@end

@interface Application (ClassicDisc)
- (void)insertDisc:(NSMenuItem *)sender;
@end

@implementation Application (ClassicDisc)
- (void)insertDisc:(NSMenuItem *)sender {
    NSString *path = sender.representedObject;
    classic::insert_disc(path.fileSystemRepresentation);
}
@end

static bool isEnhanced() {
    return [[NSBundle mainBundle].bundleIdentifier hasSuffix:@".enhanced"];
}
static NSString *appName() { return isEnhanced() ? @"Rising Sun Enhanced" : @"Rising Sun Classic"; }

namespace fs = std::filesystem;
using Paths = std::vector<fs::path>;

// The host can be waiting for up to a second in nextEventMatchingMask.
// Wake that wait after queuing a sample so two probes never share one event.
void classic::wake_for_probe() {
    @autoreleasepool {
        NSEvent *wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                           location:NSZeroPoint
                                      modifierFlags:0
                                          timestamp:0
                                       windowNumber:0
                                            context:nil
                                            subtype:0
                                              data1:0
                                              data2:0];
        [NSApp postEvent:wake atStart:NO];
    }
}

void classic::install_menu(const Paths &discs) {
    // Both editions use the original disc drive menu. Enhanced installs its own settings.
    NSMenu *bar = [NSMenu new];
    NSMenu *app = [[NSMenu alloc] initWithTitle:appName()];
    [bar addItem:[NSMenuItem new]];
    [bar itemAtIndex:0].submenu = app;
    NSMenuItem *quit = [app addItemWithTitle:[@"Quit " stringByAppendingString:appName()]
                                      action:@selector(shutdown)
                               keyEquivalent:@"q"];
    quit.target = NSApp;
    if (discs.size() == 2) {
        NSMenu *drive = [[NSMenu alloc] initWithTitle:@"Disc"];
        [bar addItem:[NSMenuItem new]];
        [bar itemAtIndex:1].submenu = drive;
        for (unsigned i = 0; i < discs.size(); ++i) {
            NSMenuItem *item =
                [drive addItemWithTitle:[NSString stringWithFormat:@"Insert Disc %u", i + 1]
                                 action:@selector(insertDisc:)
                          keyEquivalent:@""];
            item.target = NSApp;
            item.representedObject = [NSString stringWithUTF8String:discs[i].c_str()];
        }
    }
    NSApp.mainMenu = bar;
}

static void alert(const char *message) {
    NSAlert *dialog = [[NSAlert alloc] init];
    dialog.messageText = appName();
    dialog.informativeText = [NSString stringWithUTF8String:message];
    [dialog runModal];
}

static Paths chooseImages() {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = @"Choose your US GameCube Disc 1 and, optionally, Disc 2. Keep the images in "
                    @"place after setup.";
    panel.prompt = @"Use Discs";
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = YES;
    if ([panel runModal] != NSModalResponseOK)
        return {};
    Paths result;
    for (NSURL *item in panel.URLs)
        result.emplace_back(item.fileSystemRepresentation);
    return result;
}

static int launch(int argc, char **argv) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSURL *support =
        [fm URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    NSURL *temp = [fm URLForDirectory:NSItemReplacementDirectory
                             inDomain:NSUserDomainMask
                    appropriateForURL:fm.temporaryDirectory
                               create:YES
                                error:nil];
    if (!temp || !support)
        throw std::runtime_error("Cannot open the application data directory.");
    struct Cleanup {
        NSURL *directory;
        ~Cleanup() { [[NSFileManager defaultManager] removeItemAtURL:directory error:nil]; }
    } cleanup{temp};
    classic::Options options;
    options.temporary = temp.fileSystemRepresentation;
    options.resources = [NSBundle mainBundle].resourceURL.fileSystemRepresentation;
    options.enhanced = isEnhanced();
    options.support = fs::path(support.fileSystemRepresentation) / appName().UTF8String;
    Paths discs;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--smoke" && ++i < argc) {
            std::string_view value(argv[i]);
            auto end = value.data() + value.size();
            auto parsed = std::from_chars(value.data(), end, options.smoke_seconds);
            if (parsed.ec != std::errc() || parsed.ptr != end || options.smoke_seconds == 0)
                throw std::runtime_error("Expected a positive smoke duration in seconds.");
        } else if (arg == "--verify") {
            options.verify_only = true;
        } else if (arg.starts_with("-psn_")) {
            continue;
        } else if (arg.starts_with("-")) {
            throw std::runtime_error(
                "Usage: RisingSun [--verify | --smoke SECONDS] [DISC1 [DISC2]]");
        } else {
            discs.push_back(fs::canonical(argv[i]));
        }
    }
    bool testing = options.smoke_seconds || options.verify_only;
    if (testing) {
        const char *test = std::getenv("RISING_SUN_TEST_DIR");
        options.support = test ? fs::absolute(test) : options.temporary / "Smoke";
        if (discs.empty())
            throw std::runtime_error("For verification, pass Disc 1 and optionally Disc 2.");
    }
    NSUserDefaults *settings = [NSUserDefaults standardUserDefaults];
    bool selecting = discs.empty();
    if (selecting && !([NSEvent modifierFlags] & NSEventModifierFlagOption)) {
        NSArray *saved = [settings stringArrayForKey:@"DiscPaths"];
        if (!saved && options.enhanced)
            saved = [settings persistentDomainForName:@"com.lifewillbeokay.risingsun.classic"][@"DiscPaths"];
        for (NSString *item in saved)
            discs.emplace_back(item.fileSystemRepresentation);
    }
    for (;;) {
        if (discs.empty()) {
            discs = chooseImages();
            if (discs.empty())
                return 0;
        }
        try {
            if (selecting && discs.size() == 2) {
                // Finder can return a multi-selection in either order.
                try {
                    classic::verify(discs[0], 2, options);
                    std::swap(discs[0], discs[1]);
                } catch (const std::runtime_error &) {
                    // The ordered checks below present the actual validation error.
                }
            }
            if (discs.size() > 2)
                throw std::runtime_error("Choose only Disc 1 and Disc 2.");
            for (size_t i = 0; i < discs.size(); ++i)
                classic::verify(discs[i], int(i + 1), options);
            break;
        } catch (const std::exception &error) {
            if (!selecting)
                throw;
            alert(error.what());
            discs.clear();
        }
    }
    if (!testing) {
        NSMutableArray *paths = [NSMutableArray array];
        for (const auto &path : discs)
            [paths addObject:[NSString stringWithUTF8String:path.c_str()]];
        [settings setObject:paths forKey:@"DiscPaths"];
    }
    return options.verify_only ? 0 : classic::run(discs, options);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        [Application sharedApplication];
        try {
            return launch(argc, argv);
        } catch (const std::exception &error) {
            std::fprintf(stderr, "%s: %s\n", appName().UTF8String, error.what());
            if (argc == 1)
                alert(error.what());
            return 1;
        }
    }
}
