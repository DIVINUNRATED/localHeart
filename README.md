# localHeart ♥ — prototype v0.1

Bosser à plusieurs sur les mêmes pistes, chacun dans son FL Studio, en direct.

## Installer sur Windows

1. Télécharge **[localHeart-Setup.exe](https://github.com/DIVINUNRATED/localHeart/releases/latest/download/localHeart-Setup.exe)**. Pas besoin du bouton vert *Code* : il ne donne que le code source.
2. Ferme FL Studio, puis lance le fichier. Si Windows affiche « Windows a protégé votre ordinateur » (l'installateur n'est pas signé) : **Informations complémentaires**, puis **Exécuter quand même**.
3. Ouvre FL : *Options → Manage plugins → Find more plugins*.
4. Ajoute **localHeart** dans le Channel Rack, comme un instrument.
5. Colle le code de la room, puis **Rejoindre**.

## Mises à jour

À partir de la v0.3.20, **le plugin se met à jour tout seul** (Windows et Mac). Il télécharge la nouvelle version en arrière-plan, l'indique en bas de la fenêtre, et l'installe quand tu fermes FL. Sous Windows, il faut cliquer sur **OK** puis accepter la demande d'autorisation.

- Pour couper ou remettre : **Réglages**, en haut à droite du plugin.
- Tu as une version plus ancienne ? Installe la nouvelle une dernière fois avec le lien ci-dessus.

## Ce que ça fait

- **Un mini-studio façon FL, partagé** : barre du haut (Fichier, transport, BPM, métronome, pattern, compteur, mode PAT / SONG), **Browser**, **Channel rack** avec séquenceur pas à pas, **Piano roll**, **Playlist**, **Mixer**, fenêtre **Instrument** et **Paramètres**. Chaque fenêtre se déplace, se redimensionne et se ferme ; la disposition est gardée.
- **Patterns** : autant que tu veux (`+`, menu du nom, molette sur le nom). Ils n'ont **pas de limite de longueur** : un pattern dure jusqu'à sa dernière note, arrondi à la mesure.
- **Playlist** : glisse un pattern de la liste vers une piste pour poser un clip. Les clips montrent les notes du pattern. Mode **SONG** = la playlist joue ; mode **PAT** = le pattern en cours tourne en boucle.
- **Tout est partagé** : notes, patterns, playlist, couleurs des pistes, rack, BPM. On voit **la souris de l'autre**, avec son nom.
- **Plugins que tu n'as pas** : le son est calculé chez celui qui les a, puis envoyé à l'autre, en mode PAT comme en mode SONG. Pendant la lecture, il est calé sur ta lecture, donc **sans latence ressentie**.
- **Lecture sans FL** : si FL est à l'arrêt, Play / Espace fait jouer localHeart tout seul (au BPM de la room).
- **Annuler / rétablir** (Ctrl/Cmd + Z, Ctrl/Cmd + Y) pour les notes, les clips et les patterns.
- **Projets `.lh4`** : Fichier → Enregistrer / Ouvrir / Récents. Le fichier garde les pistes, les notes, les patterns, la playlist et l'état des plugins. Il manque un plugin à l'ouverture ? localHeart te le dit et le son arrive de chez l'autre s'il l'a. Glisse un `.lh4` sur localHeart pour l'ouvrir, un `.mid` pour en faire un nouveau pattern.
- **Mixer** (F9) : Master + jusqu'à 99 inserts (bouton **+**), chacun avec nom, couleur, fader, pan, mute, solo, VU-mètre (crêtes, voyant de saturation) et **16 emplacements d'effets** (10 affichés, « + 6 emplacements »). Chaque effet : actif / contourné, wet / dry, ordre changé en le glissant, fenêtre, presets (.lhfx), programmes du plugin, remplacer, retirer. **Routage** : choisis un insert, puis clique la flèche sous un autre pour l'y envoyer (niveau en glissant, clic droit = entrée **sidechain**). Les boucles sont refusées. Dans le channel rack, la case à droite du nom choisit l'insert de la piste (plusieurs pistes peuvent aller au même insert). Tout est partagé et annulable.
- **Effets localHeart** (tout le monde les a) : Égaliseur, Compresseur (avec sidechain), Limiteur, Reverb, Delay (calé sur le tempo), Filtre, Chorus, Saturation, Gain et stéréo, et l'instrument **LH Sampler**.
- **Browser** (Alt + F8, à gauche) : Projet en cours, Favoris, Plugins, Instruments, Effets, Samples, Drumkits, Audio, MIDI, Presets, Projets, + recherche. Par défaut il parcourt `Documents/localHeart`, les Packs de FL Studio, Musique et Téléchargements ; **+** ajoute un dossier. Clic sur un son = l'écouter. **Glisser** : instrument ou son → Channel rack (nouvelle piste ; un son lâché sur une piste sampler remplace son sample), effet ou preset → emplacement du Mixer, morceau (MP3, WAV long) → Playlist (clip audio avec sa forme d'onde), pattern → Playlist, MIDI → Piano roll, `.lh4` → localHeart. Le double-clic fait le même choix tout seul. Les fichiers du Finder / de l'Explorateur se lâchent aussi directement.
- **Samples partagés** : un son ajouté par quelqu'un est envoyé au serveur, puis aux autres (même ceux qui arrivent plus tard). Un projet `.lh4` enregistre ses samples dans un dossier « nom - samples » à côté.
- **Paramètres** (roue dentée) : thèmes, **toutes les couleurs** une par une, image de fond, grain, dispositions de fenêtres enregistrées, disposition au démarrage, serveur, mises à jour.

