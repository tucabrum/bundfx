#pragma once

#include <memory>
#include <string>

namespace timbre
{
/** Uma captura NAM (Neural Amp Modeler, arquivo .nam) pronta para tocar.
    Fica isolada atras desta interface simples porque o NAM e o Eigen sao compilados a parte
    (C++20) numa biblioteca propria. Se a placa roda numa taxa diferente da captura (ex.: 44,1 kHz
    com uma captura de 48 kHz), o sinal e convertido para a taxa da captura e de volta. */
class NamModel
{
public:
    /** Carrega e aquece o modelo (lento: chame fora da thread de audio). Em caso de erro devolve
        nullptr e preenche error. */
    static std::unique_ptr<NamModel> load (const std::wstring& path, double deviceRate, int maxBlock, std::string& error);
    ~NamModel();

    /** Ajusta a taxa/bloco da placa (aloca e reaquece: fora da thread de audio). */
    void prepare (double deviceRate, int maxBlock);
    /** Thread de audio: mono, in e out podem ser o mesmo ponteiro. n <= maxBlock. */
    void process (const float* in, float* out, int n) noexcept;
    void reset() noexcept;

    double getModelRate() const noexcept;
    bool isResampling() const noexcept;
    /** Ganho que leva a saida do modelo ao volume de referencia (-18 dB), se o arquivo informa. */
    float getNormalisationGain() const noexcept;
    /** Arquitetura do modelo ("WaveNet", "LSTM"...) e metadados do arquivo, se houver. */
    std::string getDescription() const;

private:
    NamModel();
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace timbre
