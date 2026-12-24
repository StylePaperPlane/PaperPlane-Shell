param([switch]$Run)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$vswhere = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (-not $installation) { throw 'An x64 MSVC toolchain is required.' }
$scratch = Join-Path $repo ('artifacts\test\RpcShellSession-' + [Guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($scratch)
$runner = Join-Path $scratch 'build.cmd'
$savedRepo = $env:RPC_SHELL_TEST_REPO
$savedVcvars = $env:RPC_SHELL_TEST_VCVARS
try {
    $env:RPC_SHELL_TEST_REPO = $repo
    $env:RPC_SHELL_TEST_VCVARS = Join-Path $installation 'VC/Auxiliary/Build/vcvars64.bat'
    Set-Content -LiteralPath $runner -Encoding Ascii -Value @'
@echo off
call "%RPC_SHELL_TEST_VCVARS%" > nul
if errorlevel 1 exit /b 1
set "repo=%RPC_SHELL_TEST_REPO%"
cl /nologo /std:c++20 /EHsc /W4 /WX /utf-8 /MT /D_WIN32_WINNT=0x0A00 ^
    /I"%repo%\RpcClient\include" ^
    /I"%repo%\RpcConsoleServer\include" ^
    /I"%repo%\RpcUiServer\RpcUiServer\include" ^
    /I"%repo%\shared\rpc\include" ^
    /I"%repo%\RpcServerCore\core\include" ^
    "%repo%\RpcClient\tests\shell_session_regression.cpp" ^
    "%repo%\RpcUiServer\RpcUiServer\src\Application\ShellTranscript.cpp" ^
    "%repo%\RpcUiServer\RpcUiServer\src\Application\ShellTraceFilter.cpp" ^
    "%repo%\RpcUiServer\RpcUiServer\src\Application\TerminalScreen.cpp" ^
    "%repo%\RpcClient\src\shell_session_manager.cpp" ^
    "%repo%\RpcClient\src\internal\shell_dialect.cpp" ^
    "%repo%\RpcClient\src\shell_protocol.cpp" ^
    "%repo%\RpcConsoleServer\src\console_input.cpp" ^
    "%repo%\RpcConsoleServer\src\console_command.cpp" ^
    "%repo%\RpcServerCore\core\src\command_registry.cpp" ^
    /Fe:shell_session_regression.exe user32.lib
exit /b %errorlevel%
'@
    Push-Location -LiteralPath $scratch
    try {
        & $runner
        if ($LASTEXITCODE -ne 0) { throw "Shell session build exited with code $LASTEXITCODE." }
        if ($Run) {
            & .\shell_session_regression.exe
            if ($LASTEXITCODE -ne 0) { throw "Shell session regression exited with code $LASTEXITCODE." }
        }
    } finally { Pop-Location }
} finally {
    $env:RPC_SHELL_TEST_REPO = $savedRepo
    $env:RPC_SHELL_TEST_VCVARS = $savedVcvars
}
