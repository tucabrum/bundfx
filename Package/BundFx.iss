; Instalador do BundFx (Inno Setup 6). Gerado pelo package.ps1:
;   ISCC.exe /DAppVersion=0.10.0 /DBuildDir=C:\...\build\timbre Package\BundFx.iss
; Instala o app em Arquivos de Programas, o plugin VST3 (opcional) na pasta padrao de VST3,
; atalhos e desinstalador. Presets, IRs, capturas e gravacoes (Documentos\BundFx) nunca sao apagados.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef BuildDir
  #define BuildDir GetEnv("USERPROFILE") + "\dev\build\timbre"
#endif

[Setup]
AppId={{6F1B9C3E-4D2A-4B7E-9A51-2B0D7E8C4F31}
AppName=BundFx
AppVersion={#AppVersion}
AppVerName=BundFx {#AppVersion}
AppPublisher=BundFx
DefaultDirName={autopf}\BundFx
DefaultGroupName=BundFx
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=BundFx-{#AppVersion}-Setup
SetupIconFile={#BuildDir}\BundFx_artefacts\JuceLibraryCode\icon.ico
UninstallDisplayIcon={app}\BundFx.exe
UninstallDisplayName=BundFx {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; atualizar por cima: fecha o BundFx aberto e reabre no fim
CloseApplications=yes
RestartApplications=no
VersionInfoVersion={#AppVersion}
VersionInfoProductName=BundFx
; duplo clique num pacote de presets (.bundfxpack) abre no BundFx
ChangesAssociations=yes

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "App + plugin VST3"
Name: "app"; Description: "Somente o app"
Name: "custom"; Description: "Personalizada"; Flags: iscustom

[Components]
Name: "app"; Description: "BundFx (app para tocar ao vivo)"; Types: full app custom; Flags: fixed
Name: "vst3"; Description: "Plugin VST3 (para usar numa DAW: Reaper, Cubase, Studio One...)"; Types: full

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#BuildDir}\BundFx_artefacts\Release\BundFx.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#BuildDir}\BundFxPlugin_artefacts\Release\VST3\BundFx.vst3\*"; DestDir: "{commoncf64}\VST3\BundFx.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs; Excludes: "desktop.ini"
Source: "Guia BundFx.html"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "LEIA-ME.txt"; DestDir: "{app}"; Components: app; Flags: ignoreversion

[Icons]
Name: "{group}\BundFx"; Filename: "{app}\BundFx.exe"
Name: "{group}\Guia do BundFx"; Filename: "{app}\Guia BundFx.html"
Name: "{group}\Desinstalar o BundFx"; Filename: "{uninstallexe}"
Name: "{autodesktop}\BundFx"; Filename: "{app}\BundFx.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.bundfxpack"; ValueType: string; ValueName: ""; ValueData: "BundFx.PresetPack"; Flags: uninsdeletevalue; Components: app
Root: HKA; Subkey: "Software\Classes\.bundfx"; ValueType: string; ValueName: ""; ValueData: "BundFx.Preset"; Flags: uninsdeletevalue; Components: app
Root: HKA; Subkey: "Software\Classes\BundFx.PresetPack"; ValueType: string; ValueName: ""; ValueData: "BundFx preset pack"; Flags: uninsdeletekey; Components: app
Root: HKA; Subkey: "Software\Classes\BundFx.PresetPack\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\BundFx.exe,0"; Components: app
Root: HKA; Subkey: "Software\Classes\BundFx.PresetPack\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\BundFx.exe"" ""%1"""; Components: app
Root: HKA; Subkey: "Software\Classes\BundFx.Preset"; ValueType: string; ValueName: ""; ValueData: "BundFx preset"; Flags: uninsdeletekey; Components: app
Root: HKA; Subkey: "Software\Classes\BundFx.Preset\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\BundFx.exe,0"; Components: app
Root: HKA; Subkey: "Software\Classes\BundFx.Preset\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\BundFx.exe"" ""%1"""; Components: app

[Run]
Filename: "{app}\Guia BundFx.html"; Description: "Abrir o guia"; Flags: postinstall shellexec skipifsilent unchecked
Filename: "{app}\BundFx.exe"; Description: "{cm:LaunchProgram,BundFx}"; Flags: nowait postinstall skipifsilent
