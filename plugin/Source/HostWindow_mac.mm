#import <Cocoa/Cocoa.h>
#include "HostWindow.h"

namespace lh::host
{
void* hideWindow (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    if (view == nil || [view window] == nil) return nullptr;
    NSWindow* inner = [view window];
    const NSRect vs = [inner convertRectToScreen: [view convertRect: [view bounds] toView: nil]];   // l'interface, à l'écran

    // Une fenêtre « du plugin » : elle contient l'interface et n'est guère plus grande
    // (la barre de titre de FL en plus) ; la fenêtre principale de FL, bien plus grande, n'en est pas une
    // (au moins 90 % de l'interface dessus : un cadre légèrement décalé par le système compte aussi)
    auto isPluginWindow = [&] (NSWindow* w)
    {
        const NSRect f = [w frame];
        const NSRect common = NSIntersectionRect (f, vs);
        return common.size.width * common.size.height >= 0.9 * vs.size.width * vs.size.height
            && f.size.width <= vs.size.width + 160.0 && f.size.height <= vs.size.height + 200.0;
    };
    NSMutableArray* found = [NSMutableArray array];
    if (isPluginWindow (inner)) [found addObject: inner];
    for (NSWindow* p = [inner parentWindow]; p != nil; p = [p parentWindow])
        if (isPluginWindow (p) && ! [found containsObject: p]) [found addObject: p];
    for (NSWindow* w in [NSApp windows])                         // la fenêtre-cadre de FL n'est pas toujours « parente »
        if ([w isVisible] && [w alphaValue] > 0.01 && isPluginWindow (w) && ! [found containsObject: w]) [found addObject: w];
    if ([found count] == 0) return nullptr;

    NSMutableArray* alphas = [NSMutableArray array];
    for (NSWindow* w in found)
    {
        [alphas addObject: [NSNumber numberWithDouble: [w alphaValue]]];
        [w setAlphaValue: 0.0];
        [w setIgnoresMouseEvents: YES];
    }
    return (void*) [[NSArray alloc] initWithObjects: found, alphas, nil];    // retenu : les fenêtres restent en vie
}

void showWindow (void* handle)
{
    if (handle == nullptr) return;
    auto* pair = (NSArray*) handle;
    NSArray* windows = [pair objectAtIndex: 0];
    NSArray* alphas = [pair objectAtIndex: 1];
    for (NSUInteger i = 0; i < [windows count]; ++i)
    {
        NSWindow* w = [windows objectAtIndex: i];
        [w setIgnoresMouseEvents: NO];
        [w setAlphaValue: [[alphas objectAtIndex: i] doubleValue]];
    }
    [pair release];
}

void raiseFullScreenWindow (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    NSWindow* w = view != nil ? [view window] : nil;
    if (w == nil) return;
    [w setLevel: NSFloatingWindowLevel];          // comme les fenêtres de FL : la plus récente passe devant
    [w setHidesOnDeactivate: YES];                // une autre app au premier plan : le plein écran s'efface
    [w orderFrontRegardless];
}

bool isHidden (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    return view != nil && [view window] != nil && [[view window] alphaValue] < 0.01;
}

int windowLevel (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    return view != nil && [view window] != nil ? (int) [[view window] level] : -1;
}

bool hidesWhenAppInactive (void* nativeView)
{
    auto* view = (NSView*) nativeView;
    return view != nil && [view window] != nil && [[view window] hidesOnDeactivate];
}
}
