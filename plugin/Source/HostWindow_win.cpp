#include "HostWindow.h"
// Windows : la fenêtre plein écran passe devant celle de FL quand on clique dedans ; rien à cacher.
namespace lh::host
{
void* hideWindow (void*) { return nullptr; }
void showWindow (void*) {}
bool isHidden (void*) { return false; }
}
