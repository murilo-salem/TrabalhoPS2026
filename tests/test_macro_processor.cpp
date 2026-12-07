#include "assembler.hpp"
#include "macro_processor.hpp"
#include "sicxe.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
// check mantém as verificações ativas inclusive em builds Release, ao contrário
// de assert, que pode ser removido quando NDEBUG está definido.
void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Executa um cenário inválido e confirma que o diagnóstico contém a informação
// relevante. Também falha se o processador aceitar o fonte por engano.
void expect_error(const MacroProcessor& processor, const std::string& source, const std::string& part) {
    try { processor.process(source); }
    catch (const std::exception& error) {
        check(std::string(error.what()).find(part)!=std::string::npos,"diagnóstico inesperado: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("erro esperado: " + part);
}
}

int main() {
    try {
        // Cada chamada de process começa com uma tabela de macros vazia.
        MacroProcessor processor;

        // Uma chamada comum é retirada do fonte e substituída pelo corpo com
        // os parâmetros posicionais aplicados.
        const std::string simple=processor.process(
            "INCR MACRO &DEST,&VAL=1\n"
            "      LDA &DEST\n"
            "      ADD #&VAL\n"
            "      STA &DEST\n"
            "      MEND\n"
            "P START 0\n"
            "      INCR VALUE,2\n"
            "      RSUB\n"
            "VALUE WORD 3\n"
            "      END P\n");
        check(simple.find("MACRO")==std::string::npos && simple.find("MEND")==std::string::npos,"diretivas removidas");
        check(simple.find("LDA VALUE")!=std::string::npos && simple.find("ADD #2")!=std::string::npos,"substituição de argumentos");

        // DOUBLE chama INCR dentro do próprio corpo: a expansão recursiva de
        // chamadas deve gerar duas cópias sem deixar chamadas de macro no fonte.
        const std::string nested_call=processor.process(
            "INCR MACRO &DEST\n"
            "      LDA &DEST\n"
            "      ADD #1\n"
            "      STA &DEST\n"
            "      MEND\n"
            "DOUBLE MACRO &DEST\n"
            "      INCR &DEST\n"
            "      INCR &DEST\n"
            "      MEND\n"
            "P START 0\n"
            "      DOUBLE VALUE\n"
            "      RSUB\n"
            "VALUE WORD 0\n"
            "      END P\n");
        const auto first=nested_call.find("LDA VALUE");
        // Encontrar a instrução duas vezes comprova que as duas chamadas INCR
        // existentes dentro de DOUBLE foram efetivamente expandidas.
        check(first!=std::string::npos && nested_call.find("LDA VALUE",first+1)!=std::string::npos,"chamadas aninhadas");

        // A definição INNER só é instalada quando OUTER é expandida. O corpo
        // da macro interna também recebe o parâmetro da macro externa.
        const std::string nested_definition=processor.process(
            "OUTER MACRO &STEP\n"
            "INNER MACRO &DEST\n"
            "      LDA &DEST\n"
            "      ADD #&STEP\n"
            "      STA &DEST\n"
            "      MEND\n"
            "      INNER VALUE\n"
            "      MEND\n"
            "P START 0\n"
            "      OUTER 4\n"
            "      INNER OTHER\n"
            "      RSUB\n"
            "VALUE WORD 1\n"
            "OTHER WORD 2\n"
            "      END P\n");
        check(nested_definition.find("ADD #4")!=std::string::npos && nested_definition.find("LDA OTHER")!=std::string::npos,"definição aninhada");
        // Reutilizar &X na definição interna não deve capturar o argumento de
        // OUTER; chamadas sucessivas também precisam redefinir INNER corretamente.
        const std::string shadowed=processor.process(
            "OUTER MACRO &X\nINNER MACRO &X\n LDA #&X\n MEND\n INNER 2\n MEND\n"
            "P START 0\n OUTER 1\n OUTER 3\n RSUB\n END P\n");
        const auto first_inner=shadowed.find("LDA #2");
        check(first_inner!=std::string::npos && shadowed.find("LDA #2",first_inner+1)!=std::string::npos,
              "parâmetros locais e redefinição aninhada");

        // O resultado do pré-processamento deve continuar sendo aceito pelo
        // montador e executável pela máquina já existente.
        const auto assembled=Assembler().assemble(simple);
        SicXe machine;
        machine.load(assembled.object);
        machine.run(20);
        check(machine.error().empty() && machine.word(12)==5,"integração macro, montador e executor");

        // Falhas estruturais devem ser detectadas ainda no pré-processamento,
        // antes de qualquer uma das duas passagens do montador.
        expect_error(processor,"A MACRO &X\n A &X\n MEND\nP START 0\n A 1\n END P\n","recursiva");
        expect_error(processor,"A MACRO &X\n LDA &X\nP START 0\n END P\n","MEND ausente");
        expect_error(processor,"A MACRO &X\n LDA &X\n MEND\nP START 0\n A\n END P\n","argumento ausente");

        // A API baseada em arquivo deve criar exatamente o nome solicitado.
        const auto directory=std::filesystem::temp_directory_path()/"sicxe_macro_processor_test";
        std::filesystem::create_directories(directory);
        const auto input=directory/"entrada.asm";
        const auto output=directory/"MASMAPRG.ASM";
        {
            std::ofstream file(input);
            file<<"P START 0\n RSUB\n END P\n";
        }
        const std::string file_result=processor.process_file(input,output);
        // O conteúdo salvo precisa ser idêntico ao texto devolvido pela API.
        std::ifstream generated(output);
        const std::string saved((std::istreambuf_iterator<char>(generated)),std::istreambuf_iterator<char>());
        check(std::filesystem::exists(output) && saved==file_result,"geração de MASMAPRG.ASM");
        // O diretório temporário impede que o teste deixe artefatos no projeto.
        std::filesystem::remove_all(directory);

        std::cout<<"Macros: passagem única, aninhamentos e MASMAPRG.ASM verificados.\n";
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