```
 FL de toi (Mac)                                   FL de ton pote (Windows)
 ┌ localHeart ─────────┐                            ┌ localHeart ─────────┐
 │ patterns, playlist  │ ◄──── serveur localHeart ──► │ patterns, playlist  │
 │ rack : Serum, Valhalla│     (sur ton Mac + ngrok) │ rack : ⚠ Serum absent │
 └─────────────────────┘                            │  → son rendu chez toi │
                                                    └─────────────────────┘
```

---

## Raccourcis

**Partout**

| Action | Raccourci |
|---|---|
| Lecture / stop | Espace (même avec le curseur dans le BPM : la valeur est prise, puis ça joue) |
| Enregistrer le micro | R (ouvre la fenêtre REC et arme l'enregistrement), puis Espace |
| Annuler / rétablir | Ctrl/Cmd + Z, Ctrl/Cmd + Y (ou Ctrl/Cmd + Maj + Z) |
| Nouveau / ouvrir / enregistrer / enregistrer sous | Ctrl/Cmd + N / O / S / Maj + S |
| Playlist / Channel rack / Piano roll / Instrument / Mixer | F5 / F6 / F7 / F8 / F9 |
| Browser | Alt/Option + F8 |
| Grille (snap) on / off | Alt/Option + N |

**Piano roll**

| Action | Comment |
|---|---|
| Poser / déplacer / allonger | Crayon : clic, glisser, bord droit de la note |
| Sélectionner | Outil Sélection, Ctrl + glisser, Maj + clic, Ctrl/Cmd + A |
| Copier / couper / coller | Ctrl/Cmd + C / X / V |
| Dupliquer à la suite | Ctrl/Cmd + B (rien de sélectionné = tout le pattern) |
| Effacer | Clic droit (maintenu en glissant : efface tout ce qui est survolé), Suppr |
| Quantifier | Ctrl/Cmd + Q |
| Arpégiateur / Aléatoire / Strum / Niveaux | Alt/Option + A / R / S / X (aperçu en direct, puis Appliquer) |
| Accords, transposer, gamme | Menu « OUTILS ▾ », bouton de gamme (les notes posées se calent sur la gamme) |
| Zoom | Page haut / bas, Ctrl/Cmd + molette, pincement trackpad |
| Règle | Clic = tête de lecture (même après la fin du pattern), glisser = boucle, double-clic = enlever la boucle, molette = défiler, clic droit glissé = déplacer la vue |
| Piste de contrôle | « Control ▾ » : vélocité, pan, release, pitch fin, répétition, ou pan / volume / pitch de la piste. Tirer une note, balayer pour une rampe, double-clic = défaut |

**Playlist** : P crayon, B pinceau, C couper, D effacer, E sélection · clic droit = effacer un clip, Maj + clic droit = menu du clip · Ctrl + glisser = sélection, Maj + glisser = copie · Ctrl/Cmd + A / C / X / V / B, Suppr · Page haut / bas = zoom · double-clic sur un clip = ouvrir son pattern.

**Channel rack** : clic sur un pas = l'allumer / l'éteindre (glisser pour en peindre plusieurs) · voyant = muet, clic droit sur le voyant = solo · clic droit sur le nom = piano roll, instrument, renommer, couleur, supprimer · glisser le nom vers FL = le pattern en MIDI.

**Mixer** : clic sur le nom = choisir l'insert (ses effets s'affichent à droite), double-clic = renommer, glisser = déplacer, clic droit = couleur, routage, supprimer · fader et pan : glisser (Maj = précis), double-clic = 0 dB / centre · flèche sous une tranche = envoyer l'insert choisi vers elle · emplacement d'effet : clic = choisir ou ouvrir l'effet, glisser = changer l'ordre, clic droit = presets, remplacer, retirer.

