#pragma once
#include <cstdint>
#include <string>

// Liga seções objeto SIC/XE sem alterar o estado da máquina. As seções usam
// registros separados por ^: H/D/R/T/M/B/E; cada seção termina com E.
// A saída é uma seção única, adequada à API SicXe::load.
class Linker {
public:
    // Interface também usada por integrações que precisam dos metadados de
    // entrada e comprimento sem reinterpretar o texto objeto.
    enum class Mode { Relocating, Relocatable };
    struct Result { std::string object; uint32_t entry = 0; uint32_t length = 0; };
    Result link(const std::string& object, uint32_t address, Mode mode) const;
    // Em modo relocável, address é ignorado e M/B preservam a contribuição
    // da base de carga. Em modo absoluto, address é a base final e o cabeçalho
    // recebe o marcador A, que obriga o carregador a usar essa mesma origem.
    // Erros de sintaxe, limites ou símbolos são comunicados por exceção.
    std::string link(const std::string& object, bool absolute = false, uint32_t address = 0) const;
};
