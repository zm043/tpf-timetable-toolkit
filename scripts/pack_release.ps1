param(
    [string]$Version = "",

    [string]$BaseUrl = "https://dl.6352653.xyz",

    [string]$Notes = "",
    [string]$BuildDir = "$PSScriptRoot\..\build",
    [string]$OutDir = "$PSScriptRoot\..\release_out",
    [string]$QtBinDir = "C:\Qt\6.11.1\msvc2022_64\bin"
)

$ErrorActionPreference = "Stop"

# Auto-detect version from CMakeLists.txt if not provided
if ([string]::IsNullOrWhiteSpace($Version)) {
    $cmakeFile = Join-Path $PSScriptRoot "..\CMakeLists.txt"
    if (Test-Path $cmakeFile) {
        $cmakeText = Get-Content -Path $cmakeFile -Raw -Encoding UTF8
        if ($cmakeText -match 'project\s*\(\s*tpf_timetable_toolkit\s+VERSION\s+([0-9]+\.[0-9]+(?:\.[0-9]+)?)') {
            $Version = $Matches[1]
            Write-Host "Auto-detected version from CMakeLists.txt: $Version"
        }
    }
    if ([string]::IsNullOrWhiteSpace($Version)) {
        throw "未能自动读取版本号，请通过 -Version 显式指定（例如 -Version 0.1.0）。"
    }
}

# Auto-extract release notes for $Version from CHANGELOG.md if -Notes not provided
if ([string]::IsNullOrWhiteSpace($Notes)) {
    $changelogFile = Join-Path $PSScriptRoot "..\CHANGELOG.md"
    if (Test-Path $changelogFile) {
        $lines = Get-Content -Path $changelogFile -Encoding UTF8
        $escapedVer = [regex]::Escape($Version)
        $startIdx = -1
        $endIdx = $lines.Count
        for ($i = 0; $i -lt $lines.Count; $i++) {
            $ln = $lines[$i].Trim()
            if ($startIdx -lt 0) {
                if ($ln -match "^##\s+v?$escapedVer(\s|\(|$)") {
                    $startIdx = $i + 1
                }
            } elseif ($ln -match "^##\s+") {
                $endIdx = $i
                break
            }
        }
        if ($startIdx -ge 0 -and $startIdx -lt $endIdx) {
            $Notes = (($lines[$startIdx..($endIdx - 1)]) -join "`n").Trim()
            Write-Host "Auto-extracted release notes for v$Version from CHANGELOG.md."
        }
    }
    if ([string]::IsNullOrWhiteSpace($Notes)) {
        $Notes = "常规更新与问题修复 / General updates and bug fixes"
    }
}

$exePath = Join-Path $BuildDir "tpf_timetable_toolkit.exe"
$updaterPath = Join-Path $BuildDir "tpft_updater.exe"
if (-not (Test-Path $exePath)) {
    throw "找不到主程序：$exePath，请先编译 Release 版本。"
}
if (-not (Test-Path $updaterPath)) {
    throw "找不到独立更新器：$updaterPath，请先编译 Release 版本。"
}

New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

$stageDir = Join-Path $OutDir "stage_win64"
if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
New-Item -ItemType Directory -Path $stageDir -Force | Out-Null

Copy-Item $exePath $stageDir -Force
Copy-Item $updaterPath $stageDir -Force

$windeployqt = Join-Path $QtBinDir "windeployqt.exe"
if (Test-Path $windeployqt) {
    Write-Host "[1/3] Running windeployqt..."
    & $windeployqt --release --no-translations --no-compiler-runtime (Join-Path $stageDir "tpf_timetable_toolkit.exe")
    if ($LASTEXITCODE -ne 0) { throw "windeployqt 执行失败 (exit=$LASTEXITCODE)" }
} else {
    Write-Warning "未找到 $windeployqt，将仅打包 exe（若目标目录已含 Qt DLL 可忽略）。"
}

$zipName = "tpft-$Version-win64.zip"
$zipPath = Join-Path $OutDir $zipName
if (Test-Path $zipPath) { Remove-Item $zipPath -Force }

Write-Host "[2/3] Compressing $zipName..."
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath -CompressionLevel Optimal

$sha256 = (Get-FileHash -Path $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
$sizeBytes = (Get-Item $zipPath).Length
$cleanBase = $BaseUrl.TrimEnd("/")

$manifest = [ordered]@{
    version     = $Version
    releaseDate = (Get-Date).ToString("yyyy-MM-dd")
    notes       = $Notes
    page        = ""
    windows     = [ordered]@{
        url    = "$cleanBase/$zipName"
        sha256 = $sha256
        size   = $sizeBytes
    }
}

$manifestPath = Join-Path $OutDir "latest.json"
$jsonText = $manifest | ConvertTo-Json -Depth 4
[System.IO.File]::WriteAllText($manifestPath, $jsonText, [System.Text.UTF8Encoding]::new($false))

Remove-Item $stageDir -Recurse -Force

Write-Host "[3/3] Done!"
Write-Host "  Version  : $Version"
Write-Host "  ZIP      : $zipPath ($([math]::Round($sizeBytes / 1MB, 2)) MB)"
Write-Host "  SHA-256  : $sha256"
Write-Host "  Manifest : $manifestPath"
Write-Host "  URL      : $cleanBase/latest.json"
Write-Host ""
Write-Host "下一步：将 $zipName 和 latest.json 拖入 Cloudflare R2 的 tpft 存储桶。"
Write-Host "提示：上传后请在 latest.json 属性中将 Cache-Control 设为 no-cache。"
