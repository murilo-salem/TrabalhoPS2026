// A página é pequena e usa os IDs do HTML como ligação direta aos controles.
const $ = id => document.getElementById(id);
const names = ['A', 'X', 'L', 'B', 'S', 'T', 'PC', 'SW'];
const format = (value, width = 6) => Number(value).toString(16).toUpperCase().padStart(width, '0');
let followPc = true;
let memoryAddress = 0;
let lastRegisters = [];
let machine = null;
// O último objeto montado pode ser adicionado ao ligador mesmo depois de outro
// objeto ser exibido no painel de carga. linkedResult guarda a última ligação.
let assembledObject = '';
let linkedResult = null;
// Guarda a proveniência de um objeto absoluto transferido para a carga; se o
// usuário editar o objeto, a interface não consegue mais identificar seu tipo.
let absoluteLoad = null;
// PC pode ultrapassar o último byte após executar uma instrução no fim da memória.
const pcAddress = data => Math.min(data.registers[6], 0xFFFFF) & ~15;

function showNotice(message, error = false) {
  const notice = $('notice');
  notice.textContent = message;
  notice.classList.toggle('error', error);
  notice.classList.add('show');
}

function parseAddress(text) {
  // Na interface, hexadecimal exige 0x; sem prefixo, o número é decimal.
  const value = text.trim();
  if (!/^(0x[0-9a-f]+|[0-9]+)$/i.test(value)) throw new Error('Use endereço decimal ou hexadecimal com prefixo 0x.');
  const number = Number(value);
  if (!Number.isInteger(number) || number < 0 || number >= 0x100000) throw new Error('Endereço fora da memória (0x00000 a 0xFFFFF).');
  return number;
}

async function request(path, method = 'GET', body = '') {
  // Respostas HTTP com erro também trazem JSON com uma mensagem para o usuário.
  const response = await fetch(path, { method, body: method === 'GET' ? undefined : body });
  const result = await response.json();
  if (!response.ok) throw new Error(result.error || 'Falha na operação.');
  return result;
}

function renderMemory(data) {
  // A API envia uma janela curta; cada linha exibe 16 bytes e sua visão ASCII.
  const rows = [];
  for (let offset = 0; offset < data.memory.length; offset += 16) {
    const bytes = data.memory.slice(offset, offset + 16);
    const cells = bytes.map((byte, index) => `<td class="${data.memoryAddress + offset + index === data.registers[6] ? 'current' : ''}">${format(byte, 2)}</td>`).join('');
    // O conteúdo do programa não deve ser interpretado como HTML na coluna ASCII.
    const ascii = bytes.map(byte => byte >= 32 && byte <= 126 ? String.fromCharCode(byte).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])) : '·').join('');
    rows.push(`<tr><td>${format(data.memoryAddress + offset, 5)}</td>${cells}<td>${ascii}</td></tr>`);
  }
  $('memory').innerHTML = rows.join('');
}

function render(data) {
  // Um único estado retornado pelo executor atualiza todos os painéis.
  machine = data;
  const ready = data.loaded;
  for (const id of ['step', 'run', 'reset']) $(id).disabled = !ready || (id !== 'reset' && data.halted);
  $('programName').textContent = ready ? data.name || 'SEM NOME' : '—';
  $('statusText').textContent = !ready ? 'Nenhum programa carregado' : data.error ? `Erro: ${data.error}` : data.halted ? 'Execução encerrada' : `${data.name || 'Programa'} pronto para continuar`;
  $('statusDot').className = 'dot' + (data.error ? ' error' : ready && !data.halted ? ' running' : '');
  $('pc').textContent = format(data.registers[6], 5);
  $('steps').textContent = data.steps.toLocaleString('pt-BR');
  $('cc').textContent = data.condition < 0 ? '<' : data.condition > 0 ? '>' : '=';
  // Compara com a resposta anterior para destacar apenas registradores alterados.
  $('registers').innerHTML = names.map((name, index) => `<div class="register ${lastRegisters[index] !== undefined && lastRegisters[index] !== data.registers[index] ? 'highlight' : ''}"><span class="name">${name}</span><span class="hex">${format(data.registers[index], name === 'PC' ? 5 : 6)}</span><span class="decimal">${Number(data.registers[index]).toLocaleString('pt-BR')}</span></div>`).join('') + `<div class="register"><span class="name">F</span><span class="hex">${format(data.floating, 12)}</span><span class="decimal">48 bits</span></div>`;
  lastRegisters = [...data.registers];
  renderMemory(data);
  if (data.error) showNotice(data.error, true);
  else $('notice').classList.remove('show');
}

