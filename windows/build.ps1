[CmdletBinding()]
param([string]$OutputPath = (Join-Path (Split-Path -Parent $PSScriptRoot) 'build\windows\G9DisplaySwitcher.exe'), [switch]$Test)
$ErrorActionPreference = 'Stop'
$OutputPath = [IO.Path]::GetFullPath($OutputPath)
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($OutputPath)) | Out-Null
$locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Install Microsoft C++ Build Tools with a Windows desktop SDK.' }
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
$objects = Join-Path ([IO.Path]::GetTempPath()) ('G9DisplayBuild-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $objects | Out-Null
Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Test) {
        $testExe=Join-Path $objects 'layout-tests.exe'
        & cl.exe /nologo /W4 /EHsc /std:c++17 /O1 /MT /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 ("/Fo"+$objects+'\') tests\layout_tests.cpp display.cpp identity.cpp restore.cpp /link /INCREMENTAL:NO ("/OUT:"+$testExe) user32.lib setupapi.lib advapi32.lib
        if ($LASTEXITCODE) { throw 'Test compilation failed.' }
        & $testExe
        if ($LASTEXITCODE) { throw 'Display layout tests failed.' }
    }
    $resource = Join-Path $objects 'app.res'
    & rc.exe /nologo /fo $resource app.rc
    if ($LASTEXITCODE) { throw 'Resource compilation failed.' }
    $sources = @('app.cpp','display.cpp','input.cpp','state.cpp','windows.cpp','identity.cpp','restore.cpp','settings.cpp')
    & cl.exe /nologo /W4 /EHsc /std:c++17 /O1 /Gy /Gw /MT /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 ("/Fo" + $objects + '\') $sources $resource /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO /OPT:REF /OPT:ICF ("/OUT:" + $OutputPath) user32.lib shell32.lib dwmapi.lib setupapi.lib advapi32.lib ole32.lib dxva2.lib
    if ($LASTEXITCODE) { throw 'Native compilation or linking failed.' }
    $licensePath = [IO.Path]::ChangeExtension($OutputPath, 'LICENSE.txt')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\LICENSE') -Destination $licensePath
} finally {
    Pop-Location
    Get-ChildItem -LiteralPath $objects -File | Remove-Item -Force
    Remove-Item -LiteralPath $objects
}
