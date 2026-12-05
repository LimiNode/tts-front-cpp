param(
    [string]$Results = '.temp/ordinary-path/results',
    [int]$Samples = 500,
    [int]$Rounds = 3,
    [switch]$Build,
    [switch]$Onnx,
    [string]$OrtRoot = '.temp/onnxruntime-win-x64-1.30.0',
    [string]$Bundle = '.temp/silero-native-assets-fullcall'
)
$ErrorActionPreference = 'Stop'
$OutputEncoding = New-Object System.Text.UTF8Encoding($false)
[Console]::OutputEncoding = $OutputEncoding
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Set-Location $repo
$versions = @(
    @{Name='v026'; Source='.temp/ordinary-path/v026'; Sha='45c259d6ece497e3033b0e306235fc67976ce49f'},
    @{Name='pre027'; Source='.temp/ordinary-path/pre027'; Sha='8950219c7981e5854a8f5b73218d82985d22ae65'},
    @{Name='v027'; Source='.'; Sha='6e3b100737e36b48761f2ea85eabb7524b7e4d1c'}
)
New-Item -ItemType Directory -Force $Results | Out-Null
$Results = (Resolve-Path $Results).Path
$suffix = if ($Onnx) { '-onnx' } else { '' }
function Invoke-Checked($Program, $Arguments, $OutputPath) {
    & $Program @Arguments | Out-File -Encoding utf8 -LiteralPath $OutputPath
    if ($LASTEXITCODE) { throw "$Program failed ($LASTEXITCODE): $Arguments" }
}
foreach ($version in $versions) {
    $buildDir = ".build/ordinary-$($version.Name)$suffix"
    if ($Build) {
        $actual = & git -C $version.Source rev-parse HEAD
        & git -C $version.Source diff --quiet $version.Sha -- src CMakeLists.txt cmake
        if ($LASTEXITCODE) { throw "Wrong production tree for $($version.Name): $actual" }
        $arguments = @('-S', $PSScriptRoot, '-B', $buildDir, '-G', 'Ninja',
                       '-DCMAKE_BUILD_TYPE=Release', "-DTTS_FRONT_SOURCE_ROOT=$((Resolve-Path $version.Source).Path)")
        if ($Onnx) {
            $arguments += @('-DTTS_FRONT_ENABLE_ONNX_STRESS=ON', "-DTTS_FRONT_ONNX_RUNTIME_ROOT=$((Resolve-Path $OrtRoot).Path)")
        }
        Invoke-Checked cmake $arguments "$Results/configure-$($version.Name)$suffix.log"
        Invoke-Checked cmake @('--build', $buildDir, '-j', '8') "$Results/build-$($version.Name)$suffix.log"
    }
    if ($Onnx) {
        foreach ($dll in @('onnxruntime.dll', 'onnxruntime_providers_shared.dll')) {
            Copy-Item -LiteralPath (Join-Path $OrtRoot "lib/$dll") -Destination $buildDir
        }
    }
    Invoke-Checked "$repo/$buildDir/ordinary_allocations.exe" @('selfcheck') "$Results/selfcheck-$($version.Name)$suffix.log"
}
$metadata = @{
    Date=(Get-Date).ToUniversalTime().ToString('o'); Versions=$versions; Samples=$Samples; Rounds=$Rounds
    Cpus=@(Get-CimInstance Win32_Processor | Select-Object Name,NumberOfCores,NumberOfLogicalProcessors)
    OS=@(Get-CimInstance Win32_OperatingSystem | Select-Object Caption,Version)
    Compiler=(& c++ --version | Out-String); Affinity='logical CPU 16 (also ORT, configured with one intra/inter-op thread)'
    Harness=(Get-FileHash -Algorithm SHA256 "$PSScriptRoot/ordinary_path.cpp").Hash
    Workloads=(Get-FileHash -Algorithm SHA256 "$PSScriptRoot/workloads.hpp").Hash
}
$metadata | ConvertTo-Json -Depth 6 | Out-File -Encoding utf8 "$Results/metadata$suffix.json"
$process = [Diagnostics.Process]::GetCurrentProcess()
$originalAffinity = $process.ProcessorAffinity
try {
    $process.ProcessorAffinity = [IntPtr]65536
    for ($round = 0; $round -lt $Rounds; ++$round) {
        # Rotate version order between rounds; shuffle cases identically within a round.
        for ($offset = 0; $offset -lt $versions.Count; ++$offset) {
            $version = $versions[($round + $offset) % $versions.Count]
            $prefix = "$Results/$($version.Name)-r$round"
            $exe = "$repo/.build/ordinary-$($version.Name)$suffix/ordinary_latency.exe"
            Write-Host "Measuring $($version.Name), round $round$suffix"
            if ($Onnx) {
                Invoke-Checked $exe @('backend', $Samples, ($round + 17), 'all', "$prefix-onnx-raw.csv", (Resolve-Path $Bundle).Path) "$prefix-onnx.csv"
            } else {
                Invoke-Checked $exe @('calls', $Samples, ($round + 17), 'all', "$prefix-raw.csv") "$prefix-calls.csv"
                if ($round -eq 0) {
                    Invoke-Checked $exe @('outputs') "$Results/$($version.Name)-outputs.csv"
                    Invoke-Checked $exe @('kernels', $Samples, 1, 'all', "$prefix-kernel-raw.csv") "$prefix-kernels.csv"
                    $allocator = "$repo/.build/ordinary-$($version.Name)/ordinary_allocations.exe"
                    Invoke-Checked $allocator @('calls', 10, 1) "$prefix-allocations.csv"
                    Invoke-Checked $allocator @('kernels', 10, 1) "$prefix-kernel-allocations.csv"
                }
                foreach ($case in @('ru_short/ru','en_short/en','mixed_short/auto','mixed_short/segment')) {
                    $name = $case.Replace('/', '-')
                    Invoke-Checked $exe @('cold', 1, 1, $case) "$prefix-cold-$name.csv"
                }
            }
        }
    }
} finally {
    $process.ProcessorAffinity = $originalAffinity
}
Get-ChildItem -LiteralPath $Results -File | Where-Object Name -ne 'SHA256.csv' |
    ForEach-Object { [PSCustomObject]@{File=$_.Name; SHA256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash} } |
    Export-Csv -NoTypeInformation -Encoding utf8 "$Results/SHA256.csv"
