; Installateur Windows de localHeart (Inno Setup 6)
; Compilé automatiquement par GitHub Actions : voir .github/workflows/build.yml

#define AppVersion GetEnv("LH_VERSION")
#if AppVersion == ""
  #define AppVersion "0.3.0"
#endif

[Setup]
AppId={{6C2B7E4A-3F1D-4B8E-9A52-1D7C0E6F4A11}
AppName=localHeart
AppVersion={#AppVersion}
AppVerName=localHeart {#AppVersion}
AppPublisher=localHeart
AppPublisherURL=https://github.com/DIVINUNRATED/localHeart
DefaultDirName={commoncf64}\VST3\localHeart.vst3
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=..\..\dist
OutputBaseFilename=localHeart-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
UninstallDisplayName=localHeart (plugin VST3)

[Languages]
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"

[Messages]
fr.WelcomeLabel2=Ce programme va installer le plugin localHeart (VST3) pour FL Studio.%n%nFerme FL Studio avant de continuer.
fr.FinishedLabel=localHeart est installé.%n%nDans FL Studio : Options > Manage plugins > Find more plugins, puis ajoute localHeart dans le Channel Rack.

[Files]
Source: "..\..\build\localHeart_artefacts\Release\VST3\localHeart.vst3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
; Attend la fermeture de FL puis lance l'installateur de la version suivante (mise à jour automatique)
Source: "..\..\build\Release\localHeart-update.exe"; DestDir: "{app}\Contents\Resources"; Flags: ignoreversion
