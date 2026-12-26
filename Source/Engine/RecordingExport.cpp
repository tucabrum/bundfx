#include "RecordingExport.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>

#pragma comment (lib, "mfplat.lib")
#pragma comment (lib, "mfreadwrite.lib")
#pragma comment (lib, "mfuuid.lib")
#pragma comment (lib, "mf.lib")
#pragma comment (lib, "ole32.lib")

namespace timbre::RecordingExport
{
using Microsoft::WRL::ComPtr;

namespace
{
    /** COM + Media Foundation ligados so enquanto a conversao roda (nesta thread). */
    struct MediaFoundationScope
    {
        MediaFoundationScope()
        {
            const HRESULT c = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
            comOwned = SUCCEEDED (c);          // S_FALSE tambem precisa do CoUninitialize
            ok = (SUCCEEDED (c) || c == RPC_E_CHANGED_MODE) && SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE));
            mfOwned = ok;
        }
        ~MediaFoundationScope()
        {
            if (mfOwned) MFShutdown();
            if (comOwned) CoUninitialize();
        }
        bool ok = false, comOwned = false, mfOwned = false;
    };

    /** O codificador de MP3 do Windows aceita 32, 44,1 e 48 kHz. */
    int encoderRate (double rate)
    {
        for (int r : { 44100, 48000, 32000 })
            if (std::abs (rate - r) < 1.0) return r;
        const double r = std::round (rate);
        return std::fmod (r, 11025.0) == 0.0 ? 44100 : 48000;   // 88,2k -> 44,1k; 96k, 22,05k... -> o mais proximo da familia
    }

    juce::String hex (HRESULT hr) { return "0x" + juce::String::toHexString ((juce::uint32) hr).paddedLeft ('0', 8); }

    /** Pergunta ao Windows quais MP3 ele sabe fazer nesta taxa e canais, e fica com o de taxa de bits mais
        alta ate o alvo (cada versao do codificador tem a sua tabela: mono, por exemplo, nao aceita qualquer uma). */
    ComPtr<IMFMediaType> pickOutputType (int rate, int channels, int targetKbps, int& chosenKbps)
    {
        ComPtr<IMFCollection> types;
        if (FAILED (MFTranscodeGetAudioOutputAvailableTypes (MFAudioFormat_MP3, MFT_ENUM_FLAG_ALL, nullptr, &types)))
            return {};

        ComPtr<IMFMediaType> best;
        UINT32 bestBytes = 0;
        const UINT32 target = (UINT32) targetKbps * 125;
        DWORD count = 0;
        types->GetElementCount (&count);
        for (DWORD i = 0; i < count; ++i)
        {
            ComPtr<IUnknown> unk;
            ComPtr<IMFMediaType> t;
            if (FAILED (types->GetElement (i, &unk)) || FAILED (unk.As (&t))) continue;
            UINT32 r = 0, ch = 0, bytes = 0;
            t->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &r);
            t->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &ch);
            t->GetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bytes);
            if ((int) r != rate || (int) ch != channels || bytes == 0) continue;
            // o maior ate o alvo; se todos passam do alvo, o menor deles
            const bool better = best == nullptr
                             || (bytes <= target && (bestBytes > target || bytes > bestBytes))
                             || (bytes > target && bestBytes > target && bytes < bestBytes);
            if (better) { best = t; bestBytes = bytes; }
        }
        chosenKbps = (int) (bestBytes / 125);
        return best;
    }
}

