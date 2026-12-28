// Uninstall OA FT MAUSB: asks, runs uninstall.sh from its own bundle with the administrator password (macOS's own dialog), says how it went.
#import <AppKit/AppKit.h>

static NSModalResponse ask(NSString* title, NSString* text, NSArray<NSString*>* buttons) {
    NSAlert* a = [NSAlert new]; a.messageText = title; a.informativeText = text; for (NSString* b in buttons) [a addButtonWithTitle:b];
    [NSApp activateIgnoringOtherApps:YES]; return [a runModal];
}

int main(int argc, const char** argv) {
    @autoreleasepool {
        [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSString* script = [NSBundle.mainBundle pathForResource:@"uninstall" ofType:@"sh"];
        if (argc > 1 && !strcmp(argv[1], "--check")) return script ? 0 : 1;                    // for the build: starts, and has its script
        if (ask(@"Remove OA FT MAUSB?", @"Removes the driver, the MIDI driver and the panel. Settings are kept. Sound stops for a few seconds.", @[@"Uninstall", @"Cancel"]) != NSAlertFirstButtonReturn) return 0;
        NSDictionary* error = nil;
        NSString* quoted = [[script stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"] stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
        NSAppleScript* s = [[NSAppleScript alloc] initWithSource:[NSString stringWithFormat:@"do shell script quoted form of \"%@\" with administrator privileges", quoted]];
        const bool ok = [s executeAndReturnError:&error] != nil;
        if (ok) ask(@"OA FT MAUSB was removed", @"", @[@"OK"]);
        else if ([error[NSAppleScriptErrorNumber] intValue] != -128) ask(@"Not everything was removed", error[NSAppleScriptErrorMessage] ?: @"", @[@"OK"]);      // -128: cancelled
        return ok ? 0 : 1;
    }
}
