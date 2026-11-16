#include "macro_processor.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
std::string trim(std::string value) {
    const auto first=value.find_first_not_of(" \t\r\n");
    if (first==std::string::npos) return "";
    return value.substr(first,value.find_last_not_of(" \t\r\n")-first+1);
}

std::string upper(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char ch){ return char(std::toupper(ch)); });
    return value;
}

[[noreturn]] void fail(size_t line, const std::string& message) {
    throw std::runtime_error("Linha " + std::to_string(line) + ": " + message);
}

// A lista permite distinguir uma operação sem rótulo de "ROTULO OPERAÇÃO"
// mesmo no formato livre usado pela interface.
bool assembly_word(std::string value) {
    if (!value.empty() && value[0]=='+') value.erase(value.begin());
    value=upper(value);
    static const std::set<std::string> words={
        "ADD","ADDR","AND","CLEAR","COMP","COMPR","DIV","DIVR","J","JEQ","JGT","JLT","JSUB",
        "LDA","LDB","LDCH","LDL","LDS","LDT","LDX","MUL","MULR","OR","RMO","RSUB","SHIFTL",
        "SHIFTR","STA","STB","STCH","STL","STS","STT","STX","SUB","SUBR","TIX","TIXR",
        "START","END","BYTE","WORD","RESB","RESW","BASE","NOBASE","MACRO","MEND"
    };
    return words.count(value)>0;
}

struct SourceLine {
    std::string text;
    size_t number=0;
};

struct ParsedLine {
    std::string label, operation, operand;
    bool ignored=false;
};

// Nomes de macros já conhecidos também contam como operações. Isso permite
// reconhecer tanto "MACRO ARG" quanto "ROTULO MACRO ARG".
ParsedLine parse_line(const std::string& text, const std::map<std::string,struct Macro>& macros);

struct Formal {
    std::string name;
    std::string default_value;
    bool has_default=false;
};

struct Macro {
    std::string name;
    std::vector<Formal> formals;
    std::vector<SourceLine> body;
};

ParsedLine parse_line(const std::string& text, const std::map<std::string,Macro>& macros) {
    ParsedLine result;
    const std::string clean=trim(text);
    if (clean.empty() || clean[0]=='.') { result.ignored=true; return result; }

    std::istringstream stream(clean);
    std::string first,second;
    stream>>first;
    const bool indented=!text.empty() && std::isspace(static_cast<unsigned char>(text[0]));
    std::string normalized=upper(first);
    if (!normalized.empty() && normalized[0]=='+') normalized.erase(normalized.begin());
    const bool first_is_operation=assembly_word(first) || macros.count(normalized)>0;

    size_t operation_position=0;
    if (indented || first_is_operation) {
        result.operation=upper(first);
        operation_position=clean.find(first);
    } else {
        result.label=upper(first);
        if (!(stream>>second)) throw std::runtime_error("operação ausente após " + first);
        result.operation=upper(second);
        operation_position=clean.find(second,clean.find(first)+first.size());
    }
    result.operand=trim(clean.substr(operation_position+(result.label.empty()?first.size():second.size())));
    return result;
}

// Vírgulas dentro de constantes entre apóstrofos não separam argumentos.
std::vector<std::string> split_arguments(const std::string& text, size_t line) {
    std::vector<std::string> result;
    std::string current;
    bool quoted=false;
    for (char ch : text) {
        if (ch=='\'') quoted=!quoted;
        if (ch==',' && !quoted) { result.push_back(trim(current)); current.clear(); }
        else current+=ch;
    }
    if (quoted) fail(line,"apóstrofo sem fechamento em argumentos de macro");
    if (!current.empty() || !text.empty()) result.push_back(trim(current));
    if (result.size()==1 && result[0].empty()) result.clear();
    return result;
}

std::string parameter_name(const std::string& text, size_t line) {
    const std::string name=upper(trim(text));
    if (name.size()<2 || name[0]!='&') fail(line,"parâmetro formal deve iniciar com &: " + text);
    for (size_t i=1;i<name.size();++i)
        if (!std::isalnum(static_cast<unsigned char>(name[i])) && name[i]!='_') fail(line,"nome de parâmetro inválido: " + text);
    return name;
}