Result toMp3 (const juce::File& source, const juce::File& destination, const Progress& progress)
{
    Result res;
    res.sourceBytes = source.getSize();
    auto fail = [&res] (const juce::String& why) { res.ok = false; res.error = why; return res; };

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return fail ("Could not read " + source.getFileName());

    const double srcRate = reader->sampleRate;
    const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
    const int rate = encoderRate (srcRate);
    int kbps = 0;
    const juce::int64 totalFrames = (juce::int64) std::ceil ((double) reader->lengthInSamples * rate / srcRate);

    MediaFoundationScope mf;
    if (! mf.ok) return fail ("Windows audio encoder (Media Foundation) is not available");

    // escreve num arquivo provisorio: cancelado ou com erro, nao sobra MP3 pela metade
    const auto partial = destination.getSiblingFile (destination.getFileNameWithoutExtension() + ".exporting.mp3");
    partial.deleteFile();
    struct RemovePartial { juce::File f; bool keep = false; ~RemovePartial() { if (! keep) f.deleteFile(); } } cleanup { partial };

    HRESULT hr = S_OK;
    auto check = [&hr] (HRESULT h) { hr = h; return SUCCEEDED (h); };

    ComPtr<IMFAttributes> attrs;
    if (! check (MFCreateAttributes (&attrs, 2))
        || ! check (attrs->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MP3)))
        return fail ("Could not start the MP3 encoder (" + hex (hr) + ")");

    ComPtr<IMFSinkWriter> writer;
    if (! check (MFCreateSinkWriterFromURL (partial.getFullPathName().toWideCharPointer(), nullptr, attrs.Get(), &writer)))
        return fail ("Could not create " + destination.getFileName() + " (" + hex (hr) + ")");

    auto outType = pickOutputType (rate, channels, channels == 2 ? 256 : 160, kbps);
    if (outType == nullptr)
        return fail ("This PC has no MP3 encoder for " + juce::String (rate) + " Hz, " + juce::String (channels) + " ch");
    res.kbps = kbps;

    ComPtr<IMFMediaType> inType;
    DWORD stream = 0;
    const bool typesOk =
           check (writer->AddStream (outType.Get(), &stream))
        && check (MFCreateMediaType (&inType))
        && check (inType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio))
        && check (inType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM))
        && check (inType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) rate))
        && check (inType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, (UINT32) channels))
        && check (inType->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16))
        && check (inType->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, (UINT32) channels * 2))
        && check (inType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) (rate * channels * 2)))
        && check (inType->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE))
        && check (writer->SetInputMediaType (stream, inType.Get(), nullptr))
        && check (writer->BeginWriting());
    if (! typesOk)
        return fail ("The MP3 encoder refused this recording (" + juce::String (rate) + " Hz, "
                     + juce::String (channels) + " ch, " + hex (hr) + ")");

    // leitura: direto do arquivo, ou convertendo a taxa
    juce::AudioFormatReaderSource fileSource (reader.get(), false);
    juce::ResamplingAudioSource resampler (&fileSource, false, channels);
    const bool resample = std::abs (srcRate - rate) >= 1.0;
    constexpr int block = 8192;
    if (resample)
    {
        resampler.setResamplingRatio (srcRate / rate);
        resampler.prepareToPlay (block, rate);
    }

    juce::AudioBuffer<float> buf (channels, block);
    juce::Random dither (0x5eed);
    juce::int64 done = 0;
    float lastReported = -1.0f;

    while (done < totalFrames)
    {
        const int n = (int) juce::jmin<juce::int64> (block, totalFrames - done);
        buf.clear();
        if (resample)
            resampler.getNextAudioBlock (juce::AudioSourceChannelInfo (&buf, 0, n));
        else
            reader->read (&buf, 0, n, done, true, channels > 1);

        ComPtr<IMFMediaBuffer> mbuf;
        ComPtr<IMFSample> sample;
        const DWORD bytes = (DWORD) (n * channels * 2);
        BYTE* data = nullptr;
        if (! check (MFCreateMemoryBuffer (bytes, &mbuf)) || ! check (mbuf->Lock (&data, nullptr, nullptr)))
            return fail ("Out of memory while exporting");

        // 16 bits com dither triangular (o codificador pede 16 bits)
        auto* out = reinterpret_cast<int16_t*> (data);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < channels; ++c)
            {
                const float tpdf = (dither.nextFloat() - dither.nextFloat()) / 32768.0f;
                const float v = juce::jlimit (-1.0f, 1.0f, buf.getSample (c, i) + tpdf);
                *out++ = (int16_t) std::lrint (v * 32767.0f);
            }

        mbuf->Unlock();
        const LONGLONG t0 = (LONGLONG) (done * 10000000 / rate);
        const LONGLONG t1 = (LONGLONG) ((done + n) * 10000000 / rate);
        if (! check (mbuf->SetCurrentLength (bytes))
            || ! check (MFCreateSample (&sample))
            || ! check (sample->AddBuffer (mbuf.Get()))
            || ! check (sample->SetSampleTime (t0))
            || ! check (sample->SetSampleDuration (t1 - t0))
            || ! check (writer->WriteSample (stream, sample.Get())))
            return fail ("The MP3 encoder stopped (" + hex (hr) + ")");

        done += n;
        const float p = (float) done / (float) totalFrames;
        if (progress && (p - lastReported >= 0.01f || done >= totalFrames))
        {
            lastReported = p;
            if (! progress (p)) return fail ("Cancelled");
        }
    }

    if (! check (writer->Finalize()))
        return fail ("Could not finish " + destination.getFileName() + " (" + hex (hr) + ")");
    writer.Reset();

    if (destination.exists() && ! destination.deleteFile())
        return fail (destination.getFileName() + " is open in another program");
    if (! partial.moveFileTo (destination))
        return fail ("Could not save " + destination.getFileName());

    cleanup.keep = true;
    res.ok = true;
    res.file = destination;
    res.bytes = destination.getSize();
    return res;
}
} // namespace timbre::RecordingExport
