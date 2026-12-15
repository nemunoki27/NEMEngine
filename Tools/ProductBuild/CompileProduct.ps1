function Invoke-ProductCompilation {
    param([string]$projectPath, [string]$sourceRuntime, [string]$buildToolProject, [string]$buildToolExecutable,
        [string]$gameScriptsProject, [bool]$prebuiltRuntime = $false, [string]$toolchainRoot = "",
        [string]$managedBuildOutput = "")

    if (-not $prebuiltRuntime) {
        $msbuild = Get-MSBuildPath
        $nativeArguments = @(Get-NativeBuildArguments 'Release')
        Write-BuildProgress 5 "Building the game executable in Release..."
        & $msbuild $projectPath @nativeArguments
        if ($LASTEXITCODE -ne 0) { throw "The Release game build failed." }
    }

    # 製品には通常出力の最新DLLだけを使うためC#を強制再ビルドする
    Write-BuildProgress 25 "Compiling C# game scripts..."
    $dotnet = if ($toolchainRoot) { Join-Path $toolchainRoot 'dotnet.exe' } else { 'dotnet' }
    & $dotnet build $gameScriptsProject -c Release --no-incremental -p:CopyLocalLockFileAssemblies=true -p:NEMScriptMetadataMode=EditorSync
    if ($LASTEXITCODE -ne 0) {
        throw "The Release C# script build failed."
    }

    if (!$managedBuildOutput) { $managedBuildOutput = Join-Path ([System.IO.Path]::GetDirectoryName($projectPath)) "Managed\Release" }
    $gameScriptsDll = Join-Path $managedBuildOutput "GameScripts.dll"
    if (-not (Test-Path -LiteralPath $gameScriptsDll -PathType Leaf)) {
        throw "C# game scripts DLL not found: $gameScriptsDll"
    }

    if (-not [string]::IsNullOrWhiteSpace($buildToolProject)) {
        Write-BuildProgress 35 "Building the game build tool..."
        & $msbuild $buildToolProject @nativeArguments
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $buildToolExecutable -PathType Leaf)) {
            throw "The game build tool failed to compile."
        }
    }
    else {
        Write-Output "同梱された製品ビルドツールを使用します"
    }

}
