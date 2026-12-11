#import <Cocoa/Cocoa.h>
#include "HostWindow.h"

namespace lh::host
{
void* hideWindow (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    if (view == nil) return nullptr;
    NSWindow* w = [view window];
    if (w == nil) return nullptr;
    // Seulement la fenêtre du plugin (l'interface + la barre de titre de FL), jamais la fenêtre
    // principale de FL quand le plugin y est ancré : elle est bien plus grande que l'interface
    const NSRect f = [w frame], v = [view frame];
    if (f.size.width > v.size.width + 160.0 || f.size.height > v.size.height + 200.0) return nullptr;
    [w retain];                         // FL peut fermer et libérer la fenêtre pendant le plein écran
    [w setAlphaValue: 0.0];
    [w setIgnoresMouseEvents: YES];
    return (void*) w;
}

void showWindow (void* handle)
{
    if (handle == nullptr) return;
    auto* w = (NSWindow*) handle;
    [w setIgnoresMouseEvents: NO];
    [w setAlphaValue: 1.0];
    [w release];
}

bool isHidden (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    return view != nil && [view window] != nil && [[view window] alphaValue] < 0.01;
}
}
