param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).ProviderPath
$solution = Join-Path $root 'PaperPlane-Shel.sln'
$project = Join-Path $root 'RpcUiServer\RpcUiServer\RpcUiServer.vcxproj'
$packages = Join-Path $root 'packages'
$vswhere = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer was not found.' }
$visualStudio = & $vswhere -latest -prerelease -products '*' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (-not $visualStudio) { throw 'Visual Studio with the x64 C++ build tools is required.' }
$msbuild = Join-Path $visualStudio 'MSBuild\Current\Bin\amd64\MSBuild.exe'

$configurationProperties = @("/p:Configuration=$Configuration", '/p:Platform=x64')
& $msbuild $project /nologo /t:Restore @configurationProperties /p:RestorePackagesConfig=true "/p:RestoreRepositoryPath=$packages" /v:minimal
if ($LASTEXITCODE -ne 0) { throw 'WinUI Host package restore failed.' }
& $msbuild $solution /nologo /m '/t:Server\RpcUiServer' @configurationProperties /v:minimal
if ($LASTEXITCODE -ne 0) { throw 'WinUI Host build failed.' }

$output = & $msbuild $project /nologo '-getProperty:TargetPath' @configurationProperties
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $output -PathType Leaf)) {
    throw 'The WinUI Host executable was not created.'
}
$output
