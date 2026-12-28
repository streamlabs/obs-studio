param(
    [Parameter(Mandatory)][string]$PackageDirectory,
    [Parameter(Mandatory)][string]$SigningDirectory,
    [string]$PresetsFile,
    [switch]$VerifyAndOverlay
)

$ErrorActionPreference = 'Stop'
$package = (Resolve-Path -LiteralPath $PackageDirectory).ProviderPath
# Promotion replaces these with the original OBS Project signed files.
$gameCapture = @(
    'data/obs-plugins/win-capture/get-graphics-offsets32.exe'
    'data/obs-plugins/win-capture/get-graphics-offsets64.exe'
    'data/obs-plugins/win-capture/graphics-hook32.dll'
    'data/obs-plugins/win-capture/graphics-hook64.dll'
    'data/obs-plugins/win-capture/inject-helper32.exe'
    'data/obs-plugins/win-capture/inject-helper64.exe'
)

function Assert-WindowsBinary([string]$Path) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        if ($reader.BaseStream.Length -lt 64 -or $reader.ReadUInt16() -ne 0x5a4d) {
            throw "Expected a Windows PE binary: $Path"
        }
        $reader.BaseStream.Position = 0x3c
        $header = $reader.ReadUInt32()
        if ($header -gt $reader.BaseStream.Length - 4) {
            throw "Missing PE header: $Path"
        }
        $reader.BaseStream.Position = $header
        if ($reader.ReadUInt32() -ne 0x4550) {
            throw "Invalid PE signature: $Path"
        }
    } finally {
        $reader.Dispose()
    }
}

function Test-EmbeddedSignature([string]$Path, [string]$Publisher = 'Logitech Inc') {
    $signature = Get-AuthenticodeSignature -LiteralPath $Path
    return ($signature.Status -eq 'Valid' -and $signature.SignatureType -eq 'Authenticode' -and
        ($Publisher -cne 'Logitech Inc' -or $null -ne $signature.TimeStamperCertificate) -and
        $signature.SignerCertificate.GetNameInfo('SimpleName', $false) -ceq $Publisher)
}

$relativePaths = @(
    Get-ChildItem -LiteralPath $package -File -Recurse | ForEach-Object {
        if ($_.Extension -in '.dll', '.exe', '.node') {
            $relative = [IO.Path]::GetRelativePath($package, $_.FullName).Replace('\', '/')
            if ($relative -notin $gameCapture) {
                Assert-WindowsBinary $_.FullName
                $relative
            }
        }
    } | Sort-Object
)

foreach ($required in 'bin/64bit/obs.dll', 'obs-plugins/64bit/libcef.dll') {
    if ($required -notin $relativePaths) {
        throw "Missing libobs release binary: $required"
    }
}

$presets = if ($PresetsFile) { Get-Content -LiteralPath $PresetsFile -Raw | ConvertFrom-Json }
$dependencies = $presets.configurePresets | Where-Object name -eq 'dependencies'
$cef = $dependencies.vendor.'obsproject.com/obs-studio'.dependencies.cef
$signedCefHash = $cef.signedHashes.'windows-x64'
# Even a legacy CEF archive may carry these two Microsoft-signed redistributables.
# A pinned CEF archive must contain both with their original vendor signatures.
$vendorPaths = foreach ($name in 'd3dcompiler_47.dll', 'dxil.dll') {
    $relative = "obs-plugins/64bit/$name"
    if ($relative -cin $relativePaths -and
        (Test-EmbeddedSignature (Join-Path $package $relative) 'Microsoft Corporation')) {
        $relative
    } elseif ($signedCefHash) {
        throw "Expected a valid embedded Microsoft Corporation signature on pinned CEF file $relative"
    }
}
$relativePaths = @($relativePaths | Where-Object { $_ -cnotin $vendorPaths })

if ($signedCefHash) {
    $cefPublishers = [ordered]@{
        'chrome_elf.dll'     = 'Logitech Inc'
        'dxcompiler.dll'     = 'Logitech Inc'
        'libcef.dll'         = 'Logitech Inc'
        'libEGL.dll'         = 'Logitech Inc'
        'libGLESv2.dll'      = 'Logitech Inc'
        'vk_swiftshader.dll' = 'Logitech Inc'
        'vulkan-1.dll'       = 'Logitech Inc'
    }
    $cefPaths = foreach ($name in $cefPublishers.Keys) {
        $relative = "obs-plugins/64bit/$name"
        if ($relative -notin $relativePaths -or
            -not (Test-EmbeddedSignature (Join-Path $package $relative) $cefPublishers[$name])) {
            throw "Expected a valid embedded $($cefPublishers[$name]) signature on pinned CEF file $relative"
        }
        $relative
    }
    $cefVersion = $cef.versions.'windows-x64' ?? $cef.version
    if ($cefVersion -eq '7871') {
        # Builds using CEF bootstrap can install the same signed inputs in both components.
        $bootstrap = @(
            'obs-plugins/64bit/bootstrap.exe'
            'obs-plugins/64bit/bootstrapc.exe'
            'lib/cef/Release/bootstrap.exe'
            'lib/cef/Release/bootstrapc.exe'
            'lib/cef/Release/chrome_elf.dll'
        )
        foreach ($relative in $bootstrap) {
            if ($relative -notin $relativePaths) { continue }
            if (-not (Test-EmbeddedSignature (Join-Path $package $relative))) {
                throw "Expected a valid embedded Logitech Inc signature on pinned CEF file $relative"
            }
            $cefPaths += $relative
        }
    }
    $relativePaths = @($relativePaths | Where-Object { $_ -notin $cefPaths })
}

if ($VerifyAndOverlay) {
    . "$PSScriptRoot/Assert-SignedPeMatchesSource.ps1"
    $signedRoot = (Resolve-Path -LiteralPath $SigningDirectory).ProviderPath
    $signedFiles = @(Get-ChildItem -LiteralPath $signedRoot -File -Recurse)
    if ($signedFiles.Count -ne $relativePaths.Count) {
        throw "Expected $($relativePaths.Count) signed files, found $($signedFiles.Count)"
    }
    foreach ($relative in $relativePaths) {
        $file = Join-Path $signedRoot $relative
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
            throw "Missing signed file: $relative"
        }
        if (-not (Test-EmbeddedSignature $file)) {
            throw "Expected a valid timestamped embedded Logitech Inc signature on $relative"
        }
        Assert-SignedPeMatchesSource -Source (Join-Path $package $relative) -Signed $file
    }
    foreach ($relative in $relativePaths) {
        Copy-Item -LiteralPath (Join-Path $signedRoot $relative) -Destination (Join-Path $package $relative)
    }
} else {
    foreach ($relative in $relativePaths) {
        $destination = Join-Path $SigningDirectory $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $package $relative) -Destination $destination
    }
}

Write-Host "$($relativePaths.Count) Windows release binaries"
