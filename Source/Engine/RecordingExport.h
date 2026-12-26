#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace timbre
{
/** Converte uma gravacao (WAV, FLAC, AIFF) em MP3, bem menor para mandar ou guardar.
    Usa o codificador de MP3 do proprio Windows (Media Foundation): nada a instalar.
    Estereo sai a 256 kbps, mono (o DI) a ate 160 kbps (o que o codificador aceitar);
    taxas fora de 32/44,1/48 kHz sao convertidas. */
namespace RecordingExport
{
    struct Result
    {
        bool ok = false;
        juce::File file;          // o MP3 criado
        juce::String error;       // em ingles: vai para a tela
        juce::int64 sourceBytes = 0, bytes = 0;
        int kbps = 0;             // a taxa que o codificador do Windows aceitou
    };

    /** Progresso de 0 a 1; devolver false cancela (nada fica no disco). */
    using Progress = std::function<bool (float)>;

    /** O MP3 que sairia desta gravacao: mesma pasta, mesmo nome. */
    inline juce::File mp3For (const juce::File& source) { return source.withFileExtension ("mp3"); }

    /** Bloqueia ate terminar: chame fora da thread da interface. */
    Result toMp3 (const juce::File& source, const juce::File& destination, const Progress& progress = {});
}
} // namespace timbre
