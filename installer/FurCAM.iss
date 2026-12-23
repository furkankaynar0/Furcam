; FurCam kurulum sihirbazı (Inno Setup 6): tek kurulum, tek kısayol (FurCam.exe = başlangıç ekranı).
;   Başlangıç ekranından Freze (FurCamFreze.exe, .fcam), Torna (FurCamTorna.exe, .tcam) veya
;   Tel Erozyon (FurCamTel.exe, DXF/DWG) açılır.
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
AppVerName=FurCam {#AppVersion}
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
UninstallDisplayIcon={app}\FurCam.exe
UninstallDisplayName=FurCam (Freze, Torna, Tel Erozyon)
SetupIconFile=..\resources\furcam.ico
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes

[Languages]
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"

[Tasks]
Name: "desktopicon"; Description: "Masaüstüne FurCam kısayolu"; GroupDescription: "{cm:AdditionalIcons}"
Name: "projassoc"; Description: ".fcam, .tcam ve .telcam projelerini FurCam ile aç"; GroupDescription: "Dosya ilişkilendirme:"
Name: "stlassoc"; Description: "STL dosyalarını FurCam Freze ile aç"; GroupDescription: "Dosya ilişkilendirme:"; Flags: unchecked
Name: "stepassoc"; Description: "STEP ve IGES dosyalarını FurCam Freze / FurCam Torna ile açılabilir yap (Birlikte aç listesine ekler)"; GroupDescription: "Dosya ilişkilendirme:"; Flags: unchecked

[InstallDelete]
; Eski tek programlı sürüm (FurCAM.exe) ve kısayolları
Type: files; Name: "{app}\FurCAM.exe"
Type: files; Name: "{app}\FurCAM.pdb"
Type: files; Name: "{group}\FurCAM.lnk"
Type: files; Name: "{group}\FurCAM'i kaldır.lnk"
Type: files; Name: "{autodesktop}\FurCAM.lnk"
; v0.58'den önceki iki ayrı kısayol: artık tek FurCam kısayolu var
Type: files; Name: "{group}\FurCam Freze.lnk"
Type: files; Name: "{group}\FurCam Torna.lnk"
Type: files; Name: "{autodesktop}\FurCam Freze.lnk"
Type: files; Name: "{autodesktop}\FurCam Torna.lnk"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\FurCam"; Filename: "{app}\FurCam.exe"
Name: "{group}\FurCam'i kaldır"; Filename: "{uninstallexe}"
Name: "{autodesktop}\FurCam"; Filename: "{app}\FurCam.exe"; Tasks: desktopicon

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
Root: HKA; Subkey: "Software\Classes\.telcam"; ValueType: string; ValueName: ""; ValueData: "FurCam.Tel.Proje"; Flags: uninsdeletevalue; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Tel.Proje"; ValueType: string; ValueName: ""; ValueData: "FurCam Tel Erozyon projesi"; Flags: uninsdeletekey; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Tel.Proje\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\FurCamTel.exe,0"; Tasks: projassoc
Root: HKA; Subkey: "Software\Classes\FurCam.Tel.Proje\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\FurCamTel.exe"" ""%1"""; Tasks: projassoc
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
; Parça önizleme resmi (masaüstü ve Gezgin): CLSID src/shell/ThumbnailProvider.cpp ile aynı olmalı
Root: HKA; Subkey: "Software\Classes\CLSID\{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; ValueType: string; ValueName: ""; ValueData: "FurCam parça önizlemesi"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\CLSID\{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}\InprocServer32"; ValueType: string; ValueName: ""; ValueData: "{app}\FurCamOnizleme.dll"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\CLSID\{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\.fcam\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\.tcam\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\.telcam\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
; STEP / IGES / DXF: yalnız başka program (ör. SolidWorks) önizleme sağlamıyorsa kullanılır
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.step\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.stp\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.igs\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.iges\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.dxf\ShellEx\{{E357FCCD-A995-4576-B01F-234630154E96}"; ValueType: string; ValueName: ""; ValueData: "{{7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}"; Flags: uninsdeletekey

[Run]
Filename: "{app}\FurCam.exe"; Description: "FurCam'i başlat"; Flags: nowait postinstall skipifsilent
; Program içinden güncelleme (/GUNCELLE=1): kurulum bitince FurCam yeniden açılır
Filename: "{app}\FurCam.exe"; Flags: nowait runasoriginaluser; Check: FromUpdate

[Code]
function FromUpdate: Boolean;
begin
  Result := ExpandConstant('{param:GUNCELLE|0}') = '1';
end;
