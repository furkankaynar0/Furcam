# FurCam: tel erozyon kesme koşulu veritabanını (.mdb, Jet 4.0) düz CSV'ye aktarır.
# 32 bit PowerShell ile çalışmalıdır (Windows'taki Jet OLEDB sürücüsü yalnız 32 bittir):
#   C:\Windows\SysWOW64\WindowsPowerShell\v1.0\powershell.exe -ExecutionPolicy Bypass -File tel-kosul-aktar.ps1 -Mdb X.mdb -Out Y.csv -Like "VZ%"
# Asıl dosyaya dokunmaz: geçici bir kopyasını okur, sonra kopyayı siler.
# Çıktı: her paso bir satır, ';' ile ayrılmış, uzunluklar mm, ilerleme mm/dk.
param(
    [Parameter(Mandatory = $true)][string]$Mdb,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Like = "%"
)
$ErrorActionPreference = "Stop"
$tmp = Join-Path $env:TEMP ("furcam-tel-" + [guid]::NewGuid().ToString() + ".mdb")
$part = $Out + ".part"
$cn = $null; $r = $null; $sw = $null
Copy-Item -LiteralPath $Mdb -Destination $tmp
try {
    $cn = New-Object System.Data.OleDb.OleDbConnection("Provider=Microsoft.Jet.OLEDB.4.0;Data Source=$tmp;Mode=Read")
    $cn.Open()
    $sql = @"
SELECT s.Sequence_PK, m.Description_DS AS MachName, s.Tech_Name, mat.Description_DS AS MatName,
       w.Wire_Type, w.Wire_Diameter, w.Description_DS AS WireName, s.Part_Thickness, s.Number_of_Cuts,
       s.Nozzle_Characteristics, s.Cutting_Characteristics, s.Surface_Finish, s.Ra, __AIC__,
       c.Cut_number, c.Offset_Value, c.Offset_Register, c.Power_Register, c.Feedrate, c.MC_Dependant_Ints, c.MC_Dependant_Strings, __EXTRA__
FROM ((((Cut AS c INNER JOIN [Sequence] AS s ON c.[Sequence] = s.Sequence_PK)
        INNER JOIN Machine AS m ON s.Machine = m.Machine_PK)
        INNER JOIN Material AS mat ON s.Material = mat.Material_PK)
        INNER JOIN Wire AS w ON s.Wire1 = w.Wire_PK)
WHERE __WHERE__
ORDER BY s.Sequence_PK, c.Cut_number
"@
    $cmd = $cn.CreateCommand()
    $cmd.CommandTimeout = 0   # Mitsubishi.mdb 2,3 milyon satır
    # -Like birden çok desen alabilir: "%VZ%,%VL%"
    $pats = @($Like.Split(",") | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne "" })
    if ($pats.Count -eq 0) { $pats = @("%") }
    # Açı telafisi (derece) ve kesim hızı aralığı; sütunları olmayan eski veritabanında boş geçilir
    $extra = "c.Angle_Compensation, c.MC_Dependant_Reals"
    $have = @($cn.GetOleDbSchemaTable([System.Data.OleDb.OleDbSchemaGuid]::Columns, @($null, $null, "Cut", $null)) | ForEach-Object { $_["COLUMN_NAME"] })
    if (-not ($have -contains "Angle_Compensation" -and $have -contains "MC_Dependant_Reals")) { $extra = "NULL AS Angle_Compensation, NULL AS MC_Dependant_Reals" }
    # BSA (QAIC) değerleri Sequence.MC_Sequence_Strings'in ilk parçasında: 2 '0.1250|002.0|..' '005100'
    $aic = "s.MC_Sequence_Strings"
    $haveSeq = @($cn.GetOleDbSchemaTable([System.Data.OleDb.OleDbSchemaGuid]::Columns, @($null, $null, "Sequence", $null)) | ForEach-Object { $_["COLUMN_NAME"] })
    if (-not ($haveSeq -contains "MC_Sequence_Strings")) { $aic = "NULL AS MC_Sequence_Strings" }
    $cmd.CommandText = $sql.Replace("__AIC__", $aic).Replace("__EXTRA__", $extra).Replace("__WHERE__", [string]::Join(" OR ", @($pats | ForEach-Object { "m.Description_DS LIKE ?" })))
    $i = 0
    foreach ($p in $pats) { [void]$cmd.Parameters.AddWithValue("p$i", $p); $i++ }
    $r = $cmd.ExecuteReader()
    $inv = [System.Globalization.CultureInfo]::InvariantCulture
    function Clean($v) { if ($v -is [DBNull] -or $null -eq $v) { return "" }; return ([string]$v).Replace(";", ",").Replace("`r", " ").Replace("`n", " ").Trim() }
    function Mm($v) { if ($v -is [DBNull] -or $null -eq $v) { return "" }; return ([double]$v * 1000.0).ToString("0.######", $inv) }
    function Num($v) { if ($v -is [DBNull] -or $null -eq $v) { return "" }; return ([double]$v).ToString("0.######", $inv) }
    $sw = New-Object System.IO.StreamWriter($part, $false, (New-Object System.Text.UTF8Encoding($false)))
    $sw.WriteLine("FURCAM-TEL-KOSUL;1")
    $sw.WriteLine("seq;machine;tech;material;wire_type;wire_dia_mm;wire;thickness_mm;cuts;nozzle;cutchar;surface;ra;cut_no;offset_mm;h;e;feed_mm_min;cond;ints;a_deg;reals;aic")
    $n = 0
    while ($r.Read()) {
        $cond = Clean $r["MC_Dependant_Strings"]
        $q = $cond.IndexOf("'")
        if ($q -ge 0) { $cond = $cond.Substring($q + 1).Trim("'", " ") } else { $cond = "" }
        $aicv = (Clean $r["MC_Sequence_Strings"]).Split("'")
        $aicv = if ($aicv.Count -gt 1 -and $aicv[1] -match "^[0-9.|]+$") { $aicv[1] } else { "" }
        $dia = [double]$r["Wire_Diameter"]
        if ($dia -lt 0.01) { $dia = $dia * 1000.0 }
        $fields = @(
            (Clean $r["Sequence_PK"]), (Clean $r["MachName"]), (Clean $r["Tech_Name"]), (Clean $r["MatName"]),
            (Clean $r["Wire_Type"]), $dia.ToString("0.###", $inv), (Clean $r["WireName"]), (Mm $r["Part_Thickness"]),
            (Clean $r["Number_of_Cuts"]), (Clean $r["Nozzle_Characteristics"]), (Clean $r["Cutting_Characteristics"]),
            (Clean $r["Surface_Finish"]), (Num $r["Ra"]), (Clean $r["Cut_number"]), (Mm $r["Offset_Value"]),
            (Clean $r["Offset_Register"]), (Clean $r["Power_Register"]), (Mm $r["Feedrate"]), $cond, (Clean $r["MC_Dependant_Ints"]),
            (Num $r["Angle_Compensation"]), (Clean $r["MC_Dependant_Reals"]), $aicv)
        $sw.WriteLine([string]::Join(";", $fields))
        $n++
    }
    $r.Close(); $r = $null
    $sw.Close(); $sw = $null
    $cn.Close(); $cn = $null
    Move-Item -LiteralPath $part -Destination $Out -Force
    Write-Output "OK $n"
} finally {
    if ($r) { $r.Close() }
    if ($sw) { $sw.Close() }
    if ($cn) { $cn.Close(); $cn.Dispose() }
    Remove-Item -LiteralPath $part -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $tmp -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath ([System.IO.Path]::ChangeExtension($tmp, ".ldb")) -ErrorAction SilentlyContinue
}
