#include "linker.hpp"
#include <algorithm>
#include <cctype>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
// Os registros são textuais, mas os campos numéricos representam valores
// hexadecimais. A normalização de nomes mantém ESTAB sem distinção de caixa.
std::string trim(const std::string& s) {
    const auto a=s.find_first_not_of(" \t\r\n");
    return a==std::string::npos ? "" : s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);
}
std::string upper(std::string s) {
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::toupper(c));}); return s;
}
uint32_t num(const std::string& s) {
    if (s.empty() || s.size()>6) throw std::runtime_error("Campo hexadecimal inválido: "+s);
    uint32_t v=0;
    for (unsigned char c:s) {
        if (!std::isxdigit(c)) throw std::runtime_error("Campo hexadecimal inválido: "+s);
        v=v*16+(std::isdigit(c)?c-'0':std::toupper(c)-'A'+10);
    }
    return v;
}
std::string hx(uint32_t n,int w) { std::ostringstream o; o<<std::uppercase<<std::hex<<std::setfill('0')<<std::setw(w)<<n; return o.str(); }
// offset é a posição da seção na saída combinada, independente de origin,
// que é o endereço usado na montagem do módulo de entrada.
struct Rec { char type; std::vector<std::string> fields; };
struct Section { std::string name; uint32_t origin, length, offset; std::vector<Rec> records; };
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> result; std::stringstream s(line.substr(2)); std::string f;
    while (std::getline(s,f,'^')) result.push_back(trim(f));
    return result;
}
// Além do formato delimitado, aceita os registros de campos fixos do SIC/XE.
std::vector<std::string> fixed_fields(const std::string& line, char type) {
    const std::string rest=line.substr(1);
    auto part=[&](size_t at,size_t count) { return at<rest.size()?trim(rest.substr(at,count)):std::string(); };
    if (type=='H') return {part(0,6),part(6,6),part(12,6)};
    if (type=='T' || type=='M') return {part(0,6),part(6,2),part(8,std::string::npos)};
    if (type=='E') return {part(0,6)};
    std::vector<std::string> result;
    if (type=='D' || type=='R') {
        const size_t size=type=='D'?12:6;
        for(size_t at=0;at<rest.size();at+=size) {
            result.push_back(part(at,6));
            if(type=='D') result.push_back(part(at+6,6));
        }
        return result;
    }
    throw std::runtime_error("Tipo de registro fixo não suportado");
}
void require(bool ok,const std::string& message) { if (!ok) throw std::runtime_error(message); }
}

