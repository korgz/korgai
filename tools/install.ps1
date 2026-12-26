# Installs KorgAI into a Beyond All Reason installation (Windows).
# Run Install.bat, or: powershell -ExecutionPolicy Bypass -File install.ps1
param(
    [string]$BarRoot = "",
    [string]$Engine = ""
)

$ErrorActionPreference = "Stop"
$Short = "KorgAI"
$Version = ""
$Here = $PSScriptRoot
if (-not $Here) { $Here = Split-Path -Parent $MyInvocation.MyCommand.Path }
if (-not $Here) { $Here = (Get-Location).Path }
$Payload = $null

function Get-PayloadVersion([string]$aiInfoPath) {
    $dirName = Split-Path -Leaf (Split-Path -Parent $aiInfoPath)
    if ($dirName -match '^[0-9]+(\.[0-9]+)+$') { return $dirName }
    try {
        $txt = Get-Content -LiteralPath $aiInfoPath -Raw -ErrorAction Stop
        if ($txt -match 'KorgAI v([0-9]+(?:\.[0-9]+)+)') { return $Matches[1] }
        if ($txt -match "value\s*=\s*'([0-9]+(?:\.[0-9]+)+)'") { return $Matches[1] }
    } catch {}
    return $dirName
}

function Find-AIInfoFiles([string]$dir, [int]$depth) {
    $results = @()
    $hit = Join-Path $dir "AIInfo.lua"
    if (Test-Path -LiteralPath $hit -PathType Leaf) { $results += $hit }
    if ($depth -le 0) { return $results }
    try {
        $subs = @(Get-ChildItem -LiteralPath $dir -Directory -ErrorAction SilentlyContinue)
        foreach ($s in $subs) {
            $results += Find-AIInfoFiles $s.FullName ($depth - 1)
        }
    } catch {}
    return $results
}

function Select-BestPayload([string[]]$infoFiles) {
    $best = $null
    foreach ($f in $infoFiles) {
        if (-not $f) { continue }
        $payloadDir = Split-Path -Parent $f
        if (-not (Test-Path -LiteralPath (Join-Path $payloadDir "SkirmishAI.dll") -PathType Leaf)) {
            continue
        }
        $v = Get-PayloadVersion $f
        $better = ($null -eq $best)
        if (-not $better) {
            try {
                if ([version]$v -gt [version]$best.Version) { $better = $true }
            } catch {}
        }
        if ($better) {
            $best = [pscustomobject]@{ Version = $v; Payload = $payloadDir }
        }
    }
    return $best
}

# Discover the payload with its version from the extracted archive (or dist/
# when run from the source repo). Looking recursively also tolerates a zip
# that was extracted into an extra wrapper folder, or Install.bat being run
# from inside the already-installed KorgAI directory.
$directFiles = @()
foreach ($root in @($Here, (Join-Path $Here "KorgAI"), (Join-Path $Here "dist\KorgAI"))) {
    if (-not (Test-Path -LiteralPath $root -PathType Container)) { continue }
    $directFiles += Find-AIInfoFiles $root 2
}
$best = Select-BestPayload $directFiles
if (-not $best) {
    $allFiles = @()
    $parentDir = Split-Path -Parent $Here
    foreach ($root in @($Here, $parentDir)) {
        if ($root -and (Test-Path -LiteralPath $root -PathType Container)) {
            $allFiles += Find-AIInfoFiles $root 4
        }
    }
    $best = Select-BestPayload $allFiles
}
if ($best) {
    $Version = $best.Version
    $Payload = $best.Payload
}
if (-not $Payload) {
    Write-Host ""
    Write-Host "  INSTALL FAILED: KorgAI payload (KorgAI\<version>\AIInfo.lua + SkirmishAI.dll) is missing." -ForegroundColor Red
    Write-Host "  Installer folder: $Here"
    Write-Host "  Expected payload: $Here\KorgAI\<version>\AIInfo.lua"
    Write-Host "  Extract the WHOLE zip first (do not run Install.bat from inside the zip preview),"
    Write-Host "  then run Install.bat from the extracted korgai-v<version> folder."
    try {
        $items = @(Get-ChildItem -LiteralPath $Here -ErrorAction SilentlyContinue | Select-Object -First 12)
        if ($items.Count -gt 0) {
            Write-Host "  Found here:"
            foreach ($it in $items) { Write-Host ("    " + $it.Name) }
        }
    } catch {}
    exit 1
}

