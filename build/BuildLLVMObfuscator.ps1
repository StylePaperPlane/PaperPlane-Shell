[CmdletBinding()]
param(
    [string]$LlvmRoot = $env:LLVMOBFUSCATION_ROOT,
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($LlvmRoot)) {
    $LlvmRoot = "D:\LLVM\llvm-project-main\cmake-build-release"
}

$LlvmRoot = [System.IO.Path]::GetFullPath($LlvmRoot)
$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$SourceDir = Join-Path $RepoRoot "tools\LLVMObfuscator"
$BuildDir = Join-Path $RepoRoot "artifacts\llvm-obfuscator\build"
$OutputDir = Join-Path $RepoRoot "artifacts\llvm-obfuscator"
$OutputDll = Join-Path $OutputDir "RpcLLVMObfuscator.dll"
$BuiltDll = Join-Path $BuildDir "RpcLLVMObfuscator.dll"
$LlvmConfig = Join-Path $LlvmRoot "lib\cmake\llvm\LLVMConfig.cmake"

if (-not (Test-Path -LiteralPath $LlvmConfig)) {
    throw "LLVMConfig.cmake was not found under '$LlvmRoot'."
}

$Mutex = [System.Threading.Mutex]::new($false, "PaperPlane-Shel.LLVMObfuscator")
$MutexAcquired = $false
try {
    $MutexAcquired = $Mutex.WaitOne([TimeSpan]::FromMinutes(5))
    if (-not $MutexAcquired) {
        throw "Timed out waiting for the LLVM obfuscator build lock."
    }

    $Inputs = Get-ChildItem -LiteralPath $SourceDir -File -Recurse
    $NeedsBuild = -not (Test-Path -LiteralPath $OutputDll)
    if (-not $NeedsBuild) {
        $OutputTime = (Get-Item -LiteralPath $OutputDll).LastWriteTimeUtc
        $NeedsBuild = $null -ne ($Inputs | Where-Object {
            $_.LastWriteTimeUtc -gt $OutputTime
        } | Select-Object -First 1)
    }

    if (-not $NeedsBuild) {
        return
    }

    $VsRoot = if (-not [string]::IsNullOrWhiteSpace($env:VSINSTALLDIR)) {
        $env:VSINSTALLDIR.TrimEnd("\")
    } else {
        "D:\Program Files\Development Tool\Microsoft Visual Studio2026"
    }
    $VsDevCmd = Join-Path $VsRoot "Common7\Tools\VsDevCmd.bat"
    $CMake = Join-Path $VsRoot "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    $Ninja = Join-Path $VsRoot "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
    if (-not (Test-Path -LiteralPath $CMake)) {
        $CMakeCommand = Get-Command cmake.exe -ErrorAction SilentlyContinue
        if ($null -eq $CMakeCommand) {
            throw "cmake.exe was not found."
        }
        $CMake = $CMakeCommand.Source
    }
    if (-not (Test-Path -LiteralPath $Ninja)) {
        $NinjaCommand = Get-Command ninja.exe -ErrorAction SilentlyContinue
        if ($null -eq $NinjaCommand) {
            throw "ninja.exe was not found."
        }
        $Ninja = $NinjaCommand.Source
    }

    if (Test-Path -LiteralPath $VsDevCmd) {
        $EnvironmentLines = & cmd.exe /d /s /c "`"$VsDevCmd`" -arch=x64 -host_arch=x64 >nul && set"
        foreach ($Line in $EnvironmentLines) {
            $Separator = $Line.IndexOf("=")
            if ($Separator -gt 0) {
                $Name = $Line.Substring(0, $Separator)
                $Value = $Line.Substring($Separator + 1)
                [Environment]::SetEnvironmentVariable($Name, $Value, "Process")
            }
        }
    }

    $LlvmDir = Join-Path $LlvmRoot "lib\cmake\llvm"
    & $CMake -S $SourceDir -B $BuildDir -G Ninja `
        "-DCMAKE_MAKE_PROGRAM=$Ninja" `
        "-DCMAKE_BUILD_TYPE=$Configuration" `
        "-DLLVM_DIR=$LlvmDir"
    if ($LASTEXITCODE -ne 0) {
        throw "Configuring the LLVM obfuscation plugin failed."
    }

    $BuildLog = Join-Path $BuildDir "build.log"
    $BuildOutput = & $CMake --build $BuildDir --config $Configuration 2>&1
    $BuildExitCode = $LASTEXITCODE
    $BuildOutput | Set-Content -LiteralPath $BuildLog -Encoding UTF8
    if ($BuildExitCode -ne 0) {
        $BuildOutput | Select-Object -Last 100
        throw "Building the LLVM obfuscation plugin failed."
    }

    if (-not (Test-Path -LiteralPath $BuiltDll)) {
        throw "The plugin build completed without producing '$BuiltDll'."
    }

    New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
    Copy-Item -LiteralPath $BuiltDll -Destination $OutputDll -Force
    Write-Output "LLVM obfuscation plugin: $OutputDll"
} finally {
    if ($MutexAcquired) {
        $Mutex.ReleaseMutex()
    }
    $Mutex.Dispose()
}
