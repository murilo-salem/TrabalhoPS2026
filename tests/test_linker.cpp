#include "linker.hpp"
#include "sicxe.hpp"
#include "assembler.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
// Exceções mantêm as verificações ativas também em compilações Release.
void check(bool v,const char* s) { if(!v) throw std::runtime_error(s); }
int main() {
 try {
    // MAIN referencia VALUE, exportado por DATA. A instrução de formato 4
    // acessa o valor após a resolução dos registros R/D/M.
    const std::string input="H^MAIN^000000^000007\nR^VALUE\nT^000000^07^031000004F0000\nM^000001^05+VALUE\nE^000000\n"
                            "H^DATA^000000^000003\nD^VALUE^000000\nT^000000^03^00002A\nE\n";
    Linker l; SicXe machine;
    // A ligação relocável preserva M para aplicação da base durante a carga.
    const auto reloc=l.link(input);
    check(reloc.find("M^000001^05+LINKED")!=std::string::npos,"modificação preservada");
    machine.load(reloc,0x1000); machine.run(4);
    check(machine.error().empty() && machine.reg(SicXe::A)==42,"ligação e relocação tardia");
    // A ligação absoluta resolve a base antecipadamente e deve recusar outra.
    const auto absolute=l.link(input,true,0x1000);
    check(absolute.find("\nM^")==std::string::npos,"objeto absoluto sem modificação");
    machine.load(absolute,0x1000); machine.run(4);
    check(machine.error().empty() && machine.reg(SicXe::A)==42,"ligação e relocação absoluta");
    bool wrong_address=false; try { machine.load(absolute,0x2000); } catch(const std::exception&) {wrong_address=true;}
    check(wrong_address && machine.reg(SicXe::A)==42,"objeto absoluto rejeita endereço incorreto atomicamente");
    // O campo B atravessa bytes e deixa intactos os bits vizinhos.
    const std::string bit_object="H^BITS^000000^000002\nT^000000^02^A005\nB^000000^03^0A^+BITS\nE^000000\n";
    const auto bit_reloc=l.link(bit_object);
    check(bit_reloc.find("B^000000^03^0A^+LINKED")!=std::string::npos,"B preservado pelo ligador");
    machine.load(bit_reloc,1);
    check(machine.byte(1)==0xA0 && machine.byte(2)==0x0D,"B ligado e relocação tardia");
    const auto bit_absolute=l.link(bit_object,true,1);
    machine.load(bit_absolute,1);
    check(machine.byte(1)==0xA0 && machine.byte(2)==0x0D,"B ligado e relocação absoluta");
    // Uma referência externa em B deve chegar ao mesmo resultado nos dois
    // modos, mesmo com base de carga diferente de zero.
    const std::string external_bits="H^MAIN^000000^000002\nR^VALUE\nT^000000^02^A005\nB^000000^03^0A^+VALUE\nE^000000\n"
                                    "H^DATA^000000^000001\nD^VALUE^000000\nT^000000^01^FF\nE\n";
    for (bool absolute_mode:{false,true}) {
        const auto linked_bits=l.link(external_bits,absolute_mode,absolute_mode?0x10:0);
        machine.load(linked_bits,0x10);
        check(machine.byte(0x10)==0xA0 && machine.byte(0x11)==0x95,"B externo com base não nula");
    }
    // Exercita a integração real: EXTDEF/EXTREF são produzidos pelo montador,
    // resolvidos pelo ligador e executados após a carga.
    Assembler assembler;
    const auto main_section=assembler.assemble("MAIN START 0\n EXTREF VALUE\n +LDA VALUE\n RSUB\n END MAIN\n");
    const auto data_section=assembler.assemble("DATA START 0\n EXTDEF VALUE\nVALUE WORD 42\n END DATA\n");
    const auto assembled_link=l.link(main_section.object+data_section.object);
    machine.load(assembled_link,0x1000); machine.run(5);
    check(machine.error().empty() && machine.reg(SicXe::A)==42,"montagem e ligação de EXTDEF/EXTREF");
    const auto absolute_link=l.link(main_section.object+data_section.object,true,0x2000);
    machine.load(absolute_link,0x2000); machine.run(5);
    check(machine.error().empty() && machine.reg(SicXe::A)==42,"referência externa absoluta");
    // Mantém também o contrato da API integrada da outra versão: metadados,
    // modos explícitos e registros com campos fixos.
    const auto api_absolute=l.link(input,0x1000,Linker::Mode::Relocating);
    check(api_absolute.length==10 && api_absolute.entry==0x1000,"metadados da ligação absoluta");
    const auto api_reloc=l.link(input,0,Linker::Mode::Relocatable);
    check(api_reloc.length==10 && api_reloc.entry==0,"metadados da ligação relocável");
    const auto fixed=l.link("HFIXED 000000000003\nT000000034F0000\nE000000\n");
    machine.load(fixed); machine.run(2);
    check(machine.halted() && machine.error().empty(),"registros de campos fixos");
    const auto fixed_external=l.link("HMAIN  000000000007\nRVALUE \nT00000007031000004F0000\nM00000105+VALUE\nE000000\n"
                                     "HDATA  000000000003\nDVALUE 000000\nT0000000300002A\nE\n");
    machine.load(fixed_external,0x1000); machine.run(4);
    check(machine.halted() && machine.error().empty() && machine.reg(SicXe::A)==42,"referências externas em campos fixos");
    bool failed=false; try { l.link("H^A^000000^000003\nR^X\nE\n"); } catch(const std::exception&) {failed=true;}
    check(failed,"símbolo indefinido");
    std::cout<<"Ligador: ligação e relocação verificadas.\n";
 } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
