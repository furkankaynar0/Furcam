; FurCAM kurulum sihirbazı (Inno Setup 6)
; GitHub Actions şu şekilde derler: iscc /DAppVersion=0.1.1 /DSourceDir=dist\FurCAM /DOutputDir=dist installer\FurCAM.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\FurCAM"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
AppId={{6B0E8C2A-3F4D-4C1B-9E7A-F0C4A1D2B3E5}
AppName=FurCAM
AppVersion={#AppVersion}
AppVerName=FurCAM {#AppVersion}
AppPublisher=FurCAM
DefaultDirName={autopf}\FurCAM
DefaultGroupName=FurCAM
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=FurCAM-Setup-v{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
UninstallDisplayIcon={app}\FurCAM.exe
SetupIconFile=..\resources\furcam.ico
PrivilegesRequiredOverridesAllowed=dialog

[Languages]
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "stlassoc"; Description: "STL dosyalarını FurCAM ile aç"; GroupDescription: "Dosya ilişkilendirme:"; Flags: unchecked
Name: "stepassoc"; Description: "STEP ve IGES dosyalarını FurCAM ile açılabilir yap (Birlikte aç listesine ekler)"; GroupDescription: "Dosya ilişkilendirme:"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\FurCAM"; Filename: "{app}\FurCAM.exe"
Name: "{group}\FurCAM'i kaldır"; Filename: "{uninstallexe}"
Name: "{autodesktop}\FurCAM"; Filename: "{app}\FurCAM.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.stl\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.stl"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stlassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.stl"; ValueType: string; ValueName: ""; ValueData: "STL modeli"; Flags: uninsdeletekey; Tasks: stlassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.stl\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCAM.exe"" ""%1"""; Tasks: stlassoc
Root: HKA; Subkey: "Software\Classes\.step\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.stp\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.igs\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.iges\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.cad"; ValueType: string; ValueName: ""; ValueData: "STEP / IGES modeli"; Flags: uninsdeletekey; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.cad\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCAM.exe"" ""%1"""; Tasks: stepassoc

[Run]
Filename: "{app}\FurCAM.exe"; Description: "{cm:LaunchProgram,FurCAM}"; Flags: nowait postinstall skipifsilent