> « Sélectionner avec le clic droit » n'est pas repris : dans localHeart, le clic droit **efface** (comme dans FL). La sélection se fait avec Ctrl + glisser ou l'outil Sélection.

## Rack

Chaque piste a un rack de **jusqu'à 64 plugins** :
- **Instruments** (« + Instrument ») : autant que tu veux, joués **en parallèle** sur les mêmes notes (couches).
- **Effets** (« + Effet ») : autant que tu veux, appliqués **en série** sur l'ensemble, dans l'ordre de la liste.
- Clic sur le nom d'un plugin = le remplacer ; « Ouvrir » = son interface ; « × » = le retirer.
- Sans instrument, c'est le piano intégré qui joue.

## Rooms

1. **Toi** : ouvre localHeart, mets ton pseudo, clique **Créer une room**. Un code s'affiche (ex. `K7M-2QX`), avec **Copier**.
2. **Ton pote** : ouvre localHeart, colle le code dans **Code de la room**, puis **Rejoindre**.
3. Une room n'existe que tant qu'elle est lancée : quand tout le monde est parti, elle se ferme au bout d'une minute.

### Jouer et écouter ensemble

- **Play fait jouer toutes les pistes en même temps**, calées entre elles. Une seule instance de localHeart suffit dans FL. Si tu en poses plusieurs, chacune sort la piste qu'elle a ouverte (pratique pour les envoyer sur des pistes de mixer différentes).
- Dans le Channel rack, le **voyant** coupe une piste (muet) et le **clic droit** sur le voyant la met en **solo**. C'est chacun pour soi, ça ne change rien chez l'autre. **Tout jouer** (clic droit sur le nom) remet tout.
- **LIVE** : tu entends en direct les notes que les autres essaient, ce qu'ils jouent au clavier, et leur lecture quand ton FL est à l'arrêt. S'il te manque le plugin, c'est leur vrai son qui arrive.
- **LOCK IN** : chacun de son côté. Tes modifs restent chez toi et celles des autres attendent. Re-clique pour revenir : tu partages ton travail (tout est réuni) ou tu le jettes. Si vous avez changé la même note, c'est la version de celui qui revient qui gagne.
- **Clic droit sur le nom d'une piste** : la renommer, changer sa couleur, la supprimer pour tout le monde. **Fichier → Exporter MIDI** : le pattern ou tout le morceau.

### Enregistrer sa voix

1. Touche **R** (ou le bouton REC) : la fenêtre **REC : MICRO** s'ouvre, le micro aussi, et REC est armé.
2. **Espace** : ça joue et ça enregistre. **Espace** encore : la prise se pose toute seule dans la playlist, calée sur le morceau, et REC s'éteint.
3. **M'entendre** : ton retour. Par défaut, il va du micro à la sortie de la même carte son sans passer par FL (« Direct ») ; la fenêtre affiche le retard réel. **Par FL** : avec les effets de l'insert choisi, un peu plus tard.