function Say($msg) { Write-Host "  $msg" }
function Fail($msg) { Write-Host ""; Write-Host "  INSTALL FAILED: $msg" -ForegroundColor Red; exit 1 }

if (-not (Test-Path -LiteralPath (Join-Path $Payload "AIInfo.lua"))) {
    Fail "KorgAI files are missing. Extract the whole zip and run Install.bat again."
}

function Resolve-BarDataPath([string]$p) {
    if (-not $p) { return $null }
    $p = $p.Trim().Trim([char]'"')
    if (-not $p) { return $null }
    if (-not (Test-Path -LiteralPath $p -PathType Container)) { return $null }
    $full = (Resolve-Path -LiteralPath $p).Path.TrimEnd([char[]]@('\', '/'))
    # The data folder itself.
    if (Test-Path -LiteralPath (Join-Path $full "engine") -PathType Container) { return $full }
    # The BAR install root (contains data\engine).
    $sub = Join-Path $full "data"
    if (Test-Path -LiteralPath (Join-Path $sub "engine") -PathType Container) { return $sub }
    # A path deeper inside the install (engine, AI\Skirmish, etc).
    $cur = $full
    for ($i = 0; $i -lt 7 -and $cur; $i++) {
        if (Test-Path -LiteralPath (Join-Path $cur "engine") -PathType Container) { return $cur }
        $parent = Split-Path -Parent $cur
        if (-not $parent -or $parent -eq $cur) { break }
        $cur = $parent
    }
    return $null
}

function Find-BarDataPath {
    $candidates = @()
    if ($env:LOCALAPPDATA) { $candidates += (Join-Path $env:LOCALAPPDATA "Programs\Beyond-All-Reason") }
    if ($env:ProgramFiles) { $candidates += (Join-Path $env:ProgramFiles "Beyond-All-Reason") }
    if (${env:ProgramFiles(x86)}) { $candidates += (Join-Path ${env:ProgramFiles(x86)} "Beyond-All-Reason") }
    $drives = @()
    try {
        $drives = @(Get-PSDrive -PSProvider FileSystem -ErrorAction SilentlyContinue |
            ForEach-Object { $_.Root })
    } catch { $drives = @() }
    if ($drives.Count -eq 0 -and $env:SystemDrive) {
        $drives = @($env:SystemDrive + "\")
    }
    foreach ($dr in $drives) {
        if (-not $dr) { continue }
        $root = $dr.TrimEnd([char]'\') + "\"
        $candidates += (Join-Path $root "Games\Beyond-All-Reason")
        $candidates += (Join-Path $root "Beyond-All-Reason")
        $candidates += (Join-Path $root "Program Files\Beyond-All-Reason")
        $games = Join-Path $root "Games"
        if (Test-Path -LiteralPath $games -PathType Container) {
            try {
                Get-ChildItem -LiteralPath $games -Directory -ErrorAction SilentlyContinue |
                    ForEach-Object { $candidates += (Join-Path $_.FullName "Beyond-All-Reason") }
            } catch {}
        }
    }
    $seen = @{}
    foreach ($c in $candidates) {
        if (-not $c) { continue }
        $key = $c.ToLowerInvariant()
        if ($seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        $found = Resolve-BarDataPath $c
        if ($found) { return $found }
    }
    return $null
}

# If the user passed an engine folder directly, remember which engine to use.
if ($BarRoot) {
    $trimmed = $BarRoot.Trim().Trim([char]'"').TrimEnd([char[]]@('\', '/'))
    $parent = Split-Path -Parent $trimmed
    if ($parent -and ((Split-Path -Leaf $parent) -ieq "engine") -and -not $Engine) {
        $Engine = Split-Path -Leaf $trimmed
        $BarRoot = $parent
    }
}

$data = $null
if ($BarRoot) {
    $data = Resolve-BarDataPath $BarRoot
    if (-not $data) {
        Fail "No 'data\engine' found under '$BarRoot'. Pass the BAR folder (e.g. C:\Games\Beyond-All-Reason)."
    }
} else {
    if ($env:BAR_DATA) { $data = Resolve-BarDataPath $env:BAR_DATA }
    if (-not $data -and $env:BAR_ROOT) { $data = Resolve-BarDataPath $env:BAR_ROOT }
    if (-not $data) { $data = Find-BarDataPath }
    $interactive = $false
    try {
        $interactive = [Environment]::UserInteractive -and -not [Console]::IsInputRedirected
    } catch { $interactive = $false }
    if (-not $data -and $interactive) {
        Write-Host ""
        Write-Host "  BAR was not found in the default folders." -ForegroundColor Yellow
        $entered = Read-Host "  Enter the Beyond All Reason folder (e.g. C:\Games\Beyond-All-Reason), or press Enter to cancel"
        if ($entered) { $data = Resolve-BarDataPath $entered }
    }
    if (-not $data) {
        Fail "Could not find BAR automatically. Run: Install.bat `"C:\Games\Beyond-All-Reason`" (or pass -BarRoot)."
    }
}

$running = @(Get-Process -ErrorAction SilentlyContinue | Where-Object {
    $_.ProcessName -match '^(spring|spring-headless|spring-dedicated|Beyond-All-Reason)$'
})
if ($running.Count -gt 0) {
    Fail "BAR is running. Close BAR completely, then run Install.bat again."
}

$engineRoot = Join-Path $data "engine"
if (-not $Engine) {
    $engines = @(Get-ChildItem -LiteralPath $engineRoot -Directory | Where-Object { $_.Name -like "recoil_*" } | Sort-Object Name -Descending)
    if ($engines.Count -eq 0) {
        $engines = @(Get-ChildItem -LiteralPath $engineRoot -Directory | Sort-Object Name -Descending)
    }
    if ($engines.Count -eq 0) { Fail "No engine directory found in $engineRoot." }
    $Engine = $engines[0].Name
    if ($engines.Count -gt 1) {
        Say "Multiple engines found; installing into newest: $Engine"
    }
}
$engineDir = Join-Path $engineRoot $Engine
if (-not (Test-Path -LiteralPath $engineDir -PathType Container)) {
    Fail "Engine '$Engine' not found under $engineRoot."
}

$target = Join-Path $engineDir "AI\Skirmish\$Short\$Version"
New-Item -ItemType Directory -Force -Path $target | Out-Null
foreach ($f in @("AIInfo.lua", "AIOptions.lua", "SkirmishAI.dll")) {
    $src = Join-Path $Payload $f
    if (-not (Test-Path -LiteralPath $src)) { Fail "Missing payload file: $src" }
    Copy-Item -LiteralPath $src -Destination (Join-Path $target $f) -Force
}
# Remove older installed KorgAI versions so BAR cannot launch a stale build.
$aiRoot = Join-Path $engineDir "AI\Skirmish\$Short"
Get-ChildItem -LiteralPath $aiRoot -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -ne $Version } |
    ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force }

# The lobby hides AIs without a built-in simple name while "Simple AI list" is on.
# It writes its setting on close, so this runs with BAR closed.
$devmode = Join-Path $data "devmode.txt"
if (-not (Test-Path -LiteralPath $devmode)) { New-Item -ItemType File -Path $devmode | Out-Null }
$igl = Join-Path $data "LuaMenu\Config\IGL_data.lua"
if (Test-Path -LiteralPath $igl) {
    $text = [IO.File]::ReadAllText($igl)
    if ($text -notmatch 'simpleAiList\s*=\s*false') {
        Copy-Item -LiteralPath $igl "$igl.before-korgai" -Force
        if ($text -match 'simpleAiList\s*=\s*true') {
            $text = $text -replace 'simpleAiList\s*=\s*true', 'simpleAiList = false'
        } elseif ($text -match '\["Chili lobby"\]\s*=\s*\{') {
            $text = ([regex]'(\["Chili lobby"\]\s*=\s*\{)').Replace($text, "`$1`n`t`tsimpleAiList = false,", 1)
        } elseif ($text -match 'return\s*\{') {
            $text = ([regex]'(return\s*\{)').Replace($text, "`$1`n`t[`"Chili lobby`"] = {`n`t`tsimpleAiList = false,`n`t},", 1)
        } else {
            Fail "Unrecognised lobby settings file: $igl"
        }
        [IO.File]::WriteAllText($igl, $text, (New-Object Text.UTF8Encoding($false)))
    }
} else {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $igl) | Out-Null
    $text = "return {`n`t[`"Chili lobby`"] = {`n`t`tsimpleAiList = false,`n`t},`n}`n"
    [IO.File]::WriteAllText($igl, $text, (New-Object Text.UTF8Encoding($false)))
}

Say "Installed KorgAI $Version into:"
Say "  $target"
Say "The lobby is set to show the full AI list (Simple AI list off)."
Say "Start BAR -> Skirmish or Host -> Add AI -> KorgAI v$Version"
