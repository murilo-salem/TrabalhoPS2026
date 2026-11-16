#pragma once

#include <filesystem>
#include <string>

// Pré-processador de macros SIC/XE em uma passagem. As definições são
// registradas quando aparecem e as chamadas são expandidas imediatamente.
class MacroProcessor {
public:
    // Expande um texto em memória sem criar arquivos.
    std::string process(const std::string& source) const;

    // Expande um texto já carregado e grava o fonte intermediário.
    std::string process_to_file(
        const std::string& source,
        const std::filesystem::path& output = "MASMAPRG.ASM") const;

    // Lê o fonte indicado e grava o resultado no nome exigido pelo trabalho.
    // O caminho de saída pode ser alterado apenas para testes ou integração.
    std::string process_file(
        const std::filesystem::path& input,
        const std::filesystem::path& output = "MASMAPRG.ASM") const;
};
