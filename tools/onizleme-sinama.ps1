# Kurulumu sessizce yapar, örnek dosyalar üretir ve küçük resimlerini Windows'tan (Gezgin'in kullandığı arayüzle) ister.
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'

$p = Start-Process (Resolve-Path $Setup) -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/ALLUSERS' -PassThru
if (-not $p.WaitForExit(300000)) { $p.Kill(); throw 'Kurulum zaman aşımı' }
if ($p.ExitCode -ne 0) { throw "Kurulum çıkış kodu $($p.ExitCode)" }
$app = Join-Path $env:ProgramFiles 'FurCAM'
if (-not (Test-Path "$app\FurCamOnizleme.dll")) { throw 'FurCamOnizleme.dll kurulmadı' }

New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$work = Join-Path $env:TEMP 'önizleme ğüşı'
New-Item -ItemType Directory -Force $work | Out-Null

function Invoke-App([string]$exe, [string[]]$arguments) {
    $q = Start-Process (Join-Path $app $exe) -ArgumentList $arguments -PassThru
    if (-not $q.WaitForExit(180000)) { $q.Kill(); throw "$exe zaman aşımı" }
}
Invoke-App 'FurCamFreze.exe' @('--demo-features', '--save', "`"$work\kalıp.fcam`"", '--shot', "`"$work\f.png`"", '3')
Invoke-App 'FurCamTorna.exe' @('--lathe-demo', '--save', "`"$work\mil.tcam`"", '--shot', "`"$work\t.png`"", '1')
$dxf = "0`nSECTION`n2`nENTITIES`n0`nCIRCLE`n8`n0`n10`n50`n20`n30`n40`n15`n"
$pts = @(@(0, 0, 100, 0), @(100, 0, 100, 60), @(100, 60, 0, 60), @(0, 60, 0, 0))
foreach ($l in $pts) { $dxf += "0`nLINE`n8`n0`n10`n$($l[0])`n20`n$($l[1])`n11`n$($l[2])`n21`n$($l[3])`n" }
Set-Content -Path "$work\plaka.dxf" -Value ($dxf + "0`nENDSEC`n0`nEOF") -Encoding ascii
Copy-Item "$PSScriptRoot\..\tests\data\onizleme.step" "$work\parça.STEP"

Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class Thumb {
  [ComImport, Guid("bcc18b79-ba16-442f-80c4-8a59c30c463b"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IShellItemImageFactory { [PreserveSig] int GetImage(long size, int flags, out IntPtr hbm); }
  [DllImport("shell32", CharSet = CharSet.Unicode, PreserveSig = false)]
  static extern void SHCreateItemFromParsingName(string path, IntPtr bc, [In] ref Guid iid, [MarshalAs(UnmanagedType.Interface)] out IShellItemImageFactory item);
  // SIIGBF_THUMBNAILONLY (8): önizleme yoksa simgeye düşmez, hata verir
  public static int Get(string path, int size, out IntPtr h) {
    var iid = new Guid("bcc18b79-ba16-442f-80c4-8a59c30c463b");
    SHCreateItemFromParsingName(path, IntPtr.Zero, ref iid, out var f);
    return f.GetImage(((long)size << 32) | (uint)size, 8, out h);
  }
}
'@
Add-Type -AssemblyName System.Drawing
$fail = 0
foreach ($name in 'kalıp.fcam', 'mil.tcam', 'plaka.dxf', 'parça.STEP') {
    $file = Join-Path $work $name
    $h = [IntPtr]::Zero
    $hr = if (Test-Path $file) { [Thumb]::Get($file, 256, [ref]$h) } else { -1 }
    if ($hr -eq 0) {
        $img = [System.Drawing.Image]::FromHbitmap($h)
        $img.Save((Join-Path $OutDir "$([IO.Path]::GetExtension($name).TrimStart('.')).png"), [System.Drawing.Imaging.ImageFormat]::Png)
        # Resim günlükten de incelenebilsin (küçük kopya, base64 PNG)
        $small = [System.Drawing.Bitmap]::new($img, 128, 128)
        $ms = [IO.MemoryStream]::new()
        $small.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        Write-Host "PNG $name $([Convert]::ToBase64String($ms.ToArray()))"
        $small.Dispose()
        $img.Dispose()
    }
    Write-Host ("{0}: 0x{1:X8}" -f $name, $hr)
    if ($hr -ne 0) { $fail++ }
}
if ($fail) { Write-Host "$fail dosyada önizleme alınamadı"; exit 1 }
exit 0
