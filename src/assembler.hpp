#pragma once

#include <cstdint>
#include <map>
#include <string>

struct AssemblyResult {
    // object contém registros SIC/XE; listing preserva a relação com o fonte;
    // symbols associa cada rótulo local normalizado ao endereço da montagem.
    std::string object;
    std::string listing;
    std::map<std::string, uint32_t> symbols;
};

// Montador SIC/XE de duas passagens. A primeira atribui endereços e constrói
// SYMTAB; a segunda escolhe os modos de endereçamento e emite H/D/R/T/M/E.
class Assembler {
public:
    // A operação é independente entre chamadas. Um erro lança exceção sem
    // devolver um objeto parcial; a mensagem identifica a linha quando possível.
    AssemblyResult assemble(const std::string& source) const;
};
