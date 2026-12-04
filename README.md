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

- **Piano roll partagé** : chacun dessine, déplace et efface des notes, et l'autre le voit tout de suite. On voit aussi **la souris de l'autre**, avec son nom.
- **Rack partagé** (1 instrument + 4 effets par piste) : quand quelqu'un charge un plugin ou tourne un bouton, ça arrive chez l'autre.
- **Plugins que tu n'as pas** : le son est calculé chez celui qui les a, puis envoyé à l'autre. Pendant la lecture, il est calé pile sur ton FL, donc **sans latence ressentie**.
- **Présence** : en haut du plugin, tu vois qui est connecté et ce qu'il fait (« Piano roll · Lead », « Plugin Serum · Lead »…).
- **Tu entends chaque note que tu poses**. Sans instrument choisi, c'est le **piano intégré** qui joue (tout le monde l'a, rien à installer).
- **Outils** : crayon, couper, chop (hacher selon la grille), étirer (une note, ou tout le motif en glissant dans le vide), ×2 / ÷2.
- **BPM de session** : un tempo commun pour le salon. Si ton FL n'est pas au même tempo, le plugin te le signale.
- **Scan des plugins façon FL** : les infos sont lues sans charger les plugins (Audio Units et VST3 récents), puis gardées sur le disque.

```
 FL de toi (Mac)                                   FL de ton pote (Windows)
 ┌ localHeart « Lead » ┐                            ┌ localHeart « Lead » ┐
 │ piano roll partagé  │ ◄──── serveur localHeart ──► │ piano roll partagé  │
 │ rack : Serum, Valhalla│     (sur ton Mac + ngrok) │ rack : ⚠ Serum absent │
 └─────────────────────┘                            │  → son rendu chez toi │
                                                    └─────────────────────┘
```

---

## Raccourcis du piano roll

