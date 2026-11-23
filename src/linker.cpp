#include "linker.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

// PARTE 2 — leitura e interpretação dos registros e operações sobre campos.
namespace {
std::string trim(std::string text) {
    const auto begin=text.find_first_not_of(" \t\r\n");
    return begin==std::string::npos ? "" : text.substr(begin,text.find_last_not_of(" \t\r\n")-begin+1);
}
std::string name(std::string value) {
    value=trim(value);
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){ return char(std::toupper(c)); });
    if (value.empty() || value.size()>6) throw std::runtime_error("Nome de símbolo inválido: " + value);
    return value;
}
uint32_t hex(const std::string& text) {
    if (text.empty()) throw std::runtime_error("Campo hexadecimal vazio");
    uint64_t value=0;
    for (unsigned char ch:text) {
        if (!std::isxdigit(ch)) throw std::runtime_error("Hexadecimal inválido: " + text);
        value=value*16+(std::isdigit(ch)?ch-'0':std::toupper(ch)-'A'+10);
        if (value>0xffffffffu) throw std::runtime_error("Número hexadecimal grande demais");
    }
    return uint32_t(value);
}
std::string hx(uint32_t value, int digits) {
    std::ostringstream out; out<<std::uppercase<<std::hex<<std::setw(digits)<<std::setfill('0')<<value; return out.str();
}
struct Record { char type; std::vector<std::string> f; };
Record record(const std::string& line) {
    if (line.empty()) throw std::runtime_error("Registro vazio");
    Record out{char(std::toupper(static_cast<unsigned char>(line[0]))),{}};
    if (line.find('^')!=std::string::npos) {
        std::stringstream in(line.substr(line.size()>1 && line[1]=='^'?2:1)); std::string field;
        while (std::getline(in,field,'^')) out.f.push_back(trim(field));
        return out;
    }
    const std::string rest=line.substr(1);
    auto take=[&](size_t at,size_t count){ return trim(rest.substr(at,count)); };
    switch(out.type) {
        case 'H': out.f={take(0,6),take(6,6),take(12,6)}; break;
        case 'T': out.f={take(0,6),take(6,2),take(8,rest.size())}; break;
        case 'M': out.f={take(0,6),take(6,2),take(8,rest.size())}; break;
        case 'E': out.f={take(0,6)}; break;
        case 'D': case 'R': for(size_t at=0;at<rest.size();at+=out.type=='D'?12:6) out.f.push_back(take(at,out.type=='D'?12:6)); break;
        default: throw std::runtime_error("Tipo de registro não suportado pelo ligador");
    }
    return out;
}
struct Modification { uint32_t at; uint32_t digits; std::string expression; };
struct Section { std::string id; uint32_t origin=0,length=0,base=0; std::map<std::string,uint32_t> definitions; std::vector<std::string> references; std::vector<Record> text; std::vector<Modification> modifications; bool has_end=false; uint32_t entry=0; };
uint64_t get_field(const std::vector<uint8_t>& memory,uint32_t at,uint32_t digits) {
    const uint32_t bytes=(digits+1)/2; uint64_t value=0;
    for(uint32_t i=0;i<bytes;++i) value=(value<<8)|memory.at(at+i);
    return value;
}
void put_field(std::vector<uint8_t>& memory,uint32_t at,uint32_t digits,uint64_t value) {
    const uint32_t bytes=(digits+1)/2, bits=digits*4; const uint64_t mask=(1ULL<<bits)-1;
    uint64_t raw=get_field(memory,at,digits); raw=(raw&~mask)|(value&mask);
    for(uint32_t i=bytes;i>0;--i) { memory.at(at+i-1)=uint8_t(raw); raw>>=8; }
}
}

