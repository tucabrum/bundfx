# BundFx

Pedaleira de guitarra para Windows: app standalone (feito para a BOSS ME-80 via USB/ASIO, mas funciona com qualquer interface) e plugin VST3.

- 14 blocos em qualquer ordem: Pitch, Comp, Wah, Overdrive, Distortion, EQ (x2), Amp, Cab, Mod (x2), Delay (x2), Reverb
- Amp com canais Clean/Crunch/Lead e capturas **NAM** (Neural Amp Modeler); gabinete com sala 3D, 2 microfones e IRs próprios
- Modulação: chorus, phaser, tremolo, flanger, vibrato, rotary, Uni-Vibe, ensemble, tremolo harmônico e por padrões
- **4 cenas por preset** (troca sem corte, com o rabo do delay/reverb), modo palco com setlists, MIDI learn
- Looper, tocar junto com faixas, bateria, afinador, gravação, reamp
- **Compartilhar presets**: exporta um `.bundfxpack` com os IRs e capturas junto; quem recebe arrasta para a janela ou dá duplo clique

## Baixar

Pegue o instalador em [Releases](../../releases). O app avisa quando sai uma versão nova.

## Compilar

Precisa de Visual Studio 2022 (Build Tools, C++), CMake 3.22+ e, em `%USERPROFILE%\dev\sdk` (ou passe `-DBUNDFX_SDK_DIR=...`):

| Pasta | O que é |
|---|---|
| `JUCE` | JUCE 8.0.9 |
| `asiosdk` | ASIO SDK da Steinberg (não pode ser redistribuído: baixe no site da Steinberg) |
| `NeuralAmpModelerCore-0.6.2` | NeuralAmpModelerCore 0.6.2 |
| `eigen-3.4.0` | Eigen 3.4.0 |
| `InnoSetup6` | Inno Setup 6 (só para o instalador) |

```powershell
.\build.ps1 -UpdateRepo tucabrum/bundfx   # app, plugin VST3 e BundFxRender
.\package.ps1                            # dist\BundFx-<versao>-Setup.exe e -Windows.zip
```

`BundFxRender.exe --test` roda os testes (DSP, cenas, presets, MIDI, plugin, compartilhamento). `--di <wav> --out <pasta>` renderiza os presets sobre uma gravação limpa de guitarra.

## Estrutura

- `Source/DSP` — os efeitos (cada bloco é um módulo independente)
- `Source/Engine` — processador, parâmetros, cenas, presets, MIDI
- `Source/UI` — interface (editor, palco, painéis)
- `Source/Plugin` — entrada do VST3 (mesmo motor e mesma interface do app)
- `Tools/RenderDemos.cpp` — testes e renderização offline
- `Package` — instalador, guia do usuário e LEIA-ME
