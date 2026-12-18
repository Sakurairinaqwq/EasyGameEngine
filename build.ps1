param(
    [ValidateSet('Release','Debug','RelWithDebInfo')][string]$Config='Release',
    [switch]$StableCxx,
    [switch]$WindowTest,
    [string]$TestBundle='',
    [switch]$Run
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$build=Join-Path $root "build\$Config"
if($StableCxx){$build=Join-Path $root "build\$Config-cxx23"}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Get-Command cl.exe -ErrorAction SilentlyContinue) -or $env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    if (!(Test-Path $vswhere)) {throw 'Visual Studio Build Tools with Desktop development with C++ are required.'}
    $vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) {throw 'Missing MSVC x64 desktop tools'}
    $dev=Join-Path $vs 'Common7\Tools\VsDevCmd.bat'
    $vars=cmd.exe /d /c "call `"$dev`" -arch=x64 -host_arch=x64 -no_logo && set"
    if ($LASTEXITCODE) {throw 'VsDevCmd failed'}
    foreach ($line in $vars) {
        if ($line -match '^([^=]+)=(.*)$') {[Environment]::SetEnvironmentVariable($Matches[1],$Matches[2],'Process')}
    }
}
$env:VSLANG='1033'
$options=@("-DCMAKE_BUILD_TYPE=$Config",'-DBUILD_TESTING=ON',"-DEGE_LATEST_CXX=$(!$StableCxx)",
           "-DEGE_TEST_VULKAN_WINDOW=$([bool]$WindowTest)","-DEGE_TEST_BUNDLE=$TestBundle")
& cmake -S $root -B $build -G Ninja @options
if ($LASTEXITCODE) {throw 'CMake configure failed'}
& cmake --build $build --parallel 6
if ($LASTEXITCODE) {throw 'Build failed'}
& ctest --test-dir $build --output-on-failure
if ($LASTEXITCODE) {throw 'Tests failed'}
& cmake --install $build --prefix (Join-Path $build 'sdk') --config $Config | Out-Null
if ($LASTEXITCODE) {throw 'SDK install failed'}
Write-Host "SDK: $build\sdk"
if ($Run) { & (Join-Path $build 'ege_demo.exe') }
