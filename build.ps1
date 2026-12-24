# Compila o BundFx (app), o plugin VST3 e o BundFxRender (renderizador offline).
# Uso:  .\build.ps1            -> Release
#       .\build.ps1 -Clean     -> recompila tudo do zero
#       .\build.ps1 -UpdateRepo dono/repositorio  -> liga o aviso de atualizacao (releases do GitHub)
#
# Os .cpp do projeto sao marcados como modificados antes de cada build: em algumas pastas o
# rastreador do MSBuild nao percebe mudancas nos headers (.h), o que deixaria objetos antigos
# misturados com novos. Sao poucos arquivos; o JUCE nao e recompilado.
param(
    [switch]$Clean,
    [string]$BuildDir = "$env:USERPROFILE\dev\build\timbre",
    [string]$Config = "Release",
    [string]$UpdateRepo = $null
)

$ErrorActionPreference = "Stop"
$env:Path = [System.Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [System.Environment]::GetEnvironmentVariable("Path", "User")
$src = $PSScriptRoot

Get-ChildItem -Path "$src\Source", "$src\Tools" -Recurse -Filter *.cpp | ForEach-Object { $_.LastWriteTime = Get-Date }

if (-not (Test-Path "$BuildDir\CMakeCache.txt")) {
    cmake -S $src -B $BuildDir -G "Visual Studio 17 2022" -A x64
}

# O JUCE so gera o icon.ico (ao configurar) e o .rc com a versao do .exe (ao compilar) quando eles nao
# existem. Apagando e reconfigurando, a versao do CMakeLists.txt e o Resources\icon.png entram sempre.
foreach ($t in "BundFx", "BundFxPlugin") {
    Remove-Item "$BuildDir\${t}_artefacts\JuceLibraryCode\${t}_resources.rc", "$BuildDir\${t}_artefacts\JuceLibraryCode\icon.ico" -ErrorAction SilentlyContinue
}
cmake -S $src -B $BuildDir | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Falha ao configurar o CMake" }
if ($PSBoundParameters.ContainsKey("UpdateRepo")) {
    cmake -S $src -B $BuildDir "-DBUNDFX_UPDATE_REPO=$UpdateRepo" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Falha ao configurar o CMake" }
}

$extra = @()
if ($Clean) { $extra += "--clean-first" }
cmake --build $BuildDir --config $Config --target BundFx BundFxPlugin_VST3 BundFxRender @extra -- /m /v:minimal /nologo
if ($LASTEXITCODE -ne 0) { throw "Falha na compilacao" }

Write-Host ""
Write-Host "App:          $BuildDir\BundFx_artefacts\$Config\BundFx.exe"
Write-Host "Plugin VST3:   $BuildDir\BundFxPlugin_artefacts\$Config\VST3\BundFx.vst3"
Write-Host "Renderizador: $BuildDir\BundFxRender_artefacts\$Config\BundFxRender.exe"