std::string Linker::link(const std::string& object,bool absolute,uint32_t address) const {
    // Passagem 1: determina os endereços relativos das seções e constrói ESTAB.
    std::vector<Section> sections;
    // ESTAB associa nomes de seções e símbolos externos ao deslocamento no
    // programa ligado. O endereço final de carga ainda não foi aplicado.
    std::map<std::string,uint32_t> estab;
    std::istringstream in(object); std::string line; bool open=false; uint32_t total=0;
    while (std::getline(in,line)) {
        line=trim(line); if (line.empty() || line[0]=='.') continue;
        char type=char(std::toupper(static_cast<unsigned char>(line[0])));
        auto f=line.size()==1?std::vector<std::string>{}:(line[1]=='^'?fields(line):fixed_fields(line,type));
        if (type=='H') {
            require(!open && f.size()==3,"Registro H inválido, objeto absoluto ou seção anterior sem E");
            const auto name=upper(f[0]); const uint32_t origin=num(f[1]), length=num(f[2]);
            require(!name.empty() && name.size()<=6 && length && uint64_t(origin)+length<=0x100000 && uint64_t(total)+length<=0x100000,"Seção inválida");
            require(estab.emplace(name,total).second,"Símbolo externo duplicado: "+name);
            sections.push_back({name,origin,length,total,{}}); total+=length; open=true;
        } else {
            require(open,"Registro fora de seção"); auto& s=sections.back();
            if (type=='D') {
                // D contém pares símbolo/endereço do módulo; converter agora
                // permite resolver tanto referências anteriores quanto futuras.
                require(!f.empty() && f.size()%2==0,"Registro D inválido");
                for (size_t i=0;i<f.size();i+=2) {
                    const auto name=upper(f[i]); uint32_t v=num(f[i+1]);
                    require(!name.empty() && v>=s.origin && v-s.origin<s.length,"Definição externa inválida: "+name);
                    require(estab.emplace(name,s.offset+v-s.origin).second,"Símbolo externo duplicado: "+name);
                }
            } else {
                require(type=='R'||type=='T'||type=='M'||type=='B'||type=='E',"Registro não suportado");
                s.records.push_back({type,f}); if (type=='E') open=false;
            }
        }
    }
    require(!open && !sections.empty(),"Seção incompleta ou objeto vazio");
    require(uint64_t(absolute?address:0)+total<=0x100000,"Programa ligado não cabe na memória");
    // Passagem 2: copia T, resolve referências e calcula os ajustes M. O valor
    // da base final é separado do valor conhecido, permitindo relocação tardia.
    // present diferencia uma reserva sem dados de um byte explicitamente zero;
    // também permite rejeitar sobreposição e modificações de bytes ausentes.
    std::vector<uint8_t> bytes(total,0), present(total,0);
    // M e B são normalizados para um intervalo de bits; bitwise conserva o
    // formato original para a emissão posterior do registro de relocação.
    struct Mod { uint32_t at,offset,bits; int sign; std::string symbol; bool bitwise; };
    std::vector<Mod> mods; uint32_t entry=0; bool first=true;
    for (const auto& s:sections) {
        auto translate=[&](uint32_t v)->uint32_t { require(v>=s.origin && v-s.origin<s.length,"Endereço fora da seção "+s.name); return s.offset+v-s.origin; };
        for (const auto& r:s.records) {
            if (r.type=='R') {
                for (const auto& name:r.fields) require(estab.count(upper(name)),"Símbolo externo não definido: "+name);
            } else if (r.type=='T') {
                require(r.fields.size()>=3,"Registro T inválido"); uint32_t at=translate(num(r.fields[0])), count=num(r.fields[1]);
                std::string data; for(size_t i=2;i<r.fields.size();++i) data+=r.fields[i];
                require(count && count<=30 && data.size()==count*2 && uint64_t(at)+count<=uint64_t(s.offset)+s.length,"Tamanho de T inválido");
                for(uint32_t i=0;i<count;++i) { require(!present[at+i],"Registros T sobrepostos"); bytes[at+i]=uint8_t(num(data.substr(i*2,2))); present[at+i]=1; }
            } else if (r.type=='M') {
                // M mede largura em meios-bytes. Larguras ímpares começam no
                // nibble inferior do primeiro byte, preservando as flags altas.
                require(r.fields.size()>=2 && r.fields.size()<=3 && r.fields[1].size()>=2,"Registro M inválido");
                uint32_t at=translate(num(r.fields[0])), digits=num(r.fields[1].substr(0,2));
                std::string expr=r.fields[1].substr(2); if (expr.empty() && r.fields.size()==3) expr=r.fields[2];
                require(digits>0 && digits<=6 && uint64_t(at)+(digits+1)/2<=uint64_t(s.offset)+s.length,"Campo M inválido");
                int sign=1; std::string symbol=s.name;
                if (!expr.empty()) { require(expr[0]=='+'||expr[0]=='-',"Expressão M inválida"); sign=expr[0]=='+'?1:-1; symbol=upper(trim(expr.substr(1))); }
                require(estab.count(symbol),"Símbolo externo não definido: "+symbol);
                mods.push_back({at,digits%2?4u:0u,digits*4,sign,symbol,false});
            } else if (r.type=='B') {
                // B explicita deslocamento e largura em bits, inclusive campos
                // que atravessam vários bytes ou não começam em um nibble.
                require(r.fields.size()>=3 && r.fields.size()<=4,"Registro B inválido");
                uint32_t at=translate(num(r.fields[0])), offset=num(r.fields[1]), bits=num(r.fields[2]);
                require(offset<=7 && bits>0 && bits<=24 && uint64_t(at)*8+offset+bits<=uint64_t(s.offset+s.length)*8,"Campo B inválido");
                int sign=1; std::string symbol=s.name;
                if (r.fields.size()==4 && !r.fields[3].empty()) {
                    const auto& expr=r.fields[3];
                    require(expr[0]=='+'||expr[0]=='-',"Expressão B inválida");
                    sign=expr[0]=='+'?1:-1; symbol=upper(trim(expr.substr(1)));
                }
                require(estab.count(symbol),"Símbolo externo não definido: "+symbol);
                mods.push_back({at,offset,bits,sign,symbol,true});
            } else if (r.type=='E' && first) {
                if (!r.fields.empty() && !r.fields[0].empty()) entry=translate(num(r.fields[0]));
            }
        }
        first=false;
    }
    // Modificações esperam a cópia de todos os registros T da seção para que a
    // ordem dos registros de entrada não determine o resultado da ligação.
    std::vector<Mod> deferred;
    for (const auto& m:mods) {
        const Section* owner=nullptr;
        for (const auto& s:sections) if(m.at>=s.offset && m.at<s.offset+s.length) { owner=&s; break; }
        require(owner!=nullptr,"Seção de modificação inválida");
        const uint32_t n=(m.offset+m.bits+7)/8;
        for(uint32_t i=0;i<n;++i) require(present[m.at+i],"Modificação refere bytes não definidos");
        uint32_t raw=0;
        for(uint32_t i=0;i<m.bits;++i) { const uint32_t bit=m.offset+i; raw=(raw<<1)|((bytes[m.at+bit/8]>>(7-bit%8))&1u); }
        const uint64_t mask=(1ULL<<m.bits)-1;
        // Uma referência à própria seção segue o contrato do montador atual:
        // seu campo já contém o endereço original e precisa somente do delta.
        int64_t value=estab.at(m.symbol);
        if (m.symbol==owner->name) value-=owner->origin;
        // Cada termo externo contribui com uma base: em modo relocável essa
        // parcela fica em deferred; em modo absoluto já é somada aqui.
        if (absolute) value+=address;
        raw=uint32_t((raw+int64_t(m.sign)*value)&mask);
        for(uint32_t i=0;i<m.bits;++i) {
            const uint32_t bit=m.offset+i; const uint8_t mask_bit=uint8_t(1u<<(7-bit%8));
            auto& byte=bytes[m.at+bit/8];
            byte=uint8_t((byte&~mask_bit)|(((raw>>(m.bits-1-i))&1u)?mask_bit:0));
        }
        if (!absolute) deferred.push_back(m);
    }
    // Emite uma única seção. A marca A diferencia um objeto absoluto de um
    // relocável mesmo quando nenhum deles possui registros de modificação.
    const uint32_t base=absolute?address:0; const std::string name="LINKED";
    std::ostringstream out; out<<"H^"<<name<<'^'<<hx(base,6)<<'^'<<hx(total,6)<<(absolute?"^A":"")<<'\n';
    // Áreas reservadas não entram nos registros T; cada trecho contíguo é
    // repartido em no máximo 30 bytes, como espera o carregador.
    for(uint32_t i=0;i<total;) {
        if (!present[i]) { ++i; continue; }
        uint32_t begin=i; while(i<total && present[i] && i-begin<30) ++i;
        out<<"T^"<<hx(base+begin,6)<<'^'<<hx(i-begin,2)<<'^';
        for(uint32_t j=begin;j<i;++j) out<<hx(bytes[j],2);
        out<<'\n';
    }
    for(const auto& m:deferred) {
        if (m.bitwise) out<<"B^"<<hx(m.at,6)<<'^'<<hx(m.offset,2)<<'^'<<hx(m.bits,2)<<'^'<<(m.sign>0?'+':'-')<<name<<'\n';
        else out<<"M^"<<hx(m.at,6)<<'^'<<hx(m.bits/4,2)<<(m.sign>0?'+':'-')<<name<<'\n';
    }
    out<<"E^"<<hx(base+entry,6)<<'\n'; return out.str();
}

Linker::Result Linker::link(const std::string& object,uint32_t address,Mode mode) const {
    Result result;
    result.object=link(object,mode==Mode::Relocating,address);
    std::istringstream input(result.object);
    std::string line;
    while (std::getline(input,line)) {
        if (line.empty()) continue;
        const auto f=fields(line);
        if (line[0]=='H') result.length=num(f.at(2));
        else if (line[0]=='E') result.entry=num(f.at(0));
    }
    return result;
}
