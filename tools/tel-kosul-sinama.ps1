# resources/tel-kosul-aktar.ps1 gerçek Jet sürücüsüyle çalışıyor mu? 32 bit PowerShell ile çalıştırılır.
# Uydurma değerlerle iki küçük .mdb kurar: biri yeni sütunlarla, biri onlarsız.
param([string]$Keep = "")   # verilirse yeni sütunlu .mdb oraya Sodick.mdb adıyla da konur
$ErrorActionPreference = "Stop"
$dir = Join-Path $env:TEMP ("telkosul-" + [guid]::NewGuid().ToString())
[void](New-Item -ItemType Directory $dir)
$script = Join-Path $PSScriptRoot "..\resources\tel-kosul-aktar.ps1"
foreach ($full in $true, $false) {
    $mdb = Join-Path $dir "ornek-$full.mdb"
    $cs = "Provider=Microsoft.Jet.OLEDB.4.0;Data Source=$mdb"
    $cat = New-Object -ComObject ADOX.Catalog
    [void]$cat.Create($cs)
    $cat.ActiveConnection.Close()
    $cn = New-Object System.Data.OleDb.OleDbConnection($cs)
    $cn.Open()
    $c1 = ""; $v1 = ""; $c2 = ""; $v2 = ""
    if ($full) { $c1 = ", Angle_Compensation DOUBLE, MC_Dependant_Reals TEXT(255)"; $v1 = ", 0.002, '4 4 6 30 8'"; $c2 = ", MC_Sequence_Strings TEXT(255)"; $v2 = ", '2 ''0.1|002.0'' ''005100'''" }
    foreach ($q in @(
        "CREATE TABLE Machine (Machine_PK LONG, Description_DS TEXT(255))",
        "CREATE TABLE Material (Material_PK LONG, Description_DS TEXT(255))",
        "CREATE TABLE Wire (Wire_PK LONG, Description_DS TEXT(255), Wire_Type LONG, Wire_Diameter DOUBLE)",
        "CREATE TABLE [Sequence] (Sequence_PK LONG, Machine LONG, Tech_Name TEXT(255), Material LONG, Part_Thickness DOUBLE, Wire1 LONG, Number_of_Cuts LONG, Nozzle_Characteristics LONG, Cutting_Characteristics TEXT(255), Surface_Finish TEXT(255), Ra DOUBLE$c2)",
        "CREATE TABLE Cut ([Sequence] LONG, Cut_number LONG, Offset_Value DOUBLE, Offset_Register LONG, Power_Register LONG, Feedrate DOUBLE, MC_Dependant_Ints TEXT(255), MC_Dependant_Strings TEXT(255)$c1)",
        "INSERT INTO Machine VALUES (1, 'VZ')", "INSERT INTO Machine VALUES (2, 'AQ')",
        "INSERT INTO Material VALUES (1, 'Steel')", "INSERT INTO Wire VALUES (1, 'Tel', 1, 0.00025)",
        "INSERT INTO [Sequence] VALUES (7, 1, 'X', 1, 0.02, 1, 1, 1, 'Close', '20 Ry', 2.5$v2)",
        "INSERT INTO [Sequence] VALUES (8, 2, 'X', 1, 0.02, 1, 1, 1, 'Close', '20 Ry', 2.5$v2)",
        "INSERT INTO Cut VALUES (7, 1, 0.00015, 1, 1, 0, '3 0', '1 ''1.0 2.0 3.0'''$v1)",
        "INSERT INTO Cut VALUES (8, 1, 0.00015, 1, 1, 0, '3 0', '1 ''1.0 2.0 3.0'''$v1)")) {
        $cmd = $cn.CreateCommand(); $cmd.CommandText = $q; [void]$cmd.ExecuteNonQuery()
    }
    $cn.Close(); $cn.Dispose()
    [System.Data.OleDb.OleDbConnection]::ReleaseObjectPool()
    if ($full -and $Keep) { [void](New-Item -ItemType Directory -Force (Join-Path $Keep "Sodick\Data")); Copy-Item $mdb (Join-Path $Keep "Sodick\Data\Sodick.mdb") }
    $csv = Join-Path $dir "cikti-$full.csv"
    & $script -Mdb $mdb -Out $csv -Like "%VZ%,%VL%"
    $tail = ";;;"
    if ($full) { $tail = ";0.002;4 4 6 30 8;0.1|002.0" }
    $want = "7;VZ;X;Steel;1;0.25;Tel;20;1;1;Close;20 Ry;2.5;1;0.15;1;1;0;1.0 2.0 3.0;3 0$tail"
    $lines = @(Get-Content -LiteralPath $csv)
    Write-Host $lines[-1]
    if ($lines.Count -ne 3 -or $lines[2] -ne $want) { Write-Host "HATA, beklenen: $want"; exit 1 }
}
Write-Host "Koşul aktarma sınaması tamam"
