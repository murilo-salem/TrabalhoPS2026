"""Testa a API e os arquivos da interface em um servidor recém-compilado."""
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request


def check(value, message):
    if not value:
        raise RuntimeError(message)


# Porta efêmera evita conflito com uma instância aberta pelo usuário.
with socket.socket() as sock:
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]

server = subprocess.Popen([sys.argv[1], str(port)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
base = f"http://127.0.0.1:{port}"


def request(path, data=None, expected=200, raw=False):
    """Envia GET/POST; erros HTTP esperados retornam o corpo para inspeção."""
    if isinstance(data, str):
        data = data.encode()
    try:
        response = urllib.request.urlopen(base + path, data=data, timeout=3)
    except urllib.error.HTTPError as error:
        response = error
    with response:
        check(response.status == expected, f"{path}: HTTP {response.status}, expected {expected}")
        payload = response.read()
    return payload if raw else json.loads(payload)


try:
    # Aguarda a escuta do servidor sem depender de um tempo fixo de inicialização.
    for attempt in range(50):
        try:
            request("/api/state")
            break
        except urllib.error.URLError:
            if server.poll() is not None:
                raise RuntimeError(server.stderr.read().decode())
            time.sleep(0.05)
    else:
        raise RuntimeError("Servidor não iniciou")

    # Verifica a interface e um fluxo real: carregar, pausar, continuar e reiniciar.
    for path in ["/", "/app.js", "/style.css"]:
        check(request(path, raw=True), f"Interface vazia: {path}")
    source = ("SOMAR MACRO &DEST,&VAL\n LDA &DEST\n ADD #&VAL\n STA &DEST\n MEND\n"
              "SOMA START 0\n LDA #5\n STA RESULT\n SOMAR RESULT,7\n RSUB\nRESULT RESW 1\n END SOMA\n")
    assembled = request("/api/assemble", source)
    check(assembled["object"].startswith("H^SOMA^000000^000015"), "macro-montagem HTTP")
    check(assembled["macroFile"] == "MASMAPRG.ASM" and "MACRO" not in assembled["macroSource"], "fonte intermediário HTTP")
    check(assembled["symbols"]["RESULT"] == 18 and "STA RESULT" in assembled["listing"], "SYMTAB e listagem HTTP")
    request("/api/assemble", "P START 0\nX WORD 1\nX WORD 2\n END P\n", expected=400)

    # Mesmo roteiro de macros aninhadas oferecido na interface de demonstração.
    nested_source = ("INCR MACRO &DEST,&VALOR\n LDA &DEST\n ADD #&VALOR\n STA &DEST\n MEND\n"
                     "DUPLO MACRO &DEST,&VALOR\n INCR &DEST,&VALOR\n INCR &DEST,&VALOR\n MEND\n"
                     "PROG START 0\n LDA #1\n STA RESULT\n DUPLO RESULT,3\n RSUB\nRESULT RESW 1\n END PROG\n")
    nested = request("/api/assemble", nested_source)
    check(nested["symbols"]["RESULT"] == 0x1B and nested["macroSource"].count("ADD #3") == 2, "roteiro de macros aninhadas")
    request("/api/load", nested["object"])
    result = request("/api/run", "")
    check(result["halted"] and not result["error"] and result["registers"][0] == 7, "resultado do roteiro de macros")
    check(request("/api/state?address=27&count=3")["memory"] == [0, 0, 7], "resultado RESULT")

    # Exercita os modos do ligador pela mesma API usada pela interface; depois
    # carrega e executa a saída, verificando que os endereços foram resolvidos.
    modules = ("H^MAIN^000000^000007\nR^VALUE\nT^000000^07^031000004F0000\nM^000001^05+VALUE\nE^000000\n"
               "H^DATA^000000^000003\nD^VALUE^000000\nT^000000^03^00002A\nE\n")
    for mode in ("relocavel", "absoluto"):
        linked = request(f"/api/link?mode={mode}&address=4096", modules)["object"]
        check(("M^" in linked) == (mode == "relocavel"), "modo de ligação")
        request("/api/load?address=4096", linked)
        state = request("/api/run", "")
        check(state["halted"] and not state["error"] and state["registers"][0] == 42, "ligação, carga e execução HTTP")
        if mode == "absoluto":
            request("/api/load?address=8192", linked, expected=400)
            check(request("/api/state")["registers"][0] == 42, "carga absoluta inválida é atômica")
    compat = request("/api/link?mode=absolute&address=4096", modules)
    check(compat["entry"] == 4096 and compat["length"] == 10, "API de ligação com metadados")
    compat = request("/api/link?mode=relocatable", modules)
    check(compat["entry"] == 0 and "M^" in compat["object"], "API de ligação relocatable")
    request("/api/link?mode=invalido", modules, expected=400)
    request("/api/link?mode=absoluto", modules, expected=400)
    request("/api/link?mode=relocavel", "H^BAD^000000^000003\nR^X\nE\n", expected=400)
    # A mesma cadeia também deve funcionar para módulos produzidos pelo montador.
    module_main = request("/api/assemble", "MAIN START 0\n EXTREF VALUE\n +LDA VALUE\n RSUB\n END MAIN\n")["object"]
    module_data = request("/api/assemble", "DATA START 0\n EXTDEF VALUE\nVALUE WORD 42\n END DATA\n")["object"]
    linked = request("/api/link?mode=relocavel", module_main + module_data)["object"]
    request("/api/load?address=4096", linked)
    state = request("/api/run", "")
    check(state["halted"] and not state["error"] and state["registers"][0] == 42, "montagem de módulos externos via HTTP")
    bit_object = "H^BITS^000000^000002\nT^000000^02^A005\nB^000000^03^0A^+BITS\nE^000000\n"
    linked_bits = request("/api/link?mode=relocavel", bit_object)["object"]
    request("/api/load?address=1", linked_bits)
    check(request("/api/state?address=1&count=2")["memory"] == [0xA0, 0x0D], "carga alinhada em bits HTTP")

    # O módulo principal também aceita um arquivo e gera MASMAPRG.ASM antes de montar.
    with tempfile.TemporaryDirectory() as directory:
        input_file = Path(directory) / "entrada.asm"
        input_file.write_text("P START 0\n RSUB\n END P\n")
        completed = subprocess.run([sys.argv[1], "--assemble", str(input_file)], cwd=directory,
                                   text=True, capture_output=True, timeout=3)
        check(completed.returncode == 0, completed.stderr)
        check((Path(directory) / "MASMAPRG.ASM").read_text() == input_file.read_text(), "MASMAPRG.ASM pela CLI")
    program = "H^SOMA^000000^00000F\nT^000000^0F^0100051900070F20034F0000000000\nE^000000\n"
    request("/api/load", program)
    check(request("/api/step", "")["registers"][0] == 5, "passo LDA")
    result = request("/api/run?breakpoint=6", "")
    check(result["registers"][6] == 6 and result["steps"] == 2, "breakpoint")
    result = request("/api/run", "")
    check(result["halted"] and not result["error"] and result["registers"][0] == 12, "soma")
    check(request("/api/state?address=00012&count=3")["memory"] == [0, 0, 12], "endereço decimal com zeros")
    request("/api/load", "inválido", expected=400)
    check(request("/api/state")["name"] == "SOMA", "carga atômica")
    result = request("/api/reset", "")
    check(result["steps"] == 0 and not result["halted"], "reset")
    # Os exemplos devem produzir o mesmo resultado após relocação para 0x1000.
    for filename, address, expected, steps in [("laco.obj", 0x14, 15, 20), ("subrotina.obj", 0x19, 12, 8)]:
        program = (Path(__file__).resolve().parent.parent / "examples" / filename).read_text()
        for origin in (0, 0x1000):
            request(f"/api/load?address={origin}", program)
            result = request("/api/run?limit=100", "")
            check(result["halted"] and not result["error"] and result["steps"] == steps, filename)
            check(result["registers"][0] == expected, filename + ": acumulador")
            check(request(f"/api/state?address={origin+address}&count=3")["memory"] == [0, 0, expected], filename + ": resultado")
    # Entradas inválidas são recusadas pela API, independentemente da interface.
    for path in ["/api/run?limit=0", "/api/run?limit=-1", "/api/run?limit=100001", "/api/run?breakpoint=0x100000"]:
        request(path, "", expected=400)
    request("/api/state?address=0x100000", expected=400)
    request("/api/input", "", expected=404)
    request("/api/load", "H^RED^000000^000003\nT^000000^03^DB0000\nE^000000\n")
    result = request("/api/step", "")
    check("excluída" in result["error"] and result["registers"][6] == 0, "instrução vermelha")
    # Mesmo com PC fora da memória, a API precisa devolver o estado para a UI.
    request("/api/load?address=0xFFFFE", "H^END^000000^000002\nT^000000^02^B400\nE^000000\n")
    result = request("/api/step", "")
    check(result["registers"][6] == 0x100000, "PC após última instrução")
    result = request("/api/step", "")
    check(result["halted"] and result["error"], "erro de memória exposto pela API")
    print("HTTP: interface, execução, breakpoint, reset, validações e erros OK.")
finally:
    # Encerra o servidor temporário mesmo se alguma verificação falhar.
    server.terminate()
    try:
        server.wait(timeout=3)
    except subprocess.TimeoutExpired:
        server.kill()
        server.wait()
