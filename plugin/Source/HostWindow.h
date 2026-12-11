#pragma once
// La fenêtre que FL donne au plugin (pendant le plein écran de localHeart, on la rend invisible
// et « transparente » aux clics : sinon FL la fait passer devant le plein écran au moindre clic).
namespace lh::host
{
/** nativeView : getPeer()->getNativeHandle() de l'interface du plugin */
void setWindowHidden (void* nativeView, bool hidden);
}
