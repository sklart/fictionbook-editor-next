# Manual de expressões regulares — Código

:::note
As palavras russas dos exemplos mantêm-se; reveja as regras dependentes da língua antes de as aplicar a texto português.
:::

Guia completo de pesquisa e substituição no código-fonte XML de livros no FictionBook Editor Next.

- [I. Procurar e substituir no XML](regex-source.html#xml-general)
- [II. PCRE2 — motor recomendado](regex-source.html#xml-pcre2)
- [III. Scintilla — modo de compatibilidade](regex-source.html#xml-scintilla)

## I. Procurar e substituir no XML {#xml-general}

### Modos de pesquisa no XML

Escolha um modo na lista acima das opções de pesquisa.

Texto normal procura literalmente palavras, etiquetas e fragmentos conhecidos, incluindo barras invertidas. Expandido também procura texto literal, com a possibilidade de indicar fins de linha, tabulações e códigos Unicode. Os sinais das expressões regulares são literais em ambos os modos.

Regex (PCRE2) é recomendado para novos padrões com avanços ou valores de atributos variáveis. Regex (Scintilla) executa modelos XML antigos dentro de cada linha física. Verifique o padrão antes de mudar de motor.

| Função | Texto normal | Expandido | PCRE2 | Scintilla |
| --- | --- | --- | --- | --- |
| Pesquisa literal | Sim | Sim | Com escape | Com escape |
| Fragmentos multilinha | Sim | Sim | Sim | Não |
| Escapes na pesquisa | Não | Sim | Sim | Limitado |
| Carateres literais `.*+?[]()` | Sim | Sim | Não | Não |
| Avanços e fins de linha variados numa consulta | Não | Não | Sim | Dentro de uma linha física |
| Grupos de captura | Não | Não | Sim | Sim |
| Grupos com nome | Não | Não | Sim | Não |
| Propriedades Unicode | Não | Não | Sim | Não |
| Verificação para trás (lookbehind) | Não | Não | Sim, com os limites do PCRE2 | Não |
| Modelos regex XML antigos | Não aplicável | Não aplicável | Sem garantia | Sim |
| Requer conhecimentos de expressões regulares | Não | Não | Sim | Sim |

A tabela compara a pesquisa. As regras de substituição são descritas abaixo. As âncoras de linha e o comportamento do ponto são independentes em PCRE2. UCP aplica propriedades Unicode a classes como `\w`.

### Exemplos práticos para FB2

#### Título vazio

Este fragmento contém CRLF e dois espaços de avanço.

```xml
<title>
  <empty-line/>
</title>
```

No modo normal, copie o fragmento completo do código. Precisam de coincidir os fins de linha e os dois espaços. Quatro espaços dão um resultado diferente.

No modo expandido, introduza a pesquisa exata com CRLF. Para um livro com LF, use a segunda consulta.

```text
<title>\r\n  <empty-line/>\r\n</title>
```

```text
<title>\n  <empty-line/>\n</title>
```

PCRE2 encontra variantes com dois ou quatro espaços, tabulações, fins de linha e sem avanço, como `<title><empty-line/></title>` e a etiqueta `<empty-line />`. DOTALL é dispensável porque `\s` inclui fins de linha.

```regex
<title>\s*<empty-line\s*/>\s*</title>
```

Em Scintilla, a mesma expressão pode encontrar a variante numa só linha. As variantes multilinha atravessam linhas físicas.

#### Parênteses e sinais literais

```text
[1.2] (Примечание?)
```

Nos modos normal e expandido, use o próprio texto de origem como consulta. Para incluir o CRLF seguinte, use a segunda consulta no modo expandido.

```text
[1.2] (Примечание?)\r\n
```

Em PCRE2, escape os parênteses retos e curvos, o ponto e o ponto de interrogação. A segunda linha inclui CRLF.

```regex
\[1\.2\] \(Примечание\?\)
```

```regex
\[1\.2\] \(Примечание\?\)\r\n
```

#### Substituir duas linhas vazias FB2 adjacentes por uma

```xml
<empty-line/>
<empty-line/>
```

O modo expandido procura o CRLF exato. PCRE2 aceita também diferentes espaços, tabulações e fins de linha entre os elementos. Em ambos os casos, substitua por `<empty-line/>`. Antes de substituir tudo, confirme quais as linhas vazias intencionais.

```text
<empty-line/>\r\n<empty-line/>
```

```regex
<empty-line\s*/>\s*<empty-line\s*/>
```

Substituir por

```text
<empty-line/>
```

#### Sequências de escape do modo expandido

| Sequência | Significado |
| --- | --- |
| `\r` | Retorno do carro |
| `\n` | Avanço de linha |
| `\t` | Tabulação |
| `\\` | Barra invertida literal |
| `\x41` | Dois dígitos hexadecimais |
| `\u00A0` | Quatro dígitos hexadecimais |
| `\x{202F}` | Um a seis dígitos hexadecimais |

CRLF consiste em CR seguido de LF. LF é um avanço de linha e CR um retorno do carro. O modo expandido compara exatamente o avanço e o fim de linha. Para uma barra invertida literal, introduza `\\`.

#### Exemplos em várias linhas

- `<title>\s*<empty-line\s*/>\s*</title>`
- `</section>\s*<section>`
- `<section>\s*<title>\s*<p>`
- `</p>\s*<empty-line\s*/>\s*<image\b`
- `(<empty-line\s*/>\s*){2,}`
- `(?<word>\p{L}+)\R`

Os modelos XML existentes sem motor indicado usam Regex (Scintilla).

O modo Design é tratado em [regex-design.md](regex-design.md).


### Início de uma nova secção com título {#takir-section-title}

```xml
</section>
<section>
  <title>
    <p>II</p>
  </title>
```

Em Código, selecione de `</section>` até `<p>` inclusive. Ctrl+F preenche o campo de pesquisa e Ctrl+H faz o mesmo na janela de substituição. O modo normal preserva as quebras de linha e os avanços. O modo expandido converte-os em sequências reversíveis, como a procura literal em AkelPad e Notepad++. Com CRLF obtém-se a consulta abaixo. Use ? para abrir os carateres especiais. O menu contextual permite colar uma expressão já preparada sem alterações.

```text
</section>\r\n<section>\r\n  <title>\r\n    <p>
```

PCRE2 também prepara uma procura exata e escapa os metacarateres. Se variarem os fins de linha ou os avanços, introduza a expressão seguinte manualmente.

```regex {#takir-pcre2-pattern}
</section>\s*<section>\s*<title>\s*<p>
```

Scintilla fica limitado a uma linha física. Os modos normal, expandido e PCRE2 selecionam toda a correspondência, incluindo quebras e avanços.

## II. PCRE2 — motor recomendado {#xml-pcre2}

### Correspondências e limites {#pcre2-boundaries}

PCRE2 pesquisa todo o código XML. Com MULTILINE, `^` e `$` seguem as linhas físicas, ao passo que `\A` e `\z` indicam os limites do documento. DOTALL permite independentemente que o ponto abranja quebras de linha. `\R` encontra uma sequência de fim de linha.

### Unicode e grupos {#pcre2-groups}

`\p{L}` encontra letras Unicode. UCP aplica propriedades Unicode a `\w`, `\d`, `\s` e aos limites de palavra associados. `(...)` captura um grupo numerado, `(?<name>...)` dá-lhe um nome e `(?:...)` agrupa sem capturar. `(?=...)` e `(?!...)` verificam o que se segue, `(?<=...)` e `(?<!...)` o que antecede dentro dos limites de comprimento de PCRE2.

### Substituição e cancelamento {#pcre2-replacement}

`$0` insere a correspondência inteira, `$1` o primeiro grupo e `${name}` um grupo com nome. Confira os intervalos com Localizar tudo antes de uma substituição em massa. Escape interrompe a contagem, a pesquisa ou a preparação da substituição. A aplicação das alterações preparadas constitui um grupo de anulação. Em linhas longas, use etiquetas específicas e repetições limitadas.

[Exemplos práticos de pesquisa em várias linhas](regex-source.html#heading-2).

## III. Scintilla — modo de compatibilidade {#xml-scintilla}

As receitas K01–K29 foram testadas em Scintilla. Antes de as passar para PCRE2, confirme expressão, âmbito e substituição numa cópia do livro.

### 1. Para que serve a pesquisa em Código

Código mostra etiquetas XML, atributos, referências, entidades e texto. É adequado à análise de FB2: elementos vazios, HTML importado, referências provisórias, atributos inesperados e resíduos técnicos da conversão.

:::note
A regex examina texto XML, não uma árvore DOM analisada. Valide relações estruturais com uma ferramenta XML.
:::

Para revisão de palavras, Design é muitas vezes mais cómodo. Uma correspondência no XML pode estar num atributo, comentário, CDATA, nome de ficheiro ou dados binários, e não apenas no texto do livro. Considere isto antes de substituir.

«Apenas pesquisa e verificação» fornece candidatos, não prova erros no XML ou no texto. Mesmo espaços podem ser significativos; não há substituições universalmente seguras sobre XML arbitrário.

### 2. Início rápido

Guarde uma cópia do livro, abra Localizar no código e escolha Regex (Scintilla). Normalmente, os exemplos distinguem maiúsculas de minúsculas e deixam a opção de palavra inteira desativada.

Um parágrafo simples vazio:

```regex
<p>[ \t]*</p>
```

Encontra `<p></p>` e `<p>   </p>` numa linha física, não `<p>Текст</p>`. Não substitua automaticamente por vazio ou `<empty-line/>`: as funções estruturais podem diferir.

:::example
Procurar: <p>[ \t]*</p>
Entrada: <p>   </p>
Correspondência: <p>   </p>
Esperado: Verifique este parágrafo antes de alterar o XML.
:::

Introduza só o padrão, sem `/.../g`, aspas C++ nem barras duplicadas de JSON.

### 3. Motor de compatibilidade Scintilla

O FBE usa Scintilla com `SCFIND_REGEXP` e `SCFIND_CXX11REGEX`: expressões regulares C++ com gramática ECMAScript, não PCRE2 nem todas as funções do JavaScript moderno. [S1]

Existe também um antigo motor Scintilla básico com outras convenções. Não confunda exemplos antigos de grupos com parênteses escapados com o modo C++11 FBE: `(слово)` captura, e `\(слово\)` exige parênteses literais.

Unicode não é proibido, mas não existem UCP e propriedades PCRE2. As classes dependem da biblioteca padrão; `\w` não significa todas as letras de qualquer língua. Para ASCII previsível use `[A-Za-z0-9_]`; para russo, `[А-Яа-яЁё]`, que não abrange todo o cirílico.

#### 3.1. Diferenças essenciais face a Design

| Propriedade | PCRE2 · Design | Scintilla · Código |
| --- | --- | --- |
| Objeto pesquisado | Representação textual do livro | Código-fonte XML |
| Motor | PCRE2-16 | Scintilla C++11 |
| UCP e propriedades Unicode | Disponíveis no perfil PCRE2 | Sem sintaxe de propriedades PCRE2 |
| Lookbehind | Disponível com limites PCRE2 | Não suportado |
| Primeiro grupo na substituição | `$1` ou `\1` | `\1` |
| Formatação ao substituir | Comandos FBE | Apenas texto XML |
| Pesquisa através de linhas físicas | Depende da representação; substituição entre parágrafos limitada | Não suportada no percurso atual |

### 4. Pesquisa linha a linha em Scintilla

No percurso Scintilla usado pelo FBE, `MatchOnLines` aplica o padrão separadamente ao conteúdo de cada linha física. Uma linha pode ser muito comprida; o ajuste à largura da janela não cria outra linha física.

:::warning
Scintilla pesquisa dentro de uma linha física. Para pesquisar várias linhas em Código, escolha PCRE2 ou o modo normal ou expandido para um fragmento exato.
:::

Compare:

```xml
<empty-line/> <empty-line/>
```

com:

```xml
<empty-line/>
<empty-line/>
```

Scintilla encontra o par no primeiro fragmento. O segundo tem uma quebra de linha física. PCRE2 pode encontrar ambos os pares com uma expressão.

[Exemplos práticos de pesquisa em várias linhas](regex-source.html#heading-2).

Isto não impede inserir uma quebra de linha numa substituição. É uma operação distinta, demonstrada em K28. Separe «encontrar através de linhas» de «inserir uma nova linha depois do resultado».

#### 4.1. Trabalhar com XML multilinha

Para um atributo numa linha separada, pode bastar procurar só o atributo sem toda a etiqueta inicial. Para relações entre linhas use ferramentas estruturais FBE, validador, script ou ferramenta XML própria.

Não elimine todas as quebras do livro por causa de uma regex: pode alterar texto, comentários, CDATA e legibilidade. Determine primeiro se a tarefa realmente exige uma correspondência multilinha.

### 5. Caracteres e escape

Um carácter normal representa-se a si próprio. Anteponha barra invertida a metacaracteres pretendidos literalmente.

| Texto pretendido | Expressão |
| --- | --- |
| Ponto | `\.` |
| Mais | `\+` |
| Interrogação | `\?` |
| Asterisco | `\*` |
| Parêntese | `\(` ou `\)` |
| Número entre parênteses retos | `\[[0-9]+\]` |
| Barra invertida | `\\` |

`.` significa um carácter no fragmento disponível, não o ponto literal. Em UTF-8, o tratamento efetivo depende do adaptador Scintilla e da biblioteca padrão. Não conte emoji presumindo «um ponto = um símbolo visível».

`\r` e `\n` representam CR/LF, mas não permitem atravessar linhas na pesquisa atual. Use `[ \t]` para espaços e tabulações.

`\Q...\E` PCRE2 não é um escape portável neste modo. Escape os metacaracteres individualmente.

### 6. Classes, intervalos e limites de palavra

`[abc]` encontra um carácter do conjunto, `[a-z]` um do intervalo e `[^abc]` um de fora. Pode acrescentar repetição, como `[0-9]+`.

| Classe | Significado prático |
| --- | --- |
| `[0-9]` | Algarismo ASCII |
| `[A-Za-z]` | Letra latina ASCII |
| `[ \t]` | Espaço normal ou tabulação |
| `[^<]` | Um carácter disponível diferente de < |
| `[^"']` | Um carácter que não é nenhum dos dois tipos de aspas direitas |
| `\d`, `\D` | Classe de algarismos e complemento segundo a implementação |
| `\s`, `\S` | Espaços em branco e complemento |
| `\w`, `\W` | Caracteres de palavra e complemento |

Uma classe negativa não entende XML. `[^<]*` é útil para conteúdo simples entre etiquetas, não para analisar integralmente entidades, comentários e CDATA.

`\b` é limite de palavra, `\B` não-limite. Para atributos pode ser insuficiente: `id` pode aparecer depois de dois pontos noutro nome. É mais fiável exigir início de linha, espaço ou tabulação como separador de atributo.

### 7. Âncoras e repetições

`^` e `$` correspondem ao início e ao fim da linha física no percurso atual. Para uma linha apenas com espaços horizontais:

```regex
^[ \t]+$
```

Eliminar os caracteres encontrados não remove a linha: a sua terminação não estava na correspondência.

| Quantificador | Repetições |
| --- | --- |
| `?` | Zero ou uma |
| `*` | Zero ou mais |
| `+` | Uma ou mais |
| `{3}` | Exatamente três |
| `{3,}` | Pelo menos três |
| `{2,5}` | De duas a cinco |

A gramática C++11 admite versões não gananciosas, como `*?` e `+?`. Para atributos XML é frequentemente mais claro excluir a aspa delimitadora:

```regex
"[^"\r\n]*"
```

Aplica-se a aspas duplas; aspas simples exigem a alternativa correspondente.

Não transfira quantificadores possessivos, grupos atómicos ou opções inline PCRE2 para este modo.

### 8. Grupos, alternância e lookahead

`( ... )` captura um fragmento para referências e substituição. `(?: ... )` agrupa sem número.

Escolha de etiquetas:

```regex
<(?:strong|emphasis)>
```

Uma referência numérica pode ligar nomes de abertura e fecho num fragmento simples da mesma linha:

```regex
<(strong|emphasis)>[ \t]*</\1>
```

Exige o mesmo nome, mas não verifica aninhamento XML arbitrário.

`(?=...)` e `(?!...)` verificam ou negam o texto seguinte sem o incluir. Uma fronteira válida depois do nome evita confundir `<a` com o início de `<author>`:

```regex
<a(?=[ \t>])
```

Para contexto à esquerda, capture-o e restitua-o na substituição: lookbehind não está disponível. Não copie `(?<=...)` da ajuda Design.

### 9. Substituição com Scintilla

Em Scintilla, use `\1` para o primeiro grupo. `$1` e `${name}` estão disponíveis em PCRE2 no modo Código. [S1]

#### 9.1. Referências a capturas

| No campo de substituição | Significado |
| --- | --- |
| `\0` | Correspondência completa |
| `\1` … `\9` | Conteúdo dos grupos correspondentes |
| `$1` | Não é a referência de grupo utilizada neste percurso |

Procurar:

```regex
\(([0-9]+)\)
```

Substituir por:

```text
[\1]
```

`(12)` passa a `[12]`. Só faz sentido editorial no contexto selecionado: um número entre parênteses não é necessariamente marcador de nota.

Um dólar encontrado em Source não precisa de ser duplicado segundo regras de outro sistema. A barra invertida, pelo contrário, é um carácter de controlo.

#### 9.2. Caracteres de controlo na substituição

Scintilla interpreta `\t`, `\n`, `\r` e `\\` na substituição como tabulação, LF, CR e barra inversa literal. Isto não permite pesquisar através de linhas físicas.

Use `\r\n` para CRLF e `\n` para LF, em conformidade com o documento. Evite terminações mistas acidentais.

`\x{00A0}` PCRE2 não insere um carácter Unicode neste campo; NBSP deve ser real. `\U`, `\L`, `\T`, `\S`, `\E`, `\Q` de Design não controlam aqui caixa nem formatação.

#### 9.3. Eliminação e integridade XML

Um campo vazio elimina o intervalo encontrado. Remover uma etiqueta, atributo ou referência pode danificar o documento apesar da pesquisa correta. Por isso, as receitas estruturais são principalmente diagnósticas.

Mudar um `id` isoladamente pode deixar referências para o valor antigo. Para objetos relacionados use a função FBE de mudança de identificador, não substituições textuais independentes.

### 10. Como interpretar as receitas XML

XML distingue a caixa: `<p>` e `<P>` são nomes diferentes. A ordem dos atributos não lhes determina o sentido; os valores podem usar aspas simples ou duplas e há espaços admissíveis em torno de `=`. As receitas cobrem variantes comuns quando isso não torna o padrão excessivamente complexo. [S2]

`l:` e `xlink:` são prefixos XLink comuns em FB2. O significado resulta de `xmlns`, não do nome do prefixo. Uma receita que enumera estes dois não garante outro: adapte-a após verificar a declaração.

Muitos exemplos aproximam o conteúdo de uma etiqueta inicial com `[^>]*`. É prático em FB2 normal, mas `>` pode existir legalmente num valor de atributo. Comentários e CDATA também podem imitar marcação. As receitas servem para rever candidatos, não para validar integralmente ou reestruturar XML às cegas.

«Elemento vazio» não significa sempre erro do esquema, nem «entidade numérica» carácter danificado. Referências provisórias, nomes invulgares e endereços externos podem ter uma finalidade legítima.

### 11. Receitas práticas FB2/XML

Por omissão, as partes envolvidas devem estar na mesma linha física. Se o padrão procura a etiqueta inicial completa, todos os atributos verificados também precisam de estar nessa linha. Uma receita que procura apenas o atributo não impõe essa condição à etiqueta inteira.

#### K01. Espaços no fim de uma linha física (Scintilla)

Encontrar espaços normais e tabulações no fim.

Ação: substituição após verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
[ \t]+$
```

Texto de teste inicial:

```text
<p>Текст</p>
```

O mesmo texto de teste com os caracteres invisíveis assinalados:

```text
<p>Текст</p>␠␠␠
```

Aqui, ␠ representa um espaço normal, [TAB] uma tabulação, [NBSP] U+00A0, [NNBSP] U+202F e [ZWSP] U+200B. Esta é uma representação explicativa; as etiquetas não devem ser inseridas no livro.

Substituir por: deixar o campo completamente vazio. Não escrever a palavra «vazio».

Resultado da substituição:

```text
<p>Текст</p>
```

Contraexemplo que não deve ser encontrado:

```text
<p>Текст</p>
```


Limitações e observações: Não remove a quebra. Em XML misto, CDATA ou áreas com espaços significativos, a cauda pode pertencer ao texto. Não considere a limpeza global incondicionalmente segura.

#### K02. Limpar uma linha só com espaços (Scintilla)

Eliminar espaços em branco numa linha sem outro conteúdo.

Ação: substituição após verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
^[ \t]+$
```

Texto de teste inicial:

```text

<p>Text</p>
```

O mesmo texto de teste com os caracteres invisíveis assinalados:

```text
␠␠␠[TAB]
<p>Text</p>
```

Aqui, ␠ representa um espaço normal, [TAB] uma tabulação, [NBSP] U+00A0, [NNBSP] U+202F e [ZWSP] U+200B. Esta é uma representação explicativa; as etiquetas não devem ser inseridas no livro.

Substituir por: deixar o campo completamente vazio. Não escrever a palavra «vazio».

Resultado da substituição:

```text

<p>Text</p>
```

Contraexemplo que não deve ser encontrado:

```text
<p>Text</p>
```


Limitações e observações: A linha fica vazia: LF/CRLF não integravam o resultado. Não é a eliminação de todas as linhas físicas vazias.

#### K03. Espaço antes do fecho de elemento vazio (Scintilla)

Encontrar o intervalo normal imediatamente antes de />.

Ação: substituição após verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
[ \t]+/>
```

Texto de teste inicial:

```text
<empty-line />
```

Substituir por:

```text
/>
```

Resultado da substituição:

```text
<empty-line/>
```

Contraexemplo que não deve ser encontrado:

```text
<empty-line/>
```


Limitações e observações: XML admite ambas as formas. É cosmético, não uma correção obrigatória. A sequência pode estar em texto ou comentários; verifique antes de substituir globalmente.

#### K04. Parágrafo simples vazio (Scintilla)

Verificar um par p sem texto.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<p>[ \t]*</p>
```

Texto de teste inicial:

```text
<p>  </p><p>Text</p>
```

Correspondência esperada:

```text
<p>  </p>
```

Contraexemplo que não deve ser encontrado:

```text
<p>Text</p>
```


Limitações e observações: Não abrange atributos, quebras, entidade NBSP ou etiqueta aninhada. Parágrafo vazio e empty-line não são automaticamente equivalentes.

#### K05. Dois empty-line na mesma linha (Scintilla)

Encontrar linhas vazias FB2 adjacentes escritas numa só linha física.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<empty-line[ \t]*/>[ \t]*<empty-line[ \t]*/>
```

Texto de teste inicial:

```text
<empty-line/> <empty-line />
```

Correspondência esperada:

```text
<empty-line/> <empty-line />
```

Contraexemplo que não deve ser encontrado:

```text
<empty-line/>
<empty-line/>
```


Limitações e observações: Só admite espaços normais e tabulações. Uma quebra entre elementos está intencionalmente excluída. Duas linhas vazias podem separar cenas por opção do autor.

#### K06. Metadados importantes vazios (Scintilla)

Verificar vários campos simples sem conteúdo.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<(book-title|first-name|middle-name|last-name|genre|lang)>[ \t]*</\1>
```

Texto de teste inicial:

```text
<book-title> </book-title>
```

Correspondência esperada:

```text
<book-title> </book-title>
```

Contraexemplo que não deve ser encontrado:

```text
<book-title>Book</book-title>
```


Limitações e observações: Nem todos os campos são obrigatórios em todos os contextos. Regex não verifica esquema FB2, elemento pai ou validade de valores preenchidos.

#### K07. Formatação inline vazia (Scintilla)

Encontrar elementos emparelhados de formatação sem texto.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<(strong|emphasis|strikethrough)>[ \t]*</\1>
```

Texto de teste inicial:

```text
<strong> </strong>
```

Correspondência esperada:

```text
<strong> </strong>
```

Contraexemplo que não deve ser encontrado:

```text
<strong>Text</strong>
```


Limitações e observações: NBSP, atributos e elementos aninhados exigem outra regra. Antes de eliminar, verifique a função estrutural.

#### K08. A mesma formatação aninhada em si (Scintilla)

Distinguir strong/strong da combinação válida strong/emphasis.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<(strong|emphasis)>[ \t]*<\1(?=[ \t>])
```

Texto de teste inicial:

```text
<strong><strong>Text</strong></strong>
```

Correspondência esperada:

```text
<strong><strong
```

Contraexemplo que não deve ser encontrado:

```text
<strong><emphasis>Text</emphasis></strong>
```


Limitações e observações: O segundo nome não é escolhido independentemente: a referência exige o primeiro. O resultado não abrange todo o elemento e não deve ser simplesmente eliminado.

#### K09. Possíveis etiquetas HTML após importação (Scintilla)

Encontrar nomes HTML comuns a verificar em FB2.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
</?(?:b|i|br|div|span|font)(?=[ \t/>])[^>]*>
```

Texto de teste inicial:

```text
<div>Text</div>
```

Correspondências esperadas, por ordem:

```text
<div>
</div>
```

Contraexemplo que não deve ser encontrado:

```text
<section><p>Text</p></section>
```


Limitações e observações: Comentários ou CDATA com texto angular podem corresponder. Não troque b por strong e i por emphasis sem verificar conteúdo e atributos.

#### K10. Etiqueta em maiúsculas (Scintilla)

Encontrar nomes comuns de etiquetas inteiramente em maiúsculas.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
</?[A-Z][A-Z0-9_.:-]*(?=[ \t/>])[^>]*>
```

Texto de teste inicial:

```text
<P>Text</P>
```

Correspondências esperadas, por ordem:

```text
<P>
</P>
```

Contraexemplo que não deve ser encontrado:

```text
<p>Text</p>
```


Limitações e observações: É obrigatório distinguir a caixa, caso contrário também encontra p normal. Não cobre todos os nomes Unicode XML válidos nem verifica espaços de nomes.

#### K11. Entidade HTML NBSP (Scintilla)

Encontrar o texto literal &nbsp; no ficheiro-fonte.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
&nbsp;
```

Texto de teste inicial:

```text
<p>&nbsp;</p>
```

Correspondência esperada:

```text
&nbsp;
```

Contraexemplo que não deve ser encontrado:

```text
<p>&#160;</p>
```


Limitações e observações: Sem declaração adequada, &nbsp; não é uma das cinco entidades XML predefinidas. Verifique DTD e comentários. Não descodifique todas as entidades em massa.

#### K12. Referências numéricas a caracteres (Scintilla)

Encontrar a forma decimal ou hexadecimal de um carácter.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
&#(?:[0-9]+|x[0-9A-Fa-f]+);
```

Texto de teste inicial:

```text
<p>&#160; &#xA0;</p>
```

Correspondências esperadas, por ordem:

```text
&#160;
&#xA0;
```

Contraexemplo que não deve ser encontrado:

```text
<p>&amp;</p>
```


Limitações e observações: Ambas podem ser válidas. O padrão verifica a forma, não a validade do ponto de código. Transformar &lt; em < no texto pode estragar XML.

#### K13. id vazio (Scintilla)

Encontrar um atributo id normal por preencher, com aspas simples ou duplas.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:^|[ \t])id[ \t]*=[ \t]*(?:""|'')
```

Texto de teste inicial:

```text
<section id="">
```

Correspondência esperada:

```text
 id=""
```

Contraexemplo que não deve ser encontrado:

```text
<section id="s1">
```


Limitações e observações: O espaço anterior integra a correspondência. xml:id e outros nomes com prefixo não são cobertos. Gerar IDs exige referências e unicidade, que regex não garante.

#### K14. Lista dos valores id (Scintilla)

Encontrar id normais preenchidos para rever os nomes.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:^|[ \t])id[ \t]*=[ \t]*(?:"[^"]+"|'[^']+')
```

Texto de teste inicial:

```text
<section id="s1">
```

Correspondência esperada:

```text
 id="s1"
```

Contraexemplo que não deve ser encontrado:

```text
<section id="">
```


Limitações e observações: A lista não comprova unicidade ou validade dos IDs. Para renomear objetos ligados use a função do FBE.

#### K15. Referências externas HTTP(S) (Scintilla)

Encontrar href com prefixo XLink comum e endereço externo.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:"https?://[^"]+"|'https?://[^']+')
```

Texto de teste inicial:

```text
<a l:href="https://example.test/book">Text</a>
```

Correspondência esperada:

```text
 l:href="https://example.test/book"
```

Contraexemplo que não deve ser encontrado:

```text
<a l:href="#note1">1</a>
```


Limitações e observações: Procura o atributo, não todos os URL do texto. Suporta l e xlink; outros prefixos exigem adaptação. Não verifica a disponibilidade do endereço.

#### K16. Referências locais file:// (Scintilla)

Encontrar uma ligação local que pode não funcionar para o leitor.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:"file://[^"]+"|'file://[^']+')
```

Texto de teste inicial:

```text
<a xlink:href="file:///C:/Book/image.png">Text</a>
```

Correspondência esperada:

```text
 xlink:href="file:///C:/Book/image.png"
```

Contraexemplo que não deve ser encontrado:

```text
<a xlink:href="#image1">Text</a>
```


Limitações e observações: Não abra automaticamente um endereço desconhecido. Encontrá-lo não decide se é necessário incorporar o ficheiro, alterar a referência ou removê-la.

#### K17. Destino de referência vazio (Scintilla)

Encontrar uma referência XLink normalmente vazia.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:""|'')
```

Texto de teste inicial:

```text
<a l:href="">Text</a>
```

Correspondência esperada:

```text
 l:href=""
```

Contraexemplo que não deve ser encontrado:

```text
<a l:href="#note1">Text</a>
```


Limitações e observações: Verifique em separado texto visível vazio e atributo href ausente: são casos distintos.

#### K18. Destino #undefined (Scintilla)

Encontrar uma referência provisória literal.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:"#undefined"|'#undefined')
```

Texto de teste inicial:

```text
<a xlink:href="#undefined">Text</a>
```

Correspondência esperada:

```text
 xlink:href="#undefined"
```

Contraexemplo que não deve ser encontrado:

```text
<a xlink:href="#note1">Text</a>
```


Limitações e observações: Confirme a existência do objeto. undefined não é um nome proibido por XML, embora frequentemente indique uma ligação incompleta.

#### K19. Referências com prefixo bookmark (Scintilla)

Encontrar destinos bookmark típicos do conversor, não todas as referências internas.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:l|xlink):href[ \t]*=[ \t]*(?:"#bookmark[^"]*"|'#bookmark[^']*')
```

Texto de teste inicial:

```text
<a l:href="#bookmark12">Text</a>
```

Correspondência esperada:

```text
l:href="#bookmark12"
```

Contraexemplo que não deve ser encontrado:

```text
<a l:href="#note1">Text</a>
```


Limitações e observações: href="#..." simples encontra qualquer destino interno. bookmark não prova que a ligação seja supérflua; a remoção exige revisão.

#### K20. Referências de retorno Word/FBD (Scintilla)

Encontrar _ftnref e _ednref comuns nos destinos.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:l|xlink):href[ \t]*=[ \t]*(?:"#_(?:ftnref|ednref)[^"]*"|'#_(?:ftnref|ednref)[^']*')
```

Texto de teste inicial:

```text
<a l:href="#_ftnref1">Back</a>
```

Correspondência esperada:

```text
l:href="#_ftnref1"
```

Contraexemplo que não deve ser encontrado:

```text
<a l:href="#note1">Text</a>
```


Limitações e observações: A referência de retorno pode ser necessária à navegação. Não a elimine só pela origem do nome.

#### K21. Referências a notas sem depender da ordem dos atributos (Scintilla)

Encontrar uma abertura a com type=note e XLink-href interno em qualquer ordem.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<a(?=[ \t>])(?=[^>]*[ \t]type[ \t]*=[ \t]*(?:"note"|'note'))(?=[^>]*[ \t](?:l|xlink):href[ \t]*=[ \t]*(?:"#[^"]+"|'#[^']+'))[^>]*>
```

Texto de teste inicial:

```text
<a l:href="#note1" type="note">1</a>
```

Correspondência esperada:

```text
<a l:href="#note1" type="note">
```

Contraexemplo que não deve ser encontrado:

```text
<a type="link" l:href="#note1">1</a>
```


Limitações e observações: Admite type antes de href, xlink e aspas simples. Os atributos verificados devem estar na mesma linha física. Valores com >, comentários e marcação invulgar exigem análise XML. O destino da nota não é verificado.

#### K22. Possíveis marcadores numéricos de notas (Scintilla)

Encontrar números entre parênteses retos, chavetas ou parênteses curvos.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
\[[0-9]+\]|\{[0-9]+\}|\([0-9]+\)
```

Texto de teste inicial:

```text
<p>Text [12], {3}, (4).</p>
```

Correspondências esperadas, por ordem:

```text
[12]
{3}
(4)
```

Contraexemplo que não deve ser encontrado:

```text
<p>[note]</p>
```


Limitações e observações: Podem ser bibliografia, números de fórmulas, explicações ou texto normal. Não cria notas nem verifica unicidade da numeração.

#### K23. Valores Your/Name esquecidos (Scintilla)

Verificar substitutos ingleses típicos nos metadados do nome.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<first-name>Your</first-name>|<last-name>Name</last-name>
```

Texto de teste inicial:

```text
<first-name>Your</first-name>
```

Correspondência esperada:

```text
<first-name>Your</first-name>
```

Contraexemplo que não deve ser encontrado:

```text
<first-name>John</first-name>
```


Limitações e observações: Confirme o contexto de autor/criador e o nome real. Não substitua automaticamente por dados de outra edição.

#### K24. Ilustração por ligar #undefined (Scintilla)

Encontrar image associado ao destino provisório habitual.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<image(?=[ \t/>])[^>]*[ \t](?:l|xlink):href[ \t]*=[ \t]*(?:"#undefined"|'#undefined')[^>]*>
```

Texto de teste inicial:

```text
<image l:href="#undefined"/>
```

Correspondência esperada:

```text
<image l:href="#undefined"/>
```

Contraexemplo que não deve ser encontrado:

```text
<image l:href="#cover"/>
```


Limitações e observações: FB2 usa normalmente XLink-href, não HTML-src. A presença do binary com esse ID verifica-se separadamente. Imagem ausente e referência errada são causas distintas.

#### K25. Declaração windows-1251 (Scintilla)

Encontrar indicação da antiga codificação na declaração XML.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
<\?xml[ \t]+[^?]*encoding[ \t]*=[ \t]*(?:"windows-1251"|'windows-1251')[^?]*\?>
```

Texto de teste inicial:

```text
<?xml version="1.0" encoding="windows-1251"?>
```

Correspondência esperada:

```text
<?xml version="1.0" encoding="windows-1251"?>
```

Contraexemplo que não deve ser encontrado:

```text
<?xml version="1.0" encoding="utf-8"?>
```


Limitações e observações: Não é um erro por si só. Alterar windows-1251 para utf-8 no texto não recodifica os bytes. Use uma operação de gravação ou conversão consistente com a declaração.

#### K26. E comercial sem entidade padrão conhecida (Scintilla)

Encontrar & antes de uma sequência que não corresponde às formas padrão.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
&(?!(?:amp|lt|gt|apos|quot);|#[0-9]+;|#x[0-9A-Fa-f]+;)
```

Texto de teste inicial:

```text
<p>A & B</p>
```

Correspondência esperada:

```text
&
```

Contraexemplo que não deve ser encontrado:

```text
<p>A &amp; B</p>
```


Limitações e observações: & é admissível em CDATA e comentários; DTD pode declarar outras entidades. É um filtro diagnóstico, não um validador. & → &amp; sem contexto pode produzir escape duplicado.

#### K27. Referências internas normais (Scintilla)

Encontrar o destino local #id, distinguindo-o da pesquisa bookmark.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(?:l|xlink):href[ \t]*=[ \t]*(?:"#[^"]+"|'#[^']+')
```

Texto de teste inicial:

```text
<a l:href="#note1">1</a>
```

Correspondência esperada:

```text
l:href="#note1"
```

Contraexemplo que não deve ser encontrado:

```text
<a l:href="https://example.test">Text</a>
```


Limitações e observações: Mostra a referência, não prova a existência de um único destino. Referências pendentes ou duplicadas exigem análise do documento.

#### K28. Separar dois empty-line depois de pesquisa na mesma linha (Scintilla)

Demonstrar a diferença entre limite de pesquisa e inserção de quebra na substituição.

Ação: uma substituição única e controlada.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
(<empty-line[ \t]*/>)[ \t]*(<empty-line[ \t]*/>)
```

Texto de teste inicial:

```text
<empty-line/> <empty-line/>
```

Substituir por:

```text
\1\r\n\2
```

Resultado da substituição:

```text
<empty-line/>
<empty-line/>
```

Contraexemplo que não deve ser encontrado:

```text
<empty-line/>
<empty-line/>
```


Limitações e observações: Scintilla expande a substituição para CRLF. Num documento LF use \1\n\2. Não é um formatador XML universal nem ativa pesquisa multilinha.

#### K29. Espaços duplicados em texto XML simples (Scintilla)

Encontrar um intervalo textual entre etiquetas com vários espaços normais.

Ação: apenas pesquisa e verificação.

«Expressão regular» — ativa; «Apenas palavras completas» — desativada. «Distinguir maiúsculas/minúsculas» — ativa.

Procurar:

```regex
>[^<]*[ \t]{2,}[^<]*<
```

Texto de teste inicial:

```text
<p>one  two</p>
```

Correspondência esperada:

```text
>one  two<
```

Contraexemplo que não deve ser encontrado:

```text
<p>one two</p>
```


Limitações e observações: O resultado inclui delimitadores angulares e o fragmento simples completo. Para corrigir palavras costuma ser melhor Design. Não substitua todo o fragmento XML por um espaço.

### 12. Porque regex não substitui a validação XML

Uma expressão mostra que um fragmento se parece com uma sequência de caracteres pedida. Não prova a correção do documento inteiro: aninhamento, esquema FB2, declarações de espaços de nomes, unicidade de IDs ou existência dos destinos.

Dois `id` iguais em linhas físicas diferentes não podem ser identificados com fiabilidade por uma única comparação do regex atual. O mesmo problema surge com um destino ausente noutra parte do livro. São necessárias a verificação FBE e a análise estrutural.

Não expanda todas as entidades XML: `&lt;` e `&amp;` protegem texto de se tornar marcação. Não elimine tudo o que pareça HTML dentro de CDATA, comentários ou citações de código.

Uma substituição de etiqueta tem de preservar pares, atributos e conteúdo. Alterar só a abertura `<strong>` deixa o fecho anterior. Uma referência de grupo no exemplo não torna estruturalmente segura qualquer substituição posterior.

### 13. Erros frequentes

#### 13.1. Encontram-se etiquetas minúsculas em vez de maiúsculas

Ative Distinguir maiúsculas/minúsculas. Em XML não é cosmético: `[A-Z]` sem essa distinção perde o sentido de verificação das maiúsculas.

#### 13.2. Aparece $1 literal na substituição (Scintilla)

Em Scintilla, use `\1` para o primeiro grupo. `$1` e `${name}` estão disponíveis em PCRE2 no modo Código.

#### 13.3. \p, \K ou lookbehind não funciona (Scintilla)

As propriedades Unicode, `\K` e lookbehind estão disponíveis em PCRE2 no modo Código. Verifique a expressão e a substituição ao transferir um modelo antigo.

#### 13.4. Duas etiquetas adjacentes não são encontradas

Verifique quebra física, espaço antes de `/>`, aspas simples, atributos adicionais e prefixo do espaço de nomes. Adjacência no texto formatado não equivale a adjacência na árvore XML.

#### 13.5. A nota deixa de ser encontrada com outra ordem de atributos (Scintilla)

K21 verifica os atributos numa só linha física. Para uma etiqueta em várias linhas, use PCRE2 e verifique os limites da correspondência.

#### 13.6. O aninhamento strong/emphasis é considerado erro

Estilos diferentes válidos podem aninhar-se. Para verificar repetição do mesmo nome, use referência como K08, não dois grupos independentes com as mesmas alternativas.

#### 13.7. «Bookmark» encontra todas as notas

Uma referência com `#` não é automaticamente um resíduo bookmark. Separe a análise geral K27 do prefixo específico K19.

#### 13.8. A substituição danifica o texto visível

Em Código, espaços e fragmentos podem estar em texto, atributos, comentários ou dados binários. Anule e restrinja âmbito ou padrão. O nome «substituição segura» não anula o contexto XML.

### 14. Limites de Scintilla

Não use UCP, propriedades PCRE2, lookbehind, grupos com nome do JavaScript moderno/PCRE2, grupos atómicos, quantificadores possessivos, branch reset, sub-rotinas, verbos PCRE2, `\K`, `\G` ou comandos de formatação Design.

As opções inline PCRE2 não substituem as caixas do diálogo Source. As funções do JavaScript mais recente não aparecem automaticamente no ECMAScript C++11.

MatchOnLines continua a trabalhar por linhas independentemente da sequência de quebra escrita no padrão. Uma compilação local por outro motor não confirma compatibilidade FBE.

As propriedades Unicode, `\K` e lookbehind estão disponíveis em PCRE2 no modo Código. Verifique a expressão e a substituição ao transferir um modelo antigo.

### 15. Desempenho e linhas XML compridas

Um padrão curto não é necessariamente rápido. Repetições ilimitadas e alternativas compridas concorrentes podem tornar lentas linhas enormes, sobretudo uma única linha com todo o documento ou grande conteúdo binary.

Comece, se possível, por um nome concreto de etiqueta/atributo e use uma classe limitada em vez de «qualquer carácter». Receitas separadas são mais fáceis de confirmar e anular do que procurar todos os erros ao mesmo tempo.

Não una todas as linhas para contornar MatchOnLines: altera o documento e não garante um tempo aceitável.

### 16. Verificação após substituir

Compare o intervalo esperado com o real. Nas capturas, verifique aspas, prefixos, delimitadores angulares e fechos. Confirme que comentários, CDATA e binary não foram alterados involuntariamente.

Valide FB2, guarde e reabra após mudanças significativas. Verifique a passagem Código ↔ Design, notas, ilustrações e texto visível. Ao mudar um identificador, verifique o objeto e todas as referências associadas.

### 17. Fontes e âmbito de aplicação

[S1] [Documentação oficial Scintilla, Searching: modo C++11, opções de pesquisa e SCI_REPLACETARGETRE.](https://www.scintilla.org/ScintillaDoc.html#Searching)

[S2] [W3C XML 1.0 e Namespaces in XML: nomes, atributos, entidades e espaços de nomes.](https://www.w3.org/TR/xml/) · [Namespaces in XML](https://www.w3.org/TR/xml-names/)
