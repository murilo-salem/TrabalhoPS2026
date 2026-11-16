#pragma once

#include <filesystem>
#include <string>

// ============================================================================
// PARTE 4 - INTERFACE PÚBLICA DO PROCESSADOR DE MACROS
// O cabeçalho expõe as três formas de uso para o módulo integrador: somente em
// memória, texto para arquivo e arquivo de entrada para arquivo de saída.
// ============================================================================

// Pré-processador de macros SIC/XE em uma passagem. As definições são
// registradas quando aparecem e as chamadas são expandidas imediatamente. A
// classe não mantém estado entre chamadas: cada processamento cria uma nova
// tabela de macros, evitando que um programa contamine o programa seguinte.
class MacroProcessor {
public:
    // Expande um texto em memória sem criar arquivos. É útil para testes e para
    // integrações que desejem controlar a persistência do resultado.
    std::string process(const std::string& source) const;

    // Expande um texto já carregado e grava o fonte intermediário. Por padrão,
    // o nome atende diretamente à exigência de saída MASMAPRG.ASM.
    std::string process_to_file(
        const std::string& source,
        const std::filesystem::path& output = "MASMAPRG.ASM") const;

    // Lê o arquivo fonte indicado, expande suas macros e grava o resultado. O
    // caminho de saída pode ser alterado apenas para testes ou integração.
    std::string process_file(
        const std::filesystem::path& input,
        const std::filesystem::path& output = "MASMAPRG.ASM") const;
};
