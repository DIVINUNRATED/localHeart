#pragma once
// La fenêtre que FL donne au plugin : pendant le plein écran de localHeart, elle est vide (l'interface est
// partie dans la fenêtre plein écran). On la rend invisible et « transparente » aux clics : sinon FL la fait
// passer devant au moindre clic, et la fermer détruirait le plugin en plein écran.
namespace lh::host
{
/** nativeView : getPeer()->getNativeHandle() de l'interface du plugin.
    Renvoie une poignée sur la fenêtre cachée (gardée en vie jusqu'à showWindow), ou nullptr si
    rien n'a été caché (plugin ancré dans la fenêtre principale de FL, ou Windows). */
void* hideWindow (void* nativeView);
/** Réaffiche la fenêtre cachée par hideWindow et libère la poignée (sans danger si FL l'a fermée entre-temps). */
void showWindow (void* handle);
/** Pour les tests : la fenêtre qui contient cette vue est-elle cachée ? */
bool isHidden (void* nativeView);
}
