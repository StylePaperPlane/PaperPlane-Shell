[CmdletBinding()]
param(
    [string]$LlvmRoot = $env:LLVMOBFUSCATION_ROOT
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($LlvmRoot)) {
    $LlvmRoot = "D:\LLVM\llvm-project-main\cmake-build-release"
}

$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$Plugin = Join-Path $RepoRoot "artifacts\llvm-obfuscator\RpcLLVMObfuscator.dll"
$Source = Join-Path $RepoRoot "tools\LLVMObfuscator\tests\smoke.cpp"
$OutputDir = Join-Path $RepoRoot "artifacts\llvm-obfuscator\tests"
$OutputExe = Join-Path $OutputDir "obfuscation-smoke.exe"
$OutputObj = Join-Path $OutputDir "obfuscation-smoke.obj"
$ClangCl = Join-Path $LlvmRoot "bin\clang-cl.exe"

if (-not (Test-Path -LiteralPath $Plugin)) {
    throw "The LLVM obfuscation plugin has not been built."
}
if (-not (Test-Path -LiteralPath $ClangCl)) {
    throw "clang-cl.exe was not found under '$LlvmRoot'."
}

$VsRoot = if (-not [string]::IsNullOrWhiteSpace($env:VSINSTALLDIR)) {
    $env:VSINSTALLDIR.TrimEnd("\")
} else {
    "D:\Program Files\Development Tool\Microsoft Visual Studio2026"
}
$VsDevCmd = Join-Path $VsRoot "Common7\Tools\VsDevCmd.bat"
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

New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
& $ClangCl /nologo /O2 /MT /std:c++17 -Xclang "-fpass-plugin=$Plugin" "/Fo$OutputObj" "/Fe$OutputExe" $Source
if ($LASTEXITCODE -ne 0) {
    throw "The obfuscated smoke test failed to compile."
}

& $OutputExe
if ($LASTEXITCODE -ne 0) {
    throw "The obfuscated smoke test returned $LASTEXITCODE."
}

Write-Output "LLVM obfuscation smoke test passed."
