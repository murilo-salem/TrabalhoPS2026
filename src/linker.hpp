#pragma once

#include <cstdint>
#include <string>

// PARTE 1 — interface e estruturas públicas do ligador de duas passagens.
// Ligador SIC/XE de duas passagens. Recebe uma ou mais seções de controle
// (H/D/R/T/M/E) e resolve referências entre elas antes de produzir um objeto.
class Linker {
public:
    enum class Mode {
        // Endereço final conhecido: entrega objeto absoluto, sem registros M.
        Relocating,
        // Endereço final desconhecido: entrega uma seção relocável, com M.
        Relocatable
    };

    struct Result {
        std::string object;
        uint32_t entry = 0;
        uint32_t length = 0;
    };

    Result link(const std::string& object, uint32_t address = 0,
                Mode mode = Mode::Relocating) const;
};