- Un micro branché sur une seule entrée s'entend au milieu, pas d'un seul côté.
- Mets un casque : avec des enceintes, le micro reprend leur son. Si ça siffle (larsen), le retour se coupe tout seul.
- Retour encore trop tardif ? Baisse le tampon de la carte son : *Options → Audio settings* dans FL, **128 échantillons**. Pour un retour à 0 ms, allume **Direct Monitor** sur ta carte si elle en a un, et décoche **M'entendre**.

### Réseau

- Le bas de la fenêtre affiche l'aller-retour avec le serveur, en ms. Tes propres gestes sont immédiats : le réseau ne retarde que ce que les autres voient.
- Le plugin reconnaît un serveur qui tourne sur le même ordinateur et lui parle en direct, sans passer par Internet.

### Tempo et FL Studio

Rien à régler : localHeart suit la lecture, la position et le tempo de FL. Un tempo changé dans FL va à toute la room. FL ne laisse aucun plugin changer **son** tempo : si la room en a un autre, **FL 130** s'affiche sous le BPM ; clique dessus pour prendre celui de FL, ou tape celui de la room dans FL.

*Facultatif* : Paramètres → FL STUDIO → **Lien avancé par script** recopie aussi le tempo, les patterns et les pas dans le projet FL. C'est le seul cas où FL demande un réglage MIDI.

### Mettre une piste dans un pattern de FL

FL ne laisse pas un plugin créer des patterns tout seul. Dans FL, choisis un pattern vide, puis **glisse le nom de la piste** depuis le Channel rack de localHeart (ou la poignée **MIDI → FL** du piano roll) vers FL : les notes du pattern en cours arrivent en MIDI. Pour ne pas l'entendre en double, mets ensuite la piste en muet dans localHeart.

Le serveur (lancé avec `lancer-serveur.command`) doit tourner sur ton Mac. Son adresse est déjà réglée dans le plugin (bouton **Serveur** pour la changer).

## Tester aujourd'hui

### 1. Toi (Mac) : lancer le serveur

Double-clique **`lancer-serveur.command`** et **laisse la fenêtre ouverte** pendant toute la session. L'adresse est déjà réglée dans le plugin.

### 2. Toi (Mac) : ouvrir le plugin dans FL

Le plugin est **déjà installé** sur ton Mac (VST3 + AU).

1. Dans FL : *Options → Manage plugins → Find more plugins*, pour que FL voie **localHeart**.
2. Ajoute **localHeart** dans le Channel Rack, comme un instrument.
3. Mets ton pseudo, clique **Créer une room** et envoie le code à ton pote.
4. Clique **Scanner mes plugins**, une seule fois. Ça peut prendre quelques minutes. *Sauvegarde ton projet avant* : un plugin mal fichu peut faire planter le scan.

### 3. Ton pote (Windows) : installer le plugin

