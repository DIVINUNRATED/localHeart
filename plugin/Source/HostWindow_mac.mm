#import <Cocoa/Cocoa.h>
#include "HostWindow.h"

namespace lh::host
{
void setWindowHidden (void* nativeView, bool hidden)
{
    auto* view = (NSView*) nativeView;
    if (view == nil) return;
    NSWindow* w = [view window];
    if (w == nil) return;
    if (hidden)
    {
        // Jamais la fenêtre principale de FL (plugin ancré dans FL) : seulement la petite fenêtre du plugin
        if (w == [NSApp mainWindow] && [w parentWindow] == nil && ! [w isKindOfClass: [NSPanel class]]) return;
        const NSRect f = [w frame];
        const NSRect s = [[w screen] frame];
        if (f.size.width * f.size.height > 0.8 * s.size.width * s.size.height) return;
    }
    [w setAlphaValue: hidden ? 0.0 : 1.0];
    [w setIgnoresMouseEvents: hidden ? YES : NO];
}
}