async function refresh(address = memoryAddress) {
  // Busca estado e a janela de memória escolhida, sem executar instruções.
  render(await request(`/api/state?address=${address}&count=128`));
}

async function action(path, body = '') {
  // Após executar um comando, atualiza o estado e opcionalmente acompanha o PC.
  try {
    const data = await request(path, 'POST', body);
    render(data);
    if (followPc) {
      memoryAddress = pcAddress(data);
      $('memoryAddress').value = `0x${format(memoryAddress, 5)}`;
      await refresh(memoryAddress);
    } else await refresh(memoryAddress);
  } catch (error) { showNotice(error.message, true); }
}

$('file').addEventListener('change', async event => {
  // A escolha do arquivo apenas preenche a área de texto; carregar é ação separada.
  const file = event.target.files[0];
  if (!file) return;
  $('object').value = await file.text();
  $('fileName').textContent = file.name;
});
const sourceExample = `SOMAR MACRO &DEST,&VALOR
      LDA &DEST
      ADD #&VALOR
      STA &DEST
      MEND
SOMA START 0
      LDA #5
      STA RESULT
      SOMAR RESULT,7
      RSUB
RESULT RESW 1
      END SOMA`;
$('sourceFile').addEventListener('change', async event => {
  const file = event.target.files[0];
  if (!file) return;
  $('source').value = await file.text();
  $('sourceFileName').textContent = file.name;
});
$('sourceExample').addEventListener('click', () => {
  $('source').value = sourceExample;
  showNotice('Exemplo fonte inserido. Clique em Montar programa.');
});
$('assemble').addEventListener('click', async () => {
  try {
    const result = await request('/api/assemble', 'POST', $('source').value);
    assembledObject = result.object;
    $('object').value = result.object;
    $('macroSource').value = result.macroSource;
    $('listing').value = result.listing;
    const count = Object.keys(result.symbols).length;
    $('fileName').textContent = `Gerado pelo montador · ${count} símbolo${count === 1 ? '' : 's'}`;
    showNotice(`${result.macroFile} gerado; macros processadas e montagem concluída.`);
  } catch (error) { showNotice(error.message, true); }
});
const linkExample = `H^MAIN^000000^000007
R^VALUE
T^000000^07^031000004F0000
M^000001^05+VALUE
E^000000
H^DATA^000000^000003
D^VALUE^000000
T^000000^03^00002A
E`;
// Cada roteiro apenas prepara a entrada da etapa relevante. Ele não executa,
// liga ou substitui o programa na máquina sem a ação explícita do usuário.
const demonstrations = {
  macros: {
    title: 'Macros aninhadas',
    steps: 'Clique em Montar programa, confira MASMAPRG.ASM, depois carregue e execute o objeto.',
    expected: 'Esperado: duas expansões de INCR; A = 7 e RESULT = 7 (endereço 0x0001B).',
    source: `INCR MACRO &DEST,&VALOR
      LDA &DEST
      ADD #&VALOR
      STA &DEST
      MEND
DUPLO MACRO &DEST,&VALOR
      INCR &DEST,&VALOR
      INCR &DEST,&VALOR
      MEND
PROG START 0
      LDA #1
      STA RESULT
      DUPLO RESULT,3
      RSUB
RESULT RESW 1
      END PROG`
  },
  relocavel: { title: 'Ligação relocável', steps: 'Clique em Ligar módulos, use o objeto na carga, carregue em 0x01000 e execute.', expected: 'Esperado: registro M no objeto ligado; A = 42 e VALUE em 0x01007.', modules: linkExample, mode: 'relocavel', address: '0x01000' },
  absoluto: { title: 'Ligação absoluta', steps: 'Clique em Ligar módulos com endereço 0x01000, use o objeto na carga e execute.', expected: 'Esperado: objeto sem registro M; carga em 0x01000 e A = 42.', modules: linkExample, mode: 'absoluto', address: '0x01000' },
  bits: { title: 'Carga alinhada em bits', steps: 'Clique em Carregar programa e observe os endereços 0x00001 e 0x00002 na memória. Este exemplo contém dados, não instruções para executar.', expected: 'Esperado: os bytes A0 05 tornam-se A0 0D após relocação de um campo de 10 bits.', object: 'H^BITS^000000^000002\nT^000000^02^A005\nB^000000^03^0A^+BITS\nE^000000', address: '0x00001' },
  laco: { title: 'Laço de 1 a 5', steps: 'Carregue o objeto e execute. Opcionalmente, use o ponto de parada 0x00007.', expected: 'Esperado: A = 15, X = 5 e palavra 00000F em 0x00014.', object: 'H^LACO^000000^000017\nT^000000^17^B400B410750005B85090103B2FF90F20034F0000000000\nE^000000', address: '0x00000' },
  erro: { title: 'Símbolo externo ausente', steps: 'Clique em Ligar módulos para demonstrar o diagnóstico. O programa já carregado permanece intacto.', expected: 'Esperado: erro informando que o símbolo AUSENTE não foi definido.', modules: 'H^MAIN^000000^000003\nR^AUSENTE\nT^000000^03^4F0000\nE^000000', mode: 'relocavel', address: '0x00000' }
};
function updateDemoGuide() {
  const demo = demonstrations[$('demoCase').value];
  $('demoTitleText').textContent = demo.title;
  $('demoSteps').textContent = demo.steps;
  $('demoExpected').textContent = demo.expected;
}
$('demoCase').addEventListener('change', updateDemoGuide);
$('prepareDemo').addEventListener('click', () => {
  const demo = demonstrations[$('demoCase').value];
  if (demo.source) {
    $('source').value = demo.source;
    $('sourceFileName').textContent = `Caso: ${demo.title}`;
  }
  if (demo.modules) {
    $('linkInput').value = demo.modules;
    $('linkMode').value = demo.mode;
    $('linkAddress').value = demo.address;
    $('loadAddress').value = demo.address;
    $('linkFileNames').textContent = `Caso: ${demo.title}`;
    updateLinkMode();
  }
  if (demo.object) {
    $('object').value = demo.object;
    $('loadAddress').value = demo.address;
    $('fileName').textContent = `Caso: ${demo.title}`;
    absoluteLoad = null;
  }
  showNotice(`Caso preparado: ${demo.title}. Siga as instruções do roteiro.`);
});
updateDemoGuide();
function appendModule(content) {
  const value = content.trim();
  if (!value) throw new Error('O módulo objeto está vazio.');
  $('linkInput').value = [$('linkInput').value.trim(), value].filter(Boolean).join('\n');
  invalidateLink();
}
function invalidateLink() {
  // Alterações na entrada, no modo ou na base tornam a saída anterior obsoleta.
  linkedResult = null;
  $('linkOutput').value = '';
  $('useLinked').disabled = true;
  $('downloadLinked').disabled = true;
}
function updateLinkMode() {
  const absolute = $('linkMode').value === 'absoluto';
  $('linkAddressLabel').hidden = !absolute;
  $('linkHint').textContent = absolute
    ? 'O objeto deve ser carregado exatamente no endereço de ligação escolhido.'
    : 'A relocação final será aplicada ao carregar o objeto.';
  invalidateLink();
}
$('linkInput').addEventListener('input', invalidateLink);
$('linkMode').addEventListener('change', updateLinkMode);
$('linkAddress').addEventListener('input', invalidateLink);
$('linkFiles').addEventListener('change', async event => {
  // Promise.all mantém a ordem da seleção na concatenação dos módulos, mesmo
  // que a leitura de um arquivo termine antes da leitura de outro.
  const files = [...event.target.files];
  if (!files.length) return;
  try {
    const contents = await Promise.all(files.map(file => file.text()));
    if (contents.some(content => !content.trim())) throw new Error('Um dos arquivos objeto está vazio.');
    contents.forEach(appendModule);
    $('linkFileNames').textContent = `Adicionados: ${files.map(file => file.name).join(', ')}`;
  } catch (error) { showNotice(error.message, true); }
  event.target.value = '';
});
$('useAssembled').addEventListener('click', () => {
  try { appendModule(assembledObject); showNotice('Objeto montado adicionado aos módulos.'); }
  catch (error) { showNotice('Monte um programa antes de adicioná-lo.', true); }
});
$('linkExample').addEventListener('click', () => {
  $('linkInput').value = linkExample;
  invalidateLink();
  $('linkFileNames').textContent = 'Exemplo: MAIN referencia VALUE em DATA.';
  showNotice('Exemplo inserido. Escolha o modo e clique em Ligar módulos.');
});
$('link').addEventListener('click', async () => {
  try {
    const mode = $('linkMode').value;
    const address = mode === 'absoluto' ? parseAddress($('linkAddress').value) : 0;
    const input = $('linkInput').value;
    const result = await request(`/api/link?mode=${mode}${mode === 'absoluto' ? `&address=${address}` : ''}`, 'POST', input);
    // Não publica resposta referente a campos que mudaram durante a chamada.
    if (input !== $('linkInput').value || mode !== $('linkMode').value ||
        (mode === 'absoluto' && address !== parseAddress($('linkAddress').value))) return;
    linkedResult = { object: result.object, mode, address };
    $('linkOutput').value = result.object;
    $('useLinked').disabled = false;
    $('downloadLinked').disabled = false;
    showNotice('Ligação concluída. Confira o objeto e envie-o para a carga.');
  } catch (error) { showNotice(error.message, true); }
});
$('useLinked').addEventListener('click', () => {
  // A transferência é separada de /api/load: o usuário ainda pode inspecionar
  // os registros e definir a base de carga de um objeto relocável.
  if (!linkedResult) return;
  $('object').value = linkedResult.object;
  absoluteLoad = linkedResult.mode === 'absoluto' ? { object: linkedResult.object, address: linkedResult.address } : null;
  $('fileName').textContent = `Objeto ligado · ${linkedResult.mode}`;
  if (linkedResult.mode === 'absoluto') $('loadAddress').value = `0x${format(linkedResult.address, 5)}`;
  showNotice(linkedResult.mode === 'absoluto'
    ? 'Objeto absoluto preparado com o endereço de ligação. Clique em Carregar programa.'
    : 'Objeto relocável preparado. Escolha o endereço e clique em Carregar programa.');
});
$('downloadLinked').addEventListener('click', () => {
  // O Blob fica no navegador; a URL temporária é liberada após o download.
  if (!linkedResult) return;
  const url = URL.createObjectURL(new Blob([linkedResult.object], { type: 'text/plain;charset=utf-8' }));
  const anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = 'ligado.obj';
  anchor.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
});
$('example').addEventListener('click', () => {
  $('object').value = 'H^SOMA^000000^00000F\nT^000000^0F^0100051900070F20034F0000000000\nE^000000';
  $('fileName').textContent = 'Exemplo: 5 + 7 → memória 0x0000C';
  showNotice('Exemplo inserido. Clique em Carregar programa.');
});
$('load').addEventListener('click', () => {
  try {
    const address = parseAddress($('loadAddress').value);
    if (absoluteLoad && $('object').value === absoluteLoad.object && address !== absoluteLoad.address)
      throw new Error(`Este objeto absoluto deve ser carregado em 0x${format(absoluteLoad.address, 5)}.`);
    action(`/api/load?address=${address}`, $('object').value);
  }
  catch (error) { showNotice(error.message, true); }
});
$('step').addEventListener('click', () => action('/api/step'));
$('run').addEventListener('click', () => {
  try {
    const limit = Number($('limit').value);
    if (!Number.isInteger(limit) || limit < 1 || limit > 100000) throw new Error('O limite deve estar entre 1 e 100000 passos.');
    const breakpoint = $('breakpoint').value.trim();
    action(`/api/run?limit=${limit}${breakpoint ? `&breakpoint=${parseAddress(breakpoint)}` : ''}`);
  } catch (error) { showNotice(error.message, true); }
});
$('reset').addEventListener('click', () => action('/api/reset'));
$('inspect').addEventListener('click', async () => {
  // Alinha o endereço à primeira coluna de uma linha de 16 bytes.
  try { memoryAddress = parseAddress($('memoryAddress').value) & ~15; await refresh(memoryAddress); }
  catch (error) { showNotice(error.message, true); }
});
$('follow').addEventListener('click', () => {
  // Quando desligado, a janela de memória fica no endereço escolhido manualmente.
  followPc = !followPc;
  $('follow').textContent = `Seguir PC: ${followPc ? 'ligado' : 'desligado'}`;
  $('follow').setAttribute('aria-pressed', followPc);
  if (followPc && machine) { memoryAddress = pcAddress(machine); $('memoryAddress').value = `0x${format(memoryAddress, 5)}`; refresh(memoryAddress).catch(error => showNotice(error.message, true)); }
});
if (location.protocol === 'file:') {
  // Abrir o HTML isolado não disponibiliza a API do executor.
  showNotice('A interface precisa do executor. No terminal, execute ./executar.sh na pasta do projeto; o navegador será aberto automaticamente.', true);
} else {
  refresh(0).catch(error => showNotice(error.message, true));
}
