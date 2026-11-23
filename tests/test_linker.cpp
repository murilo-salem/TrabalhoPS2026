// PARTE 5 — testes de ligação, relocação e diagnóstico de símbolo externo.
#include "linker.hpp"
#include "sicxe.hpp"
#include <iostream>
#include <stdexcept>

namespace { void check(bool ok,const std::string& text) { if(!ok) throw std::runtime_error(text); } }
int main() {
    try {
        // MAIN chama a rotina externa SUB; SUB define seu endereço com D.
        const std::string modules=
            "H^MAIN^000000^000007\nR^SUB\nT^000000^07^4B1000004F0000\nM^000001^05+SUB\nE^000000\n"
            "H^SUBSEC^000000^000006\nD^SUB^000000\nT^000000^06^01002A4F0000\nE^000000\n";
        Linker linker;
        const auto absolute=linker.link(modules,0x1000,Linker::Mode::Relocating);
        check(absolute.length==13 && absolute.entry==0x1000,"ESTAB e entrada absoluta");
        check(absolute.object.find("\nM^")==std::string::npos,"ligador-relocador eliminou M");
        SicXe machine; machine.load(absolute.object,0x1000); machine.run(10);
        check(machine.halted() && machine.error().empty() && machine.reg(SicXe::A)==42,"ligação externa executável");
        const auto relocatable=linker.link(modules,0,Linker::Mode::Relocatable);
        check(relocatable.object.find("M^000001^05+LINKED")!=std::string::npos,"M residual para carregador relocador");
        machine.load(relocatable.object,0x2000); machine.run(10);
        check(machine.halted() && machine.error().empty() && machine.reg(SicXe::A)==42,"objeto relocável executável");
        bool failed=false; try { linker.link("H^A^000000^000001\nR^NOPE\nT^000000^01^00\nE^000000\n"); } catch(const std::runtime_error&) { failed=true; }
        check(failed,"externo indefinido rejeitado");
        std::cout<<"Ligador: duas passagens, ESTAB e dois modos OK.\n";
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