// Aceita as duas formas usuais: "NOME MACRO &A" e "MACRO NOME &A".
Macro macro_header(const ParsedLine& line, size_t number) {
    Macro macro;
    std::string formal_text;
    if (!line.label.empty()) {
        macro.name=line.label;
        formal_text=line.operand;
    } else {
        std::string value=trim(line.operand);
        const auto separator=value.find_first_of(" \t,");
        macro.name=upper(value.substr(0,separator));
        if (separator!=std::string::npos) formal_text=trim(value.substr(separator+(value[separator]==',' ? 1 : 0)));
    }
    if (macro.name.empty()) fail(number,"nome da macro ausente");
    if (assembly_word(macro.name)) fail(number,"nome de macro reservado: " + macro.name);

    std::set<std::string> names;
    for (const std::string& item : split_arguments(formal_text,number)) {
        const auto equal=item.find('=');
        Formal formal;
        formal.name=parameter_name(item.substr(0,equal),number);
        if (!names.insert(formal.name).second) fail(number,"parâmetro formal duplicado: " + formal.name);
        if (equal!=std::string::npos) { formal.has_default=true; formal.default_value=trim(item.substr(equal+1)); }
        macro.formals.push_back(std::move(formal));
    }
    return macro;
}

using Arguments=std::map<std::string,std::string>;

Arguments bind_arguments(const Macro& macro, const std::string& actual_text, size_t line) {
    Arguments result;
    const auto actuals=split_arguments(actual_text,line);
    size_t positional=0;
    bool saw_keyword=false;
    for (const std::string& actual : actuals) {
        const auto equal=actual.find('=');
        if (equal!=std::string::npos && !actual.empty() && actual[0]=='&') {
            saw_keyword=true;
            const std::string name=parameter_name(actual.substr(0,equal),line);
            const auto formal=std::find_if(macro.formals.begin(),macro.formals.end(),[&](const Formal& item){return item.name==name;});
            if (formal==macro.formals.end()) fail(line,"parâmetro desconhecido em " + macro.name + ": " + name);
            if (result.count(name)) fail(line,"argumento repetido: " + name);
            result[name]=trim(actual.substr(equal+1));
        } else {
            if (saw_keyword) fail(line,"argumento posicional após argumento nomeado em " + macro.name);
            while (positional<macro.formals.size() && result.count(macro.formals[positional].name)) ++positional;
            if (positional>=macro.formals.size()) fail(line,"argumentos demais na chamada de " + macro.name);
            result[macro.formals[positional++].name]=actual;
        }
    }
    for (const Formal& formal : macro.formals) {
        if (result.count(formal.name)) continue;
        if (!formal.has_default) fail(line,"argumento ausente para " + formal.name + " em " + macro.name);
        result[formal.name]=formal.default_value;
    }
    return result;
}

// Substitui somente identificadores iniciados por &, evitando que &A altere
// acidentalmente um parâmetro maior como &ADDR.
std::string substitute(const std::string& text, const Arguments& arguments) {
    std::string result;
    for (size_t i=0;i<text.size();) {
        if (text[i]!='&') { result+=text[i++]; continue; }
        size_t end=i+1;
        while (end<text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end]=='_')) ++end;
        const std::string key=upper(text.substr(i,end-i));
        const auto found=arguments.find(key);
        if (found==arguments.end()) result+=text.substr(i,end-i);
        else result+=found->second;
        i=end;
    }
    return result;
}

class Expansion {
public:
    std::string run(const std::string& source) {
        std::vector<SourceLine> lines;
        std::istringstream input(source);
        std::string text;
        size_t number=0;
        while (std::getline(input,text)) lines.push_back({text,++number});
        std::vector<std::string> output;
        process_lines(lines,output,{});
        std::ostringstream result;
        for (const auto& line : output) result<<line<<'\n';
        return result.str();
    }

private:
    std::map<std::string,Macro> macros_;