// PARTE 3 — primeira passagem: lê as seções, monta a ESTAB e atribui bases.
Linker::Result Linker::link(const std::string& object,uint32_t address,Mode mode) const {
    std::vector<Section> sections; Section* current=nullptr;
    std::istringstream input(object); std::string line;
    while(std::getline(input,line)) {
        line=trim(line); if(line.empty() || line[0]=='.') continue; Record r=record(line);
        if(r.type=='H') {
            if(r.f.size()!=3) throw std::runtime_error("Registro H incompleto");
            sections.push_back({}); current=&sections.back(); current->id=name(r.f[0]); current->origin=hex(r.f[1]); current->length=hex(r.f[2]);
            if(!current->length) throw std::runtime_error("Seção de controle vazia");
        } else {
            if(!current) throw std::runtime_error("Registro antes de H");
            if(current->has_end) throw std::runtime_error("Registro após E");
            if(r.type=='D') {
                // Em registros com ^, D alterna nome/endereço; no formato fixo,
                // cada campo já contém o par de 12 caracteres.
                const bool separated=r.f.size()%2==0 && !r.f.empty() && r.f[0].size()<=6;
                const size_t count=separated?r.f.size()/2:r.f.size();
                for(size_t i=0;i<count;++i) { const std::string pair=separated?r.f[i*2]+r.f[i*2+1]:r.f[i]; if(pair.size()<7) throw std::runtime_error("Registro D incompleto"); const std::string symbol=name(separated?r.f[i*2]:pair.substr(0,6));
                    const uint32_t value=hex(separated?r.f[i*2+1]:pair.substr(6,6)); if(current->definitions.count(symbol)) throw std::runtime_error("Símbolo externo duplicado: "+symbol); current->definitions[symbol]=value; }
            } else if(r.type=='R') {
                for(const auto& symbol:r.f) current->references.push_back(name(symbol));
            } else if(r.type=='T') current->text.push_back(r);
            else if(r.type=='M') { if(r.f.size()<2) throw std::runtime_error("Registro M incompleto"); const uint32_t digits=hex(r.f[1].substr(0,2));
                const std::string expression=r.f[1].size()>2?r.f[1].substr(2):(r.f.size()>2?r.f[2]:""); current->modifications.push_back({hex(r.f[0]),digits,trim(expression)}); }
            else if(r.type=='E') { current->has_end=true; current->entry=r.f.empty()||r.f[0].empty()?current->origin:hex(r.f[0]); }
            else throw std::runtime_error("Registro inválido no objeto");
        }
    }
    if(sections.empty()) throw std::runtime_error("Nenhuma seção de controle");
    uint64_t cursor=mode==Mode::Relocating?address:0; std::map<std::string,uint32_t> estab;
    for(auto& s:sections) {
        if(!s.has_end) throw std::runtime_error("Registro E ausente em "+s.id);
        if(estab.count(s.id)) throw std::runtime_error("Seção de controle duplicada: "+s.id);
        if(cursor+s.length>0x100000) throw std::runtime_error("Programa ligado não cabe na memória");
        s.base=uint32_t(cursor); estab[s.id]=s.base;
        for(const auto& item:s.definitions) { if(item.second<s.origin || uint64_t(item.second)>=uint64_t(s.origin)+s.length) throw std::runtime_error("Definição D fora da seção: "+item.first);
            if(estab.count(item.first)) throw std::runtime_error("Símbolo externo duplicado: "+item.first); estab[item.first]=s.base+(item.second-s.origin); }
        cursor+=s.length;
    }
    for(const auto& s:sections) for(const auto& symbol:s.references) if(!estab.count(symbol)) throw std::runtime_error("Símbolo externo não definido: "+symbol);

    // PARTE 4 — segunda passagem e geração do objeto ligado.
    // Posiciona T e aplica M com a ESTAB completa.
    const uint32_t total=uint32_t(cursor-(mode==Mode::Relocating?address:0));
    std::vector<uint8_t> memory(total,0); uint32_t entry=sections.front().base;
    // Um mesmo campo pode ter vários M (+A e -B, por exemplo). Guardamos o
    // coeficiente de relocação para não emitir vários +LINKED indevidos.
    std::map<std::pair<uint32_t,uint32_t>,int> residual;
    for(size_t si=0;si<sections.size();++si) { const auto& s=sections[si];
        if(s.entry<s.origin || uint64_t(s.entry)>=uint64_t(s.origin)+s.length) throw std::runtime_error("Entrada E fora da seção: "+s.id);
        if(si==0) entry=s.base+(s.entry-s.origin);
        for(const auto& r:s.text) { if(r.f.size()<3) throw std::runtime_error("Registro T incompleto"); const uint32_t old=hex(r.f[0]), count=hex(r.f[1]); std::string data; for(size_t i=2;i<r.f.size();++i)data+=r.f[i];
            if(count>30 || data.size()!=count*2 || old<s.origin || uint64_t(old)+count>uint64_t(s.origin)+s.length) throw std::runtime_error("Tamanho inválido no registro T");
            uint32_t at=s.base-(mode==Mode::Relocating?address:0)+(old-s.origin); for(uint32_t i=0;i<count;++i) memory.at(at+i)=uint8_t(hex(data.substr(i*2,2))); }
        for(const auto& m:s.modifications) { if(!m.digits || m.digits>6 || m.at<s.origin || uint64_t(m.at)+(m.digits+1)/2>uint64_t(s.origin)+s.length) throw std::runtime_error("Campo inválido no registro M");
            const uint32_t at=s.base-(mode==Mode::Relocating?address:0)+(m.at-s.origin); int64_t change=0;
            if(m.expression.empty()) change=int64_t(s.base)-s.origin;
            else { const char sign=m.expression[0]; const std::string symbol=name(m.expression.substr(1)); if(sign!='+' && sign!='-') throw std::runtime_error("Expressão M inválida");
                if(symbol!=s.id && std::find(s.references.begin(),s.references.end(),symbol)==s.references.end()) throw std::runtime_error("Símbolo não declarado em R: "+symbol);
                const int64_t value=symbol==s.id ? int64_t(s.base)-s.origin : estab.at(symbol); change=(sign=='+')?value:-value; }
            put_field(memory,at,m.digits,get_field(memory,at,m.digits)+change);
            if(mode==Mode::Relocatable) residual[{at,m.digits}]+=m.expression.empty()||m.expression[0]=='+'?1:-1;
        }
    }

    // Gera o objeto absoluto ou preserva as modificações residuais
    // necessárias para a relocação final pelo carregador relocador.
    const std::string program="LINKED"; const uint32_t origin=mode==Mode::Relocating?address:0;
    std::ostringstream out; out<<"H^"<<program<<'^'<<hx(origin,6)<<'^'<<hx(total,6)<<'\n';
    for(uint32_t at=0;at<total;) { uint32_t count=std::min(30u,total-at); out<<"T^"<<hx(origin+at,6)<<'^'<<hx(count,2)<<'^'; for(uint32_t i=0;i<count;++i) out<<hx(memory[at+i],2); out<<'\n'; at+=count; }
    if(mode==Mode::Relocatable) for(const auto& item:residual) {
        const char sign=item.second<0?'-':'+';
        for(int n=0;n<std::abs(item.second);++n) out<<"M^"<<hx(item.first.first,6)<<'^'<<hx(item.first.second,2)<<sign<<program<<'\n';
    }
    out<<"E^"<<hx(entry,6)<<'\n';

    // Publica o resultado único para o carregador correspondente.
    return {out.str(),entry,total};
}
