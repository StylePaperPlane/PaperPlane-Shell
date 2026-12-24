param(
    [string]$Executable = 'artifacts\bin\x64\Debug\client\ClientLoader.exe'
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$executablePath = (Resolve-Path -LiteralPath (Join-Path $repo $Executable)).ProviderPath

$start = [Diagnostics.ProcessStartInfo]::new()
$start.FileName = $executablePath
$start.ArgumentList.Add('--shell-bridge')
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardInput = $true
$start.RedirectStandardOutput = $true
$start.RedirectStandardError = $true
$start.StandardOutputEncoding = [Text.Encoding]::UTF8
$start.StandardErrorEncoding = [Text.Encoding]::UTF8

$process = [Diagnostics.Process]::new()
$process.StartInfo = $start
if (-not $process.Start()) {
    throw 'Could not start the shell bridge.'
}

$output = $process.StandardOutput.ReadToEndAsync()
$errors = $process.StandardError.ReadToEndAsync()
$stdin = $process.StandardInput.BaseStream

function Send-BridgeFrame {
    param(
        [byte]$Kind,
        [byte[]]$Payload
    )
    $writer = [IO.BinaryWriter]::new($stdin, [Text.Encoding]::UTF8, $true)
    $writer.Write($Kind)
    $writer.Write([uint32]$Payload.Length)
    $writer.Write($Payload)
    $writer.Flush()
}

try {
    Send-BridgeFrame 3 ([BitConverter]::GetBytes([uint32]((12 -shl 16) -bor 100)))
    $widthCommand = "powershell -NoProfile -Command `"Write-Output ('WIDTH=' + [Console]::WindowWidth + ' HEIGHT=' + [Console]::WindowHeight)`""
    Send-BridgeFrame 1 ([Text.Encoding]::UTF8.GetBytes($widthCommand + "`r`n"))
    Start-Sleep -Seconds 3
    Send-BridgeFrame 1 ([Text.Encoding]::UTF8.GetBytes(
        'echo BRIDGE_OK & echo resize:1 & echo __RPC_SHELL_FAKE^>' + "`r`n"))
    Send-BridgeFrame 1 ([Text.Encoding]::UTF8.GetBytes("exit`r`n"))
    $stdin.Close()
    if (-not $process.WaitForExit(15000)) {
        $process.Kill($true)
        throw 'Shell bridge did not exit after the input stream closed.'
    }
    $stdout = $output.GetAwaiter().GetResult()
    $stderr = $errors.GetAwaiter().GetResult()
} finally {
    if (-not $process.HasExited) {
        $process.Kill($true)
    }
    $process.Dispose()
}

$visible = $stdout -replace "`e\[[0-?]*[ -/]*[@-~]", ''
if ($visible -notmatch 'WIDTH=100 HEIGHT=12') {
    throw "The real ConPTY did not apply 100x12. Output: $visible Error: $stderr"
}
if ($visible -notmatch 'BRIDGE_OK' -or $visible -notmatch 'resize:1' -or
    $visible -notmatch '__RPC_SHELL_FAKE>') {
    throw "Framed arbitrary input was changed. Output: $visible Error: $stderr"
}
Write-Output 'PASS: real shell bridge applies resize frames and preserves arbitrary command text'