    // O mesmo percurso trata o fonte principal e corpos expandidos. Assim, uma
    // definição encontrada dentro de outra macro entra na NAMTAB no momento em
    // que a macro externa é chamada, mantendo o processamento em uma passagem.
    void process_lines(const std::vector<SourceLine>& lines, std::vector<std::string>& output, std::vector<std::string> stack) {
        for (size_t index=0;index<lines.size();++index) {
            const SourceLine& source=lines[index];
            ParsedLine line;
            try { line=parse_line(source.text,macros_); }
            catch (const std::exception& error) { fail(source.number,error.what()); }
            if (line.ignored) { output.push_back(source.text); continue; }

            if (line.operation=="MACRO") {
                Macro macro=macro_header(line,source.number);
                size_t level=1;
                for (++index;index<lines.size();++index) {
                    ParsedLine nested;
                    try { nested=parse_line(lines[index].text,macros_); }
                    catch (const std::exception& error) { fail(lines[index].number,error.what()); }
                    if (!nested.ignored && nested.operation=="MACRO") ++level;
                    if (!nested.ignored && nested.operation=="MEND") {
                        if (--level==0) break;
                    }
                    macro.body.push_back(lines[index]);
                }
                if (level!=0) fail(source.number,"MEND ausente para a macro " + macro.name);
                macros_[macro.name]=std::move(macro);
                continue;
            }
            if (line.operation=="MEND") fail(source.number,"MEND sem MACRO correspondente");

            std::string operation=line.operation;
            if (!operation.empty() && operation[0]=='+') operation.erase(operation.begin());
            const auto found=macros_.find(operation);
            if (found==macros_.end()) { output.push_back(source.text); continue; }
            if (std::find(stack.begin(),stack.end(),operation)!=stack.end()) fail(source.number,"chamada recursiva de macro: " + operation);
            if (stack.size()>=100) fail(source.number,"limite de expansão de macros excedido");

            const Arguments arguments=bind_arguments(found->second,line.operand,source.number);
            std::vector<SourceLine> expanded;
            for (const SourceLine& body_line : found->second.body)
                expanded.push_back({substitute(body_line.text,arguments),body_line.number});
            std::vector<std::string> generated;
            auto nested_stack=stack; nested_stack.push_back(operation);
            process_lines(expanded,generated,std::move(nested_stack));

            // Um rótulo colocado na chamada passa para a primeira instrução
            // gerada, desde que o corpo não possua outro rótulo nesse ponto.
            if (!line.label.empty()) {
                auto target=std::find_if(generated.begin(),generated.end(),[&](const std::string& item){return !parse_line(item,macros_).ignored;});
                if (target==generated.end()) fail(source.number,"macro vazia não pode receber rótulo: " + operation);
                const ParsedLine first=parse_line(*target,macros_);
                if (!first.label.empty()) fail(source.number,"rótulo da chamada conflita com rótulo da expansão de " + operation);
                *target=line.label+" "+trim(*target);
            }
            output.insert(output.end(),generated.begin(),generated.end());
        }
    }
};
}

std::string MacroProcessor::process(const std::string& source) const {
    return Expansion().run(source);
}

std::string MacroProcessor::process_to_file(const std::string& source, const std::filesystem::path& output) const {
    const std::string expanded=process(source);
    // Escreve primeiro em arquivo temporário para não deixar uma saída parcial
    // se ocorrer falha durante a gravação.
    const auto temporary=output.string()+".tmp";
    {
        std::ofstream destination(temporary,std::ios::binary|std::ios::trunc);
        if (!destination) throw std::runtime_error("Não foi possível criar " + temporary);
        destination<<expanded;
        if (!destination) throw std::runtime_error("Falha ao gravar " + temporary);
    }
    std::error_code error;
    std::filesystem::rename(temporary,output,error);
    if (error) {
        std::filesystem::remove(output,error);
        error.clear();
        std::filesystem::rename(temporary,output,error);
    }
    if (error) throw std::runtime_error("Não foi possível gerar " + output.string() + ": " + error.message());
    return expanded;
}

std::string MacroProcessor::process_file(const std::filesystem::path& input, const std::filesystem::path& output) const {
    std::ifstream source(input,std::ios::binary);
    if (!source) throw std::runtime_error("Não foi possível abrir o fonte: " + input.string());
    const std::string contents((std::istreambuf_iterator<char>(source)),std::istreambuf_iterator<char>());
    return process_to_file(contents,output);
}
