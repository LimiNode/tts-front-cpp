param([string]$Results = '.temp/ordinary-path/results', [int]$Samples = 100)
$ErrorActionPreference = 'Stop'
$OutputEncoding = New-Object System.Text.UTF8Encoding($false)
[Console]::OutputEncoding = $OutputEncoding
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Set-Location $repo
$Results = (Resolve-Path $Results).Path
$process = [Diagnostics.Process]::GetCurrentProcess()
$originalAffinity = $process.ProcessorAffinity
try {
    $process.ProcessorAffinity = [IntPtr]65536
    foreach ($version in @('v026', 'pre027', 'v027')) {
        Write-Host "Fresh-process samples: $version"
        $rows = New-Object 'System.Collections.Generic.List[Object]'
        foreach ($case in @('ru_short/ru','en_short/en','mixed_short/auto','mixed_short/segment')) {
            for ($i = 0; $i -lt $Samples; ++$i) {
                $csv = & "$repo/.build/ordinary-$version/ordinary_latency.exe" cold 1 1 $case
                if ($LASTEXITCODE) { throw "cold process failed: $version / $case" }
                foreach ($row in ($csv | ConvertFrom-Csv)) { $rows.Add($row) }
            }
        }
        $rows | Export-Csv -NoTypeInformation -Encoding utf8 "$Results/$version-cold.csv"
    }
} finally {
    $process.ProcessorAffinity = $originalAffinity
}
Get-ChildItem -LiteralPath $Results -File | Where-Object Name -ne 'SHA256.csv' |
    ForEach-Object { [PSCustomObject]@{File=$_.Name; SHA256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash} } |
    Export-Csv -NoTypeInformation -Encoding utf8 "$Results/SHA256.csv"
