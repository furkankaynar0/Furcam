; FurCam kurulum sihirbazı (Inno Setup 6): tek kurulum iki programı birden kurar
;   FurCam Freze (FurCamFreze.exe, proje .fcam) ve FurCam Torna (FurCamTorna.exe, proje .tcam)
; GitHub Actions şu şekilde derler: iscc /DAppVersion=0.41.0 /DSourceDir=dist\FurCAM /DOutputDir=dist installer\FurCAM.iss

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
; AppId eski FurCAM ile aynı: kurulum eski sürümün üzerine güncellenir
AppId={{6B0E8C2A-3F4D-4C1B-9E7A-F0C4A1D2B3E5}
AppName=FurCam
AppVersion={#AppVersion}
AppVerName=FurCam Freze + Torna {#AppVersion}
AppPublisher=FurCAM
DefaultDirName={autopf}\FurCAM
DefaultGroupName=FurCam
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=FurCAM-Setup-v{#AppVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
UninstallDisplayIcon={app}\FurCamFreze.exe
UninstallDisplayName=FurCam (Freze + Torna)
SetupIconFile=..\resources\furcam.ico
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes

[Languages]
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"

[Tasks]
Name: "desktopicon"; Description: "Masaüstüne FurCam Freze ve FurCam Torna kısayolları"; GroupDescription: "{cm:AdditionalIcons}"
Name: "projassoc"; Description: ".fcam dosyalarını FurCam Freze, .tcam dosyalarını FurCam Torna ile aç"; GroupDescription: "Dosya ilişkilendirme:"
Name: "stlassoc"; Description: "STL dosyalarını FurCam Freze ile aç"; GroupDescription: "Dosya ilişkilendirme:"; Flags: unchecked
Name: "stepassoc"; Description: "STEP ve IGES dosyalarını FurCam Freze / FurCam Torna ile açılabilir yap (Birlikte aç listesine ekler)"; GroupDescription: "Dosya ilişkilendirme:"; Flags: unchecked

[InstallDelete]
; Eski tek programlı sürüm (FurCAM.exe) ve kısayolları
Type: files; Name: "{app}\FurCAM.exe"
Type: files; Name: "{app}\FurCAM.pdb"
Type: files; Name: "{group}\FurCAM.lnk"
Type: files; Name: "{group}\FurCAM'i kaldır.lnk"
Type: files; Name: "{autodesktop}\FurCAM.lnk"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\FurCam Freze"; Filename: "{app}\FurCamFreze.exe"
Name: "{group}\FurCam Torna"; Filename: "{app}\FurCamTorna.exe"
Name: "{group}\FurCam'i kaldır"; Filename: "{uninstallexe}"
Name: "{autodesktop}\FurCam Freze"; Filename: "{app}\FurCamFreze.exe"; Tasks: desktopicon
Name: "{autodesktop}\FurCam Torna"; Filename: "{app}\FurCamTorna.exe"; Tasks: desktopicon

[Registry]
; Proje dosyaları
Root: HKA; Subkey: "Software\Classes\.fcam"; ValueType: string; ValueName: ""; ValueData: "FurCam.Freze.Proje"; Flags: uninsdeletevalue; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Freze.Proje"; ValueType: string; ValueName: ""; ValueData: "FurCam Freze projesi"; Flags: uninsdeletekey; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Freze.Proje\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\FurCamFreze.exe,0"; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Freze.Proje\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCamFreze.exe"" ""%1"""; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\.tcam"; ValueType: string; ValueName: ""; ValueData: "FurCam.Torna.Proje"; Flags: uninsdeletevalue; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Torna.Proje"; ValueType: string; ValueName: ""; ValueData: "FurCam Torna projesi"; Flags: uninsdeletekey; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Torna.Proje\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\FurCamTorna.exe,0"; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Torna.Proje\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCamTorna.exe"" ""%1"""; Tasks: projassoc
; STL
Root: HKA; Subkey: "Software\Classes\.stl\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.stl"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stlassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.stl"; ValueType: string; ValueName: ""; ValueData: "STL modeli"; Flags: uninsdeletekey; Tasks: stlassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.stl\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCamFreze.exe"" ""%1"""; Tasks: stlassoc
; STEP / IGES: Birlikte aç listesinde iki program
Root: HKA; Subkey: "Software\Classes\.step\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.stp\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.igs\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.iges\OpenWithProgids"; ValueType: string; ValueName: "FurCAM.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.cad"; ValueType: string; ValueName: ""; ValueData: "STEP / IGES modeli (FurCam Freze)"; Flags: uninsdeletekey; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\FurCAM.cad\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCamFreze.exe"" ""%1"""; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.step\OpenWithProgids"; ValueType: string; ValueName: "FurCam.Torna.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.stp\OpenWithProgids"; ValueType: string; ValueName: "FurCam.Torna.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.igs\OpenWithProgids"; ValueType: string; ValueName: "FurCam.Torna.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\.iges\OpenWithProgids"; ValueType: string; ValueName: "FurCam.Torna.cad"; ValueData: ""; Flags: uninsdeletevalue; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Torna.cad"; ValueType: string; ValueName: ""; ValueData: "STEP / IGES modeli (FurCam Torna)"; Flags: uninsdeletekey; Tasks: stepassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Torna.cad\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCamTorna.exe"" ""%1"""; Tasks: stepassoc

[Run]
Filename: "{app}\FurCamFreze.exe"; Description: "FurCam Freze'yi başlat"; Flags: nowait postinstall skipifsilent
Filename: "{app}\FurCamTorna.exe"; Description: "FurCam Torna'yı başlat"; Flags: nowait postinstall skipifsilent unchecked
