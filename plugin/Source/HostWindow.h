#pragma once
// Les fenêtres que FL donne au plugin. Sur Mac, FL pose l'interface dans une fenêtre intérieure,
// elle-même devant une fenêtre-cadre (barre « localHeart (Master) ») ; toutes deux sont « flottantes »
// (au-dessus des fenêtres normales). Pendant le plein écran de localHeart elles sont vides : on les
// rend invisibles et transparentes aux clics, et la fenêtre plein écran passe au-dessus des fenêtres
// flottantes de FL (Browser…).
namespace lh::host
{
/** nativeView : getPeer()->getNativeHandle() de l'interface du plugin, AVANT de créer la fenêtre plein écran.
    Cache la fenêtre intérieure et la fenêtre-cadre de FL (jamais la grande fenêtre principale de FL).
    Renvoie une poignée qui garde ces fenêtres en vie jusqu'à showWindow (FL peut les fermer entre-temps),
    ou nullptr si rien n'a été caché (Windows). */
void* hideWindow (void* nativeView);
/** Réaffiche les fenêtres cachées par hideWindow et libère la poignée. */
void showWindow (void* handle);
/** La fenêtre plein écran : au-dessus des fenêtres flottantes de FL, cachée quand on passe à une autre app. */
void raiseFullScreenWindow (void* nativeView);
/** Pour les tests : la fenêtre qui contient cette vue est-elle cachée ? Son niveau (0 = normal, 3 = flottant) ? */
bool isHidden (void* nativeView);
int windowLevel (void* nativeView);
bool hidesWhenAppInactive (void* nativeView);
}