Voir [Installer sur Windows](#installer-sur-windows), puis il entre le code de la room.

### 4. Bosser ensemble

- **Même nom de piste = même piste.** Si tu nommes ta piste `Lead` (champ *Piste*) et que ton pote met aussi `Lead`, vous éditez la même chose. Pour faire plusieurs pistes, ajoutez plusieurs localHeart avec des noms différents (`Lead`, `Basse`, `Drums`…).
- **Rack** : *+ Choisir…* pour charger un plugin, **Ouvrir** pour voir son interface, **X** pour le retirer.
- **Piano roll** :
  - clic pour créer une note,
  - glisser pour la déplacer,
  - tirer le bord droit pour changer sa longueur,
  - clic droit ou double-clic pour l'effacer.
- **Couleurs** : chaque note a la couleur de celui qui l'a posée.
- **Lecture** : mets FL en mode **SONG** et appuie sur Play. *En mode PATTERN, FL fait boucler la lecture sur la longueur du pattern, donc une boucle de 4 mesures ne jouerait que sa 1re mesure.*

---

## Ce qui est synchronisé / ce qui ne l'est pas (v0.1)

| Synchronisé en direct | Pas (encore) synchronisé |
|---|---|
| Notes du piano roll **localHeart** | Notes du piano roll de FL : elles jouent l'instrument du rack, mais chez toi uniquement |
| Instruments + effets du rack, leurs boutons, leurs presets (envoyés tout de suite) | Mixer FL, automations FL |
| Mixer localHeart : inserts, faders, pan, mute, envois, sidechain, effets et leurs réglages (le solo reste à toi) | Entrées / sorties audio séparées (multi-sorties vers le mixer de FL) |
| Samples (sampler, clips audio), envoyés par le serveur | Un effet du mixer que tu n'as pas : il est contourné chez toi (les effets localHeart, eux, sont partout) |
| Patterns (sans limite de longueur), playlist, couleurs des pistes | Plugins natifs FL (Sytrus, FLEX, Fruity…) : ce ne sont pas des fichiers VST, le rack ne peut pas les charger |
| Présence : qui est là, ce qu'il fait, sa souris dans toutes les fenêtres | Jouer en live au clavier sur un plugin que tu n'as pas |

**Comment marche le son des plugins manquants :** celui qui a les plugins calcule la boucle complète de la piste en arrière-plan, sur des copies de ses plugins, donc sans gêner ce qu'il entend. Il l'envoie (environ 400 Ko par 2 secondes de boucle). Chez l'autre, la boucle est jouée calée sur sa propre lecture FL. Après chaque modif, le nouveau son arrive en moins d'une seconde.

**Autres limites connues :**
- En cas de conflit (deux personnes qui touchent la même note au même instant), c'est le serveur qui tranche : tout le monde finit avec la même version.
- Les modifs faites hors ligne sont remplacées par la version du salon à la reconnexion.
- Pas de mot de passe : quiconque a l'adresse + le nom du salon peut entrer. Choisis un nom de salon peu évident.
- Le serveur garde l'état des salons dans `server/data/`, donc tout est retrouvé si tu le relances.

---

## Structure

```
localHeart/
├── lancer-serveur.command   ← serveur + tunnel en 1 double-clic (Mac)
├── server/server.js         ← serveur de session (Node.js)
├── plugin/                  ← le plugin (C++ / JUCE 8, VST3 + AU)
│   ├── Source/Session.*         connexion, état partagé, résolution des conflits
│   ├── Source/PluginProcessor.* rack de plugins, lecture des notes, son distant
│   ├── Source/PluginEditor.*    fenêtre principale, menu Fichier, raccourcis
│   ├── Source/Bars.*            barre du haut (transport, patterns) et barre de la room
│   ├── Source/ChannelRack.*     channel rack et séquenceur pas à pas
│   ├── Source/Playlist.*        playlist (clips de patterns, clips audio)
│   ├── Source/MixModel.h, SessionMix.cpp, MixerEngine.*, MixerView.*  mixer partagé (modèle, son, fenêtre)
│   ├── Source/BuiltinFx.*       effets et sampler localHeart
│   ├── Source/SampleStore.*     samples partagés (cache, envoi, décodage)
│   ├── Source/BrowserIndex.*, BrowserView.*  Browser (fichiers rangés, glisser-déposer)
│   ├── Source/PianoRoll.*       piano roll partagé, piste Control
│   ├── Source/NoteTools.h       quantifier, arpégiateur, strum, aléatoire, gammes
│   ├── Source/SettingsPanel.*   paramètres (couleurs, fenêtres, serveur)
│   ├── Source/LoopRenderer.*    rendu de la boucle pour les autres
│   ├── Source/WebSocketClient_* réseau (macOS : NSURLSession, Windows : WinHTTP)
│   ├── Tests/lhtest.cpp         banc de test sans FL (2 « faux » participants)
│   └── build-windows.bat
└── .github/workflows/build.yml  ← compilation automatique Mac + Windows
```

### Recompiler sur Mac

```bash
cmake -S plugin -B ~/localHeart-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ~/localHeart-build --target localHeart_VST3 localHeart_AU
```

Le plugin est copié automatiquement dans `~/Library/Audio/Plug-Ins`.
