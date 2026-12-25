#include "SetupDialogMac.h"

#import <Cocoa/Cocoa.h>

namespace pmon {

namespace {

NSString* text(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }

void show(const StreamCore& core, const std::string& settingsPath) {
    NSAlert* alert = [[NSAlert alloc] init];
    if (!core.running()) {
        alert.alertStyle = NSAlertStyleWarning;
        alert.messageText = @"PocketMonitor could not start";
        alert.informativeText = [NSString stringWithFormat:@"%@\n\nYou can change the port in the settings file:\n%@",
                                                           text(core.lastError()), text(settingsPath)];
        [alert runModal];
        return;
    }

    const auto urls = core.viewerUrls();
    NSMutableString* info = [NSMutableString string];
    if (urls.empty()) {
        alert.messageText = @"No network connection found";
        [info appendString:@"Connect this Mac to the same Wi-Fi as your phone, then open Setup again.\n"];
    } else {
        alert.messageText = @"Open this address on your phone";
        [info appendFormat:@"%@\n\nThe phone must be on the same Wi-Fi as this Mac.\n", text(urls[0])];
        if (urls.size() > 1) {
            [info appendString:@"\nIf that doesn't load, try:\n"];
            for (size_t i = 1; i < urls.size() && i < 4; ++i) [info appendFormat:@"%@\n", text(urls[i])];
        }
        [info appendString:@"\nYou can bookmark it. If the bookmark stops loading, open this window again for the new address.\n"];
    }
    [info appendFormat:@"\nPhones connected: %d\nSettings file: %@", core.clientCount(), text(settingsPath)];
    alert.informativeText = info;

    if (!urls.empty()) [alert addButtonWithTitle:@"Copy Address"];
    [alert addButtonWithTitle:@"Close"].keyEquivalent = @"\033"; // Esc
    if ([alert runModal] == NSAlertFirstButtonReturn && !urls.empty()) {
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard setString:text(urls[0]) forType:NSPasteboardTypeString];
    }
}

} // namespace

void showSetupDialog(const StreamCore& core, const std::string& settingsPath) {
    @autoreleasepool {
        if (NSThread.isMainThread) {
            show(core, settingsPath);
        } else { // AppKit windows only work on the main thread
            dispatch_sync(dispatch_get_main_queue(), ^{ show(core, settingsPath); });
        }
    }
}

} // namespace pmon
