function Write-BuildProgress {
    param([int]$Percent, [string]$Message)
    [Console]::WriteLine("[NEM_GAME_BUILD_PROGRESS] $Percent $Message")
}

function Write-Utf8Json {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Path,
        [Parameter(Mandatory = $true)]
        [object]$Value
    )

    $json = $Value | ConvertTo-Json -Depth 16
    [System.IO.File]::WriteAllText($Path, $json, [System.Text.UTF8Encoding]::new($false))
}

function Find-DotNetRuntimeDirectory {
    param([string]$source, [version]$required, [switch]$HostFxr)

    # 共有ランタイムは指定系列に限定し、hostfxrだけは新しい版でも起動できる
    $fallback = $null
    $versions = Get-ChildItem -LiteralPath $source -Directory | Where-Object Name -match '^\d+\.\d+\.\d+$' |
        Sort-Object { [version]$_.Name } -Descending
    foreach ($directory in $versions) {
        $version = [version]$directory.Name
        if ($version -lt $required) { break }
        if ($HostFxr -and !(Test-Path -LiteralPath (Join-Path $directory.FullName 'hostfxr.dll') -PathType Leaf)) { continue }
        if ($version.Major -eq $required.Major -and $version.Minor -eq $required.Minor) { return $directory }
        if ($HostFxr -and !$fallback) { $fallback = $directory }
    }
    return $fallback
}

function Get-NativeBuildArguments([string]$Configuration, [string]$Target = 'Build') {

    # 構築を直列化し、C++の同時コンパイルでメモリを使い切らない
    return @("/t:$Target", "/p:Configuration=$Configuration", '/p:Platform=x64',
        '/p:PreferredToolArchitecture=x64', '/p:CL_MPCount=2', '/m:1', '/nodeReuse:false', '/v:minimal')
}

function Get-MSBuildPath {

    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $found = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" |
            Select-Object -First 1
        if ($found -and (Test-Path -LiteralPath $found)) {
            return $found
        }
    }

    $command = Get-Command "MSBuild.exe" -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }
    throw "MSBuild.exe not found. Check the Visual Studio build environment."
}

function Get-ChildPath {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Root,
        [Parameter(Mandatory = $true)]
        [string]$Relative
    )

    $rootFull = [System.IO.Path]::GetFullPath($Root).TrimEnd(
        [System.IO.Path]::DirectorySeparatorChar,
        [System.IO.Path]::AltDirectorySeparatorChar)
    $childFull = [System.IO.Path]::GetFullPath((Join-Path $rootFull $Relative))
    $prefix = $rootFull + [System.IO.Path]::DirectorySeparatorChar
    if (-not $childFull.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Path is outside the output directory: $Relative"
    }
    return $childFull
}

function Assert-FileHash {
    param(
        [Parameter(Mandatory = $true)]
        [string]$Path,
        [Parameter(Mandatory = $true)]
        [long]$ExpectedSize,
        [Parameter(Mandatory = $true)]
        [string]$ExpectedSha256
    )

    $file = Get-Item -LiteralPath $Path
    if ($file.Length -ne $ExpectedSize) {
        throw "Cook input file size mismatch: $Path"
    }
    $actualSha256 = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actualSha256 -ne $ExpectedSha256.ToLowerInvariant()) {
        throw "Cook input file hash mismatch: $Path"
    }
}

