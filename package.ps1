# Monta o que vai para os amigos (rode depois do build.ps1):
#   dist\BundFx-<versao>-Setup.exe    instalador (app, plugin VST3 opcional, atalhos, desinstalador)
#   dist\BundFx-<versao>-Windows.zip  versao portatil (sem instalar)
# A versao vem do CMakeLists.txt. Para publicar uma atualizacao: crie uma release no GitHub com a
# tag v<versao> e anexe esses dois arquivos (o aviso do app compara com a ultima release).
param(
    [string]$BuildDir = "$env:USERPROFILE\dev\build\timbre",
    [string]$Version = "",
    [string]$Iscc = "$env:USERPROFILE\dev\sdk\InnoSetup6\ISCC.exe"
)

$ErrorActionPreference = "Stop"
$src = $PSScriptRoot
if ($Version -eq "") {
    $m = Select-String -Path "$src\CMakeLists.txt" -Pattern "project\(BundFx VERSION ([0-9.]+)" | Select-Object -First 1
    $Version = $m.Matches[0].Groups[1].Value
}
$exeVersion = (Get-Item "$BuildDir\BundFx_artefacts\Release\BundFx.exe").VersionInfo.FileVersion
if ($exeVersion -ne $Version) { throw "O BundFx.exe compilado e da versao $exeVersion, mas o pacote seria $Version. Rode o build.ps1 antes." }
$name = "BundFx-$Version-Windows"
$stage = Join-Path $src "dist\$name"
$zip = Join-Path $src "dist\$name.zip"

# ---- zip portatil ----
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
if (Test-Path $zip) { Remove-Item $zip -Force }
New-Item -ItemType Directory -Force $stage | Out-Null

Copy-Item "$BuildDir\BundFx_artefacts\Release\BundFx.exe" $stage
Copy-Item "$BuildDir\BundFxPlugin_artefacts\Release\VST3\BundFx.vst3" $stage -Recurse
# o desktop.ini so serve para o icone da pasta no PC de quem compilou
Remove-Item "$stage\BundFx.vst3\desktop.ini" -Force -ErrorAction SilentlyContinue
Copy-Item "$src\Package\Guia BundFx.html", "$src\Package\LEIA-ME.txt" $stage

Compress-Archive -Path $stage -DestinationPath $zip
Remove-Item $stage -Recurse -Force
Write-Host "Portatil:    $zip  ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB)"

# ---- instalador ----
if (Test-Path $Iscc) {
    & $Iscc /Q "/DAppVersion=$Version" "/DBuildDir=$BuildDir" "$src\Package\BundFx.iss"
    if ($LASTEXITCODE -ne 0) { throw "Falha ao gerar o instalador" }
    $setup = Join-Path $src "dist\BundFx-$Version-Setup.exe"
    Write-Host "Instalador:  $setup  ($([math]::Round((Get-Item $setup).Length / 1MB, 1)) MB)"
} else {
    Write-Host "Inno Setup nao encontrado em $Iscc - instalador nao gerado."
}