| Action | Comment |
|---|---|
| Poser / déplacer / allonger | Crayon : clic, glisser, bord droit de la note |
| Sélectionner | Outil Sélection (rectangle), Ctrl + glisser, Maj + clic, Ctrl/Cmd + A |
| Copier / couper / coller | Ctrl/Cmd + C / X / V, ou clic droit dans le vide |
| Dupliquer à la suite | Ctrl/Cmd + B (comme FL ; rien de sélectionné = tout le motif, la boucle s'agrandit) ou Ctrl/Cmd + D |
| Effacer | Clic droit (maintenu en glissant : efface tout ce qui est survolé), double-clic, Suppr |
| Piste de contrôle | Sous le piano roll : « Control ▾ » pour choisir vélocité, pan, release, pitch fin, répétition, ou pan / volume / pitch de la piste. Tirer une note vers le haut / bas, balayer pour dessiner une rampe, double-clic = valeur par défaut. Si la note tirée est dans la sélection, toute la sélection bouge. Tirer le bord du haut agrandit la piste |
| Déplacer la sélection | Flèches (Maj + haut/bas = une octave) |
| Zoom | Ctrl/Cmd + molette (horizontal), Alt + molette (hauteur), pincement trackpad, boutons loupe |
| Déplacer la vue | Molette, Maj + molette, Ctrl + clic droit glissé, clic molette glissé |
| Boucle | Glisser dans la règle pour tracer la zone, bouton boucle ou « MOTIF / BOUCLE » pour activer, double-clic pour enlever |

**Pistes** (sous le rack) : toutes les pistes de la room, clique pour passer dessus, « + Nouvelle piste » pour en créer une.
**MIDI partagés** : importe un .mid (ou glisse-le), toute la room le voit ; glisse-le dans le piano roll pour l'ajouter.
**Interface** : couleur des voyants, image d'arrière-plan, grain d'usure, rack à gauche/droite, ordre des outils.

## Rack

Chaque piste a un rack de **jusqu'à 64 plugins** :
- **Instruments** (« + Instrument ») : autant que tu veux, joués **en parallèle** sur les mêmes notes (couches).
- **Effets** (« + Effet ») : autant que tu veux, appliqués **en série** sur l'ensemble, dans l'ordre de la liste.
- Clic sur le nom d'un plugin = le remplacer ; « Ouvrir » = son interface ; « × » = le retirer.
- Le synthé localHeart se superpose aux instruments ; sans instrument ni synthé, c'est le piano intégré qui joue.

## Synthé localHeart

Dans le rack, **+ Instrument** : « Piano intégré » ou « Synthé localHeart » (presets Départ, Basse, Pad, Lead, Pluck).
Quand le synthé joue, 4 potards rapides apparaissent sous l'instrument (Cutoff, Réso, Attaque, Release) ; « Ouvrir » ouvre le Sound Design.

## Sound design (les ailes)

Clique sur les **ailes** à droite des outils : une page « rack modulaire » s'ouvre.

- 13 modules : KEYS (tes notes), VCO, NOISE, LFO, ENV (ADSR), VCF (filtre), VCA, MIXER, TAPE (saturation), DELAY, REVERB, SCOPE, OUTPUT.
- **Câbles** : glisse d'une prise à une autre (sortie orange vers entrée). Glisse depuis une entrée branchée pour reprendre le câble ; clic droit sur une prise pour la débrancher. Plusieurs câbles dans une entrée s'additionnent ; les boucles de feedback sont possibles.
- **Potards** : glisser vers le haut / bas (Maj = précis), double-clic = valeur de départ. Les modules se déplacent par leur en-tête ; clic droit = dupliquer / supprimer.
- 10 appareils « studio » illustrés : **TAPE** (écho à bande, bobines qui tournent), **SEQ-8** (séquenceur 8 pas calé sur FL), **SPECTRA** (bitcrusher), **COMP** (compresseur à vumètre), **XY** (pad : déplace le point rouge), **QUANT** (cale sur une gamme), **FX-467** (chorus / flanger / phaser), **CONSOLE** (4 voies à faders), **AMP** (ampli stéréo à 2 vumètres), **HE-1** (synthé mono complet, joue tes notes sans câble). Preset **Studio** : tout branché d'un coup.
- Le patch **remplace le piano intégré** de la piste (pad ACTIF pour le couper) et il est **partagé avec la room**.

## Rooms

1. **Toi** : ouvre localHeart, mets ton pseudo, clique **Créer une room**. Un code s'affiche (ex. `K7M-2QX`), avec **Copier**.
2. **Ton pote** : ouvre localHeart, colle le code dans **Code de la room**, puis **Rejoindre**.
3. Une room n'existe que tant qu'elle est lancée : quand tout le monde est parti, elle se ferme au bout d'une minute.

### Jouer et écouter ensemble

- **Play fait jouer toutes les pistes en même temps**, calées entre elles. Une seule instance de localHeart suffit dans FL. Si tu en poses plusieurs, chacune sort la piste qu'elle a ouverte (pratique pour les envoyer sur des pistes de mixer différentes).
- **S** (solo) : n'entendre que cette piste. Maj + clic pour en ajouter une. **M** (muet) : la couper. C'est chacun pour soi, ça ne change rien chez l'autre. **Tout jouer** remet tout.
- **LIVE** : tu entends en direct les notes que les autres essaient, ce qu'ils jouent au clavier, et leur lecture quand ton FL est à l'arrêt. S'il te manque le plugin, c'est leur vrai son qui arrive.
- **LOCK IN** : chacun de son côté. Tes modifs restent chez toi et celles des autres attendent. Re-clique pour revenir : tu partages ton travail (tout est réuni) ou tu le jettes. Si vous avez changé la même note, c'est la version de celui qui revient qui gagne.
- **Clic droit sur une piste** : la supprimer pour tout le monde, ou exporter toutes les pistes en MIDI.

### Mettre une piste dans un pattern de FL

FL ne laisse pas un plugin créer des patterns tout seul. Dans FL, choisis un pattern vide, puis **glisse la piste** depuis la liste de localHeart vers FL : ses notes arrivent en MIDI. Pour ne pas l'entendre en double, mets ensuite la piste en muet dans localHeart.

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
| Instrument + 4 effets du rack, leurs boutons, leurs presets (envoyés à la fermeture de la fenêtre du plugin) | Playlist, mixer FL, automations FL |
| Longueur de boucle (1 à 8 mesures) | Plugins natifs FL (Sytrus, FLEX, Fruity…) : ce ne sont pas des fichiers VST, le rack ne peut pas les charger |
| Présence : qui est là, ce qu'il fait, sa souris dans le piano roll | Jouer en live au clavier sur un plugin que tu n'as pas |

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
│   ├── Source/PluginEditor.*    interface, piano roll partagé, présence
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
