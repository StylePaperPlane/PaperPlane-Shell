param(
    [switch]$Run
)

$ErrorActionPreference = "Stop"

$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).ProviderPath
$programFiles = [Environment]::GetEnvironmentVariable("ProgramFiles(x86)")
$vswhere = Join-Path $programFiles "Microsoft Visual Studio/Installer/vswhere.exe"
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "Visual Studio Installer (vswhere.exe) was not found."
}

$installation = & $vswhere `
    -latest `
    -prerelease `
    -products * `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -property installationPath |
    Select-Object -First 1
if (-not $installation) {
    throw "An x64 MSVC toolchain is required."
}

$vcvars = Join-Path $installation "VC/Auxiliary/Build/vcvars64.bat"
$scratch = Join-Path $repo (
    "artifacts\test\RpcAsyncCommand-" + [Guid]::NewGuid().ToString("N"))
$null = [System.IO.Directory]::CreateDirectory($scratch)
$runner = Join-Path $scratch "run.cmd"
$previousRepo = $env:RPC_ASYNC_TEST_REPO
$previousVcvars = $env:RPC_ASYNC_TEST_VCVARS

try {
    $env:RPC_ASYNC_TEST_REPO = $repo
    $env:RPC_ASYNC_TEST_VCVARS = $vcvars
    Set-Content -LiteralPath $runner -Encoding Ascii -Value @'
@echo off
call "%RPC_ASYNC_TEST_VCVARS%" > nul
if errorlevel 1 exit /b 1
set "repo=%RPC_ASYNC_TEST_REPO%"
cl /nologo /std:c++20 /EHsc /utf-8 /MT ^
    /I"%repo%\RpcClient\include" ^
    /I"%repo%\RpcConsoleServer\include" ^
    /I"%repo%\shared\control" ^
    /I"%repo%\shared\ipc\include" ^
    /I"%repo%\RpcServerCore\core\include" ^
    /I"%repo%\shared\api\include" ^
    /I"%repo%\shared\rpc\include" ^
    /I"%repo%\shared\crypto\include" ^
    /I"%repo%\shared\diagnostics" ^
    "%repo%\RpcClient\tests\async_command_regression.cpp" ^
    "%repo%\RpcClient\src\command_task.cpp" ^
    "%repo%\RpcClient\src\shell_protocol.cpp" ^
    "%repo%\RpcClient\src\shell_stream_decoder.cpp" ^
    "%repo%\RpcServerCore\core\src\command_registry.cpp" ^
    "%repo%\RpcServerCore\core\src\client_directory.cpp" ^
    "%repo%\RpcConsoleServer\src\console_command.cpp" ^
    "%repo%\RpcConsoleServer\src\console_renderer.cpp" ^
    "%repo%\shared\rpc\src\async_command_protocol.cpp" ^
    "%repo%\shared\rpc\src\transport_crypto.cpp" ^
    "%repo%\shared\api\src\api_resolver.cpp" ^
    "%repo%\shared\crypto\src\aes_cbc.cpp" ^
    "%repo%\shared\crypto\src\aes_core.cpp" ^
    /Fe:async_command_regression.exe
exit /b %errorlevel%
'@
    Push-Location -LiteralPath $scratch
    try {
        & $runner
        if ($LASTEXITCODE -ne 0) {
            throw "Async command regression build exited with code $LASTEXITCODE."
        }
        if ($Run) {
            & .\async_command_regression.exe
            if ($LASTEXITCODE -ne 0) {
                throw "Async command regression exited with code $LASTEXITCODE."
            }
        }
    } finally {
        Pop-Location
    }
} finally {
    $env:RPC_ASYNC_TEST_REPO = $previousRepo
    $env:RPC_ASYNC_TEST_VCVARS = $previousVcvars
}
