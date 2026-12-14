# Příručka regulárních výrazů — Kód

:::note
Ruská slova v příkladech zůstávají beze změny; pravidla závislá na jazyce před použitím na český text zkontrolujte.
:::

Úplná příručka hledání a nahrazování ve zdrojovém XML knihy v FictionBook Editor Next.

- [I. Hledání a nahrazování v XML](regex-source.html#xml-general)
- [II. PCRE2 — doporučený modul](regex-source.html#xml-pcre2)
- [III. Scintilla — režim kompatibility](regex-source.html#xml-scintilla)

## I. Hledání a nahrazování v XML {#xml-general}

### Režimy hledání v XML

Vyberte režim v seznamu nad možnostmi hledání.

Běžný text vyhledává známá slova, značky a úryvky doslovně včetně zpětných lomítek. Rozšířený také vyhledává doslovně a umožňuje zadávat konce řádků, tabulátory a kódy Unicode. Znaky regulárních výrazů jsou v obou režimech doslovné.

Regex (PCRE2) doporučujeme pro nové vzory s proměnlivým odsazením a hodnotami atributů. Regex (Scintilla) používá starší šablony XML a hledá uvnitř jednotlivých fyzických řádků. Před změnou nástroje vzor ověřte.

| Funkce | Běžný text | Rozšířený | PCRE2 | Scintilla |
| --- | --- | --- | --- | --- |
| Doslovné hledání | Ano | Ano | S uvozením | S uvozením |
| Víceřádkové úryvky | Ano | Ano | Ano | Ne |
| Únikové sekvence v dotazu | Ne | Ano | Ano | Omezeně |
| Doslovné znaky `.*+?[]()` | Ano | Ano | Ne | Ne |
| Různá odsazení a konce řádků v jednom dotazu | Ne | Ne | Ano | Uvnitř fyzického řádku |
| Zachytávací skupiny | Ne | Ne | Ano | Ano |
| Pojmenované skupiny | Ne | Ne | Ano | Ne |
| Vlastnosti Unicode | Ne | Ne | Ano | Ne |
| Zpětná podmínka (lookbehind) | Ne | Ne | Ano, s omezeními PCRE2 | Ne |
| Staré šablony regexů XML | Nevztahuje se | Nevztahuje se | Bez záruky | Ano |
| Vyžaduje znalost regulárních výrazů | Ne | Ne | Ano | Ano |

Tabulka porovnává hledání. Pravidla náhrad jsou uvedena níže. PCRE2 nastavuje kotvy řádku a chování tečky nezávisle. UCP používá vlastnosti Unicode u tříd jako `\w`.

### Praktické příklady pro FB2

#### Prázdný nadpis

Úryvek má konce řádků CRLF a odsazení dvěma mezerami.

```xml
<title>
  <empty-line/>
</title>
```

V běžném režimu zkopírujte celý úryvek ze zdrojového kódu. Konce řádků i obě mezery musí souhlasit. Čtyři mezery již dají jiný výsledek.

V rozšířeném režimu zadejte přesný dotaz s CRLF. Pro knihu s LF použijte druhý dotaz.

```text
<title>\r\n  <empty-line/>\r\n</title>
```

```text
<title>\n  <empty-line/>\n</title>
```

PCRE2 najde varianty se dvěma a čtyřmi mezerami, tabulátory i konci řádků a také varianty bez odsazení, včetně `<title><empty-line/></title>` a značky `<empty-line />`. DOTALL není potřeba, protože `\s` zahrnuje konce řádků.

```regex
<title>\s*<empty-line\s*/>\s*</title>
```

Ve Scintille může stejný výraz najít jednořádkovou variantu. Víceřádkové varianty překračují fyzické řádky.

#### Doslovné závorky a interpunkce

```text
[1.2] (Примечание?)
```

V běžném a rozšířeném režimu použijte přímo zdrojový text. Pro vyhledání včetně následujícího CRLF použijte v rozšířeném režimu druhý dotaz.

```text
[1.2] (Примечание?)\r\n
```

V PCRE2 uvoďte hranaté a kulaté závorky, tečku i otazník. Druhý řádek zahrnuje CRLF.

```regex
\[1\.2\] \(Примечание\?\)
```

```regex
\[1\.2\] \(Примечание\?\)\r\n
```

#### Nahradit dva sousední prázdné řádky FB2 jedním

```xml
<empty-line/>
<empty-line/>
```

Rozšířený režim vyžaduje přesný CRLF. PCRE2 připouští mezi prvky různé mezery, tabulátory a konce řádků. V obou případech použijte náhradu `<empty-line/>`. Před hromadnou náhradou zkontrolujte záměrně ponechané prázdné řádky.

```text
<empty-line/>\r\n<empty-line/>
```

```regex
<empty-line\s*/>\s*<empty-line\s*/>
```

Nahradit za

```text
<empty-line/>
```

#### Únikové sekvence rozšířeného režimu

| Sekvence | Význam |
| --- | --- |
| `\r` | Návrat vozíku |
| `\n` | Přechod na nový řádek |
| `\t` | Tabulátor |
| `\\` | Doslovné zpětné lomítko |
| `\x41` | Dvě hexadecimální číslice |
| `\u00A0` | Čtyři hexadecimální číslice |
| `\x{202F}` | Jedna až šest hexadecimálních číslic |

CRLF je CR následovaný LF. LF je jeden přechod na nový řádek, CR jeden návrat vozíku. Rozšířený režim přesně porovnává odsazení i konce řádků. Doslovné zpětné lomítko zadejte jako `\\`.

#### Víceřádkové příklady

- `<title>\s*<empty-line\s*/>\s*</title>`
- `</section>\s*<section>`
- `<section>\s*<title>\s*<p>`
- `</p>\s*<empty-line\s*/>\s*<image\b`
- `(<empty-line\s*/>\s*){2,}`
- `(?<word>\p{L}+)\R`

Starší šablony XML bez určeného nástroje používají Regex (Scintilla).

Návrh popisuje [regex-design.md](regex-design.md).


### Začátek nového oddílu s názvem {#takir-section-title}

```xml
</section>
<section>
  <title>
    <p>II</p>
  </title>
```

V Kódu vyberte úsek od `</section>` po `<p>` včetně. Ctrl+F vyplní vyhledávací pole, Ctrl+H totéž udělá v okně pro nahrazení. Běžné hledání zachová konce řádků a odsazení. Rozšířené hledání je převede na vratné escape sekvence jako doslovné hledání v AkelPadu a Notepad++. Pro CRLF vznikne dotaz níže. Nabídku zvláštních znaků otevřete tlačítkem ?. Kontextová nabídka umožňuje vložit hotový výraz beze změny.

```text
</section>\r\n<section>\r\n  <title>\r\n    <p>
```

PCRE2 také vyplní přesný dotaz a ošetří metaznaky. Pokud se konce řádků nebo odsazení liší, zadejte následující výraz ručně.

```regex {#takir-pcre2-pattern}
</section>\s*<section>\s*<title>\s*<p>
```

Scintilla hledá pouze v rámci jednoho fyzického řádku. Běžné, rozšířené i PCRE2 hledání zvýrazní celou shodu včetně konců řádků a odsazení.

## II. PCRE2 — doporučený modul {#xml-pcre2}

### Shody a hranice {#pcre2-boundaries}

PCRE2 prohledává celý XML zdroj. S MULTILINE se `^` a `$` vážou na fyzické řádky, zatímco `\A` a `\z` vždy označují hranice dokumentu. DOTALL samostatně povoluje tečce najít konec řádku. `\R` najde sekvenci konce řádku.

### Unicode a skupiny {#pcre2-groups}

Třída `\p{L}` vyhledá písmena podle Unicode. UCP používá vlastnosti Unicode pro `\w`, `\d`, `\s` a související hranice slov. `(...)` je číslovaná skupina, `(?<name>...)` pojmenovaná a `(?:...)` bez zachycení. `(?=...)` a `(?!...)` kontrolují následující kontext, `(?<=...)` a `(?<!...)` předchozí kontext v mezích délky PCRE2.

### Nahrazení a zrušení {#pcre2-replacement}

`$0` vloží celou shodu, `$1` první skupinu a `${name}` pojmenovanou skupinu. Před hromadným nahrazením zkontrolujte rozsahy pomocí Najít vše. Escape ruší počítání, hledání nebo přípravu hromadného nahrazení. Použití připravených změn tvoří jednu skupinu pro Zpět. U dlouhých řádků používejte konkrétní značky a omezená opakování.

[Praktické ukázky víceřádkového hledání](regex-source.html#heading-2).

## III. Scintilla — režim kompatibility {#xml-scintilla}

Recepty K01–K29 byly ověřeny ve Scintille. Při přenosu do PCRE2 ověřte výraz, rozsah a náhradu na kopii knihy.

### 1. K čemu slouží hledání v Kódu

Kód ukazuje XML značky, atributy, odkazy, entity a text knihy. Hodí se pro audit FB2: prázdné prvky, importované HTML, provizorní odkazy, neobvyklé atributy a zbytky konverze.

:::note
Regex zkoumá text XML, ne parsovaný strom DOM. Strukturu ověřte nástrojem pro XML.
:::

Pro obyčejnou jazykovou korekturu bývá pohodlnější Návrh. Shoda ve zdrojovém XML může být v atributu, komentáři, CDATA, názvu souboru nebo binárním obsahu, nejen v knižním textu. Myslete na to před nahrazením.

„Pouze vyhledání a kontrola“ poskytuje kandidáty, ne důkaz chyby XML či textu. Dokonce mezery mohou být významové; neexistuje univerzálně bezpečná náhrada v libovolném XML.

### 2. Rychlý začátek

Uložte kopii knihy, otevřete hledání ve zdrojovém kódu a vyberte Regex (Scintilla). V příkladech se obvykle rozlišuje velikost písmen a nehledají se pouze celá slova.

Jednoduchý prázdný odstavec:

```regex
<p>[ \t]*</p>
```

Najde `<p></p>` a `<p>   </p>` na jednom fyzickém řádku, nikoli `<p>Текст</p>`. Automaticky nemažte ani nepřevádějte na `<empty-line/>`: jejich strukturální role se může lišit.

:::example
Najít: <p>[ \t]*</p>
Vstup: <p>   </p>
Shoda: <p>   </p>
Očekáváno: Před změnou XML tento odstavec zkontrolujte.
:::

Kopírujte jen vzor, bez `/.../g`, uvozovek řetězce C++ a zdvojení lomítek z JSON.

### 3. Režim kompatibility Scintilla

FBE používá Scintillu s `SCFIND_REGEXP` a `SCFIND_CXX11REGEX`: regulární výrazy C++ s gramatikou ECMAScript, nikoli PCRE2 ani všechny funkce moderního JavaScriptu. [S1]

Scintilla má i starší základní modul s odlišnými pravidly. Nezaměňujte staré zachycovací závorky s escape za režim C++11 FBE: `(слово)` zachycuje, `\(слово\)` vyžaduje skutečné závorky.

Unicode text není zakázán, ale UCP a vlastnosti PCRE2 nejsou k dispozici. Třídy závisejí na standardní knihovně; `\w` neznamená všechna písmena libovolného jazyka. Pro předvídatelné ASCII používejte `[A-Za-z0-9_]`, pro ruštinu `[А-Яа-яЁё]`, které nezahrnuje celou cyrilici.

#### 3.1. Hlavní rozdíly proti Návrhu

| Vlastnost | PCRE2 · Návrh | Scintilla · Kód |
| --- | --- | --- |
| Hledaný objekt | Textová reprezentace knihy | Zdrojové XML |
| Modul | PCRE2-16 | Scintilla C++11 |
| UCP a Unicode vlastnosti | Dostupné v profilu PCRE2 | Bez syntaxe vlastností PCRE2 |
| Lookbehind | Dostupný s omezeními PCRE2 | Nepodporován |
| První skupina v náhradě | `$1` či `\1` | `\1` |
| Formátování náhrady | Příkazy FBE | Jen XML text |
| Přesah fyzického řádku | Závisí na reprezentaci; náhrady mezi odstavci omezené | V současné cestě nepodporován |

### 4. Hledání po řádcích ve Scintille

Ve Scintilla cestě FBE funkce `MatchOnLines` zpracovává vzor na každém fyzickém řádku zvlášť. Řádek může být velmi dlouhý; jeho zalomení na obrazovce není nový fyzický řádek.

:::warning
Scintilla hledá v mezích fyzického řádku. Pro víceřádkové hledání v Kódu použijte PCRE2, pro přesný úsek běžné či rozšířené hledání.
:::

Porovnejte:

```xml
<empty-line/> <empty-line/>
```

s:

```xml
<empty-line/>
<empty-line/>
```

Scintilla najde dvojici v prvním úseku. Druhý úsek obsahuje fyzický konec řádku. PCRE2 najde obě dvojice jedním výrazem.

[Praktické ukázky víceřádkového hledání](regex-source.html#heading-2).

Hledání po řádcích nebrání vložení konce řádku náhradou. Jde o jinou operaci, ukázanou v K28. Rozlišujte nalezení přes hranici a vložení hranice do výsledku.

#### 4.1. Práce s víceřádkovým XML

Atribut na vlastním řádku lze často najít samostatně, bez celé otevírací značky. Pro vztahy mezi řádky použijte strukturální nástroje FBE, validátor, skript nebo nástroj XML.

Nemažte všechny konce řádků kvůli jedinému vzoru. Mohlo by se změnit znění, komentáře, CDATA a čitelnost. Nejdříve zjistěte, zda skutečně potřebujete víceřádkovou shodu.

### 5. Znaky a escapování

Obyčejný znak znamená sám sebe. Metaznak hledaný doslovně začněte zpětným lomítkem.

| Hledaný text | Výraz |
| --- | --- |
| Tečka | `\.` |
| Plus | `\+` |
| Otazník | `\?` |
| Hvězdička | `\*` |
| Kulatá závorka | `\(` nebo `\)` |
| Číslo v hranatých závorkách | `\[[0-9]+\]` |
| Zpětné lomítko | `\\` |

`.` znamená jeden znak dostupného úseku, ne doslovnou tečku. V UTF-8 záleží skutečné zpracování na adaptéru Scintilla a standardní knihovně. Neměřte emoji podle představy „jedna tečka = jeden viditelný znak“.

`\r` a `\n` zapisují CR/LF, ale hledání přes řádky tím nezapnete. Pro mezery a tabulátory použijte `[ \t]`.

PCRE2 `\Q...\E` zde není přenositelné označení doslovného úseku. Escapujte jednotlivé metaznaky.

### 6. Třídy, rozsahy a hranice slov

`[abc]` vybere jeden znak sady, `[a-z]` znak rozsahu a `[^abc]` znak mimo sadu. Opakování lze přidat za třídu: `[0-9]+`.

| Třída | Praktický význam |
| --- | --- |
| `[0-9]` | ASCII číslice |
| `[A-Za-z]` | ASCII latinské písmeno |
| `[ \t]` | Obyčejná mezera nebo tabulátor |
| `[^<]` | Dostupný znak jiný než < |
| `[^"']` | Znak jiný než oba typy rovných uvozovek |
| `\d`, `\D` | Třída číslic a její doplněk podle implementace |
| `\s`, `\S` | Bílý znak a jeho doplněk |
| `\w`, `\W` | Slovní znak a jeho doplněk |

Negovaná třída nerozumí XML. `[^<]*` je užitečné pro jednoduchý obsah mezi značkami, ne úplný parser entit, komentářů a CDATA.

`\b` znamená hranici slova a `\B` její nepřítomnost. U atributů to nestačí: `id` může být za dvojtečkou v jiném názvu. Vhodnější je výslovný oddělovač atributu — začátek řádku, mezera nebo tabulátor.

### 7. Kotvy a opakování

`^` a `$` označují začátek a konec fyzického řádku současné cesty. Pro řádek z vodorovných mezer:

```regex
^[ \t]+$
```

Smazání shody neodstraní samotný řádek: jeho konec nebyl součástí výsledku.

| Kvantifikátor | Počet opakování |
| --- | --- |
| `?` | Nula či jedno |
| `*` | Nula či více |
| `+` | Jedno či více |
| `{3}` | Přesně tři |
| `{3,}` | Alespoň tři |
| `{2,5}` | Dvě až pět |

C++11 dovoluje líné formy jako `*?` a `+?`. U XML atributu je často přehlednější vyloučit uzavírací uvozovku:

```regex
"[^"\r\n]*"
```

To platí pro dvojité uvozovky; jednoduché potřebují odpovídající větev.

Nepřenášejte přivlastňovací kvantifikátory, atomické skupiny ani inline volby PCRE2.

### 8. Skupiny, alternativa a lookahead

`( ... )` zachytí text pro odkazy a náhradu. `(?: ... )` seskupuje bez čísla.

Výběr značek:

```regex
<(?:strong|emphasis)>
```

Číselný odkaz může svázat otevírací a zavírací názvy jednoduchého jednořádkového úseku:

```regex
<(strong|emphasis)>[ \t]*</\1>
```

Vyžaduje shodný název, neověřuje libovolné XML vnoření.

`(?=...)` a `(?!...)` ověřují následující text bez jeho zahrnutí. Hranice za názvem zabrání tomu, aby `<a` znamenalo i začátek `<author>`:

```regex
<a(?=[ \t>])
```

Levý kontext zachyťte a vraťte v náhradě: lookbehind není dostupný. `(?<=...)` z Návrhu sem nekopírujte.

### 9. Nahrazování ve Scintille

Ve Scintille použijte pro první skupinu `\1`. `$1` a `${name}` lze použít v PCRE2 v Kódu. [S1]

#### 9.1. Odkazy na skupiny

| V poli náhrady | Význam |
| --- | --- |
| `\0` | Celá shoda |
| `\1` … `\9` | Obsah příslušných skupin |
| `$1` | Není odkazem na skupinu této cesty |

Najít:

```regex
\(([0-9]+)\)
```

Nahradit za:

```text
[\1]
```

`(12)` se změní na `[12]`. Smysl to má jen ve zvoleném kontextu: číslo v kulatých závorkách nemusí být poznámkou.

Dolar ve Source není třeba zdvojovat podle pravidel cizího systému. Zpětné lomítko naopak zůstává řídicím znakem.

#### 9.2. Řídicí znaky v náhradě

Scintilla interpretuje `\t`, `\n`, `\r` a `\\` jako tabulátor, LF, CR a doslovné zpětné lomítko. To neumožňuje hledání přes fyzické řádky.

Pro CRLF použijte `\r\n`, pro LF `\n`, podle dokumentu. Nevytvářejte omylem smíšené konce řádků.

PCRE2 zápis `\x{00A0}` nevloží Unicode znak; pro NBSP je nutný skutečný znak. `\U`, `\L`, `\T`, `\S`, `\E`, `\Q` z Návrhu zde neřídí velikost ani formátování.

#### 9.3. Mazání a integrita XML

Prázdné pole smaže nalezený rozsah. Smazání prázdného prvku, atributu nebo odkazu může poškodit dokument i po správném vyhledání. Strukturální postupy jsou proto převážně diagnostické.

Změna `id` na jediném místě může zanechat odkazy na starou hodnotu. U souvisejících objektů používejte přejmenování ID ve FBE, ne nezávislé textové náhrady.

### 10. Jak číst XML postupy

XML rozlišuje velikost: `<p>` a `<P>` jsou jiné názvy. Pořadí atributů neurčuje význam; hodnoty mohou být v jednoduchých nebo dvojitých uvozovkách a kolem `=` jsou přípustné mezery. Příklady pokrývají běžné varianty, pokud to nepřiměřeně nezkomplikuje vzor. [S2]

`l:` a `xlink:` jsou běžné prefixy XLink FB2. Význam určuje deklarace `xmlns`, nikoli samotný název prefixu. Vzor s těmito dvěma názvy nepozná automaticky jiný; upravte jej podle deklarace.

Mnohé ukázky přibližují obsah otevíracího tagu pomocí `[^>]*`. Pro běžné FB2 je to praktické, ale `>` může legálně být uvnitř hodnoty atributu. Také komentáře a CDATA mohou obsahovat text podobný značkám. Jde o výběr kandidátů ke kontrole, ne úplnou validaci či slepou přestavbu XML.

„Prázdný prvek“ není vždy chyba schématu a „číselná entita“ není nutně poškozený znak. Provizorní název, zvláštní identifikátor nebo externí odkaz mohou být oprávněné.

### 11. Praktické postupy FB2/XML

Není-li uvedeno jinak, všechny zúčastněné části musí ležet na jednom fyzickém řádku. Při hledání celé otevírací značky na něj patří i kontrolované atributy. Vzor hledající jen atribut tuto podmínku na celou značku neklade.

#### K01. Mezery na konci fyzického řádku (Scintilla)

Najít koncové obyčejné mezery a tabulátory.

Akce: nahrazení po kontrole.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
[ \t]+$
```

Výchozí testovací text:

```text
<p>Текст</p>
```

Tentýž testovací text s viditelnými značkami:

```text
<p>Текст</p>␠␠␠
```

Značka ␠ znamená obyčejnou mezeru, [TAB] tabulátor, [NBSP] U+00A0, [NNBSP] U+202F a [ZWSP] U+200B. Jde o vysvětlující zápis; tyto značky se do knihy nevkládají.

Nahradit za: nechte pole úplně prázdné. Nepište slovo „prázdné“.

Výsledek nahrazení:

```text
<p>Текст</p>
```

Protipříklad, který se nemá najít:

```text
<p>Текст</p>
```


Omezení a poznámky: Nemaže konec řádku. Ve smíšeném XML, CDATA či oblastech významových mezer může být konec součástí textu. Globální čištění neoznačujte za bezpodmínečně bezpečné.

#### K02. Vyčistit řádek jen s mezerami (Scintilla)

Odstranit bílá místa z řádku bez dalšího obsahu.

Akce: nahrazení po kontrole.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
^[ \t]+$
```

Výchozí testovací text:

```text

<p>Text</p>
```

Tentýž testovací text s viditelnými značkami:

```text
␠␠␠[TAB]
<p>Text</p>
```

Značka ␠ znamená obyčejnou mezeru, [TAB] tabulátor, [NBSP] U+00A0, [NNBSP] U+202F a [ZWSP] U+200B. Jde o vysvětlující zápis; tyto značky se do knihy nevkládají.

Nahradit za: nechte pole úplně prázdné. Nepište slovo „prázdné“.

Výsledek nahrazení:

```text

<p>Text</p>
```

Protipříklad, který se nemá najít:

```text
<p>Text</p>
```


Omezení a poznámky: Řádek zůstane prázdný: LF/CRLF nebyly součástí nálezu. Nejde o odstranění všech prázdných fyzických řádků.

#### K03. Mezera před koncem prázdného prvku (Scintilla)

Najít obyčejný odstup těsně před />.

Akce: nahrazení po kontrole.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
[ \t]+/>
```

Výchozí testovací text:

```text
<empty-line />
```

Nahradit za:

```text
/>
```

Výsledek nahrazení:

```text
<empty-line/>
```

Protipříklad, který se nemá najít:

```text
<empty-line/>
```


Omezení a poznámky: XML dovoluje obě podoby. Jde o kosmetiku, ne povinnou opravu. Sekvence může být v textu či komentáři, takže globální změnu kontrolujte.

#### K04. Jednoduchý prázdný odstavec (Scintilla)

Zkontrolovat dvojici p bez textu.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<p>[ \t]*</p>
```

Výchozí testovací text:

```text
<p>  </p><p>Text</p>
```

Očekávaná shoda:

```text
<p>  </p>
```

Protipříklad, který se nemá najít:

```text
<p>Text</p>
```


Omezení a poznámky: Nepokrývá atributy, konce řádků, entitu NBSP nebo vnořenou značku. Prázdný odstavec a empty-line nejsou automaticky zaměnitelné.

#### K05. Dvě empty-line na stejném řádku (Scintilla)

Najít sousední prázdné FB2 řádky zapsané na jedné fyzické řádce.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<empty-line[ \t]*/>[ \t]*<empty-line[ \t]*/>
```

Výchozí testovací text:

```text
<empty-line/> <empty-line />
```

Očekávaná shoda:

```text
<empty-line/> <empty-line />
```

Protipříklad, který se nemá najít:

```text
<empty-line/>
<empty-line/>
```


Omezení a poznámky: Dovoluje jen obyčejné mezery a tabulátory. Konec řádku mezi prvky je záměrně vyloučen. Dvojice prázdných řádků může oddělovat scény.

#### K06. Prázdná důležitá metadata (Scintilla)

Zkontrolovat několik jednoduchých metadatových polí bez hodnoty.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<(book-title|first-name|middle-name|last-name|genre|lang)>[ \t]*</\1>
```

Výchozí testovací text:

```text
<book-title> </book-title>
```

Očekávaná shoda:

```text
<book-title> </book-title>
```

Protipříklad, který se nemá najít:

```text
<book-title>Book</book-title>
```


Omezení a poznámky: Ne všechna pole jsou vždy povinná. Regex neověřuje schéma FB2, rodiče ani správnost vyplněných hodnot.

#### K07. Prázdné inline formátování (Scintilla)

Najít prázdné párové prvky formátování.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<(strong|emphasis|strikethrough)>[ \t]*</\1>
```

Výchozí testovací text:

```text
<strong> </strong>
```

Očekávaná shoda:

```text
<strong> </strong>
```

Protipříklad, který se nemá najít:

```text
<strong>Text</strong>
```


Omezení a poznámky: NBSP, atributy a vnoření vyžadují jiné pravidlo. Před odstraněním ověřte strukturální význam.

#### K08. Stejné formátování vnořené do sebe (Scintilla)

Rozlišit strong/strong od správného strong/emphasis.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<(strong|emphasis)>[ \t]*<\1(?=[ \t>])
```

Výchozí testovací text:

```text
<strong><strong>Text</strong></strong>
```

Očekávaná shoda:

```text
<strong><strong
```

Protipříklad, který se nemá najít:

```text
<strong><emphasis>Text</emphasis></strong>
```


Omezení a poznámky: Druhý výběr není nezávislý: odkaz vyžaduje první název. Nález neobsahuje celý prvek a není určen k prostému smazání.

#### K09. Možné HTML značky po importu (Scintilla)

Najít běžné HTML názvy k ověření ve FB2.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
</?(?:b|i|br|div|span|font)(?=[ \t/>])[^>]*>
```

Výchozí testovací text:

```text
<div>Text</div>
```

Očekávané shody postupně:

```text
<div>
</div>
```

Protipříklad, který se nemá najít:

```text
<section><p>Text</p></section>
```


Omezení a poznámky: Text v komentáři nebo CDATA může také vyhovět. Nenahrazujte b za strong či i za emphasis bez kontroly obsahu a atributů.

#### K10. Značka velkými písmeny (Scintilla)

Najít běžné názvy značek celé z velkých písmen.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
</?[A-Z][A-Z0-9_.:-]*(?=[ \t/>])[^>]*>
```

Výchozí testovací text:

```text
<P>Text</P>
```

Očekávané shody postupně:

```text
<P>
</P>
```

Protipříklad, který se nemá najít:

```text
<p>Text</p>
```


Omezení a poznámky: Rozlišování velikosti musí být zapnuté, jinak se najde i obyčejné p. Vzor neobsahuje všechny legální XML Unicode názvy a nehodnotí jmenné prostory.

#### K11. HTML entita NBSP (Scintilla)

Najít doslovné &nbsp; ve zdrojovém souboru.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
&nbsp;
```

Výchozí testovací text:

```text
<p>&nbsp;</p>
```

Očekávaná shoda:

```text
&nbsp;
```

Protipříklad, který se nemá najít:

```text
<p>&#160;</p>
```


Omezení a poznámky: Bez odpovídající deklarace není &nbsp; jednou z pěti předdefinovaných XML entit. Ověřte DTD a komentáře. Nerozvíjejte hromadně všechny entity.

#### K12. Číselné odkazy na znaky (Scintilla)

Najít desítkový nebo šestnáctkový zápis znaku.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
&#(?:[0-9]+|x[0-9A-Fa-f]+);
```

Výchozí testovací text:

```text
<p>&#160; &#xA0;</p>
```

Očekávané shody postupně:

```text
&#160;
&#xA0;
```

Protipříklad, který se nemá najít:

```text
<p>&amp;</p>
```


Omezení a poznámky: Obě formy mohou být platné. Kontroluje se tvar, ne platnost kódového bodu. Rozvedení &lt; na < v textu může XML poškodit.

#### K13. Prázdné id (Scintilla)

Najít nevyplněný běžný atribut id v obou typech uvozovek.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:^|[ \t])id[ \t]*=[ \t]*(?:""|'')
```

Výchozí testovací text:

```text
<section id="">
```

Očekávaná shoda:

```text
 id=""
```

Protipříklad, který se nemá najít:

```text
<section id="s1">
```


Omezení a poznámky: Mezera před atributem je součást shody. Prefixová jména jako xml:id se nehledají. Nové ID vyžaduje jedinečnost a aktualizované odkazy, což regex neřeší.

#### K14. Seznam hodnot id (Scintilla)

Najít vyplněné běžné identifikátory pro kontrolu názvů.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:^|[ \t])id[ \t]*=[ \t]*(?:"[^"]+"|'[^']+')
```

Výchozí testovací text:

```text
<section id="s1">
```

Očekávaná shoda:

```text
 id="s1"
```

Protipříklad, který se nemá najít:

```text
<section id="">
```


Omezení a poznámky: Seznam nepotvrzuje jedinečnost ani přípustnost ID. Související objekty přejmenovávejte funkcí FBE.

#### K15. Externí odkazy HTTP(S) (Scintilla)

Najít href s běžným XLink prefixem a externí adresou.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:"https?://[^"]+"|'https?://[^']+')
```

Výchozí testovací text:

```text
<a l:href="https://example.test/book">Text</a>
```

Očekávaná shoda:

```text
 l:href="https://example.test/book"
```

Protipříklad, který se nemá najít:

```text
<a l:href="#note1">1</a>
```


Omezení a poznámky: Hledá atribut, ne všechny URL v textu. Zahrnuje l a xlink; jiné prefixy doplňte zvlášť. Neověřuje dostupnost adresy.

#### K16. Místní odkazy file:// (Scintilla)

Najít místní souborový odkaz, který nemusí u čtenáře fungovat.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:"file://[^"]+"|'file://[^']+')
```

Výchozí testovací text:

```text
<a xlink:href="file:///C:/Book/image.png">Text</a>
```

Očekávaná shoda:

```text
 xlink:href="file:///C:/Book/image.png"
```

Protipříklad, který se nemá najít:

```text
<a xlink:href="#image1">Text</a>
```


Omezení a poznámky: Neotvírejte automaticky neznámé adresy. Nález nerozhodne, zda soubor vložit, odkaz změnit nebo odstranit.

#### K17. Prázdný cíl odkazu (Scintilla)

Najít běžný prázdný XLink odkaz.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:""|'')
```

Výchozí testovací text:

```text
<a l:href="">Text</a>
```

Očekávaná shoda:

```text
 l:href=""
```

Protipříklad, který se nemá najít:

```text
<a l:href="#note1">Text</a>
```


Omezení a poznámky: Zvlášť kontrolujte prázdný viditelný text a zcela chybějící atribut href: jde o odlišné případy.

#### K18. Cíl #undefined (Scintilla)

Najít doslovný provizorní odkaz.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:^|[ \t])(?:l|xlink):href[ \t]*=[ \t]*(?:"#undefined"|'#undefined')
```

Výchozí testovací text:

```text
<a xlink:href="#undefined">Text</a>
```

Očekávaná shoda:

```text
 xlink:href="#undefined"
```

Protipříklad, který se nemá najít:

```text
<a xlink:href="#note1">Text</a>
```


Omezení a poznámky: Ověřte skutečnou existenci objektu. undefined není XML zakázaný název, i když často signalizuje nedokončené připojení.

#### K19. Odkazy s prefixem bookmark (Scintilla)

Najít typické konverzní cíle bookmark, nikoli všechny vnitřní odkazy.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:l|xlink):href[ \t]*=[ \t]*(?:"#bookmark[^"]*"|'#bookmark[^']*')
```

Výchozí testovací text:

```text
<a l:href="#bookmark12">Text</a>
```

Očekávaná shoda:

```text
l:href="#bookmark12"
```

Protipříklad, který se nemá najít:

```text
<a l:href="#note1">Text</a>
```


Omezení a poznámky: Samotné href="#..." najde libovolný vnitřní odkaz. bookmark nedokazuje nadbytečnost; mazat až po posouzení.

#### K20. Zpětné odkazy Word/FBD (Scintilla)

Najít obvyklá _ftnref a _ednref v cílech.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:l|xlink):href[ \t]*=[ \t]*(?:"#_(?:ftnref|ednref)[^"]*"|'#_(?:ftnref|ednref)[^']*')
```

Výchozí testovací text:

```text
<a l:href="#_ftnref1">Back</a>
```

Očekávaná shoda:

```text
l:href="#_ftnref1"
```

Protipříklad, který se nemá najít:

```text
<a l:href="#note1">Text</a>
```


Omezení a poznámky: Zpětný odkaz může sloužit navigaci. Neodstraňujte jej jen podle původu názvu.

#### K21. Odkazy poznámek bez závislosti na pořadí atributů (Scintilla)

Najít otevírací a s type=note a vnitřním XLink-href v libovolném pořadí.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<a(?=[ \t>])(?=[^>]*[ \t]type[ \t]*=[ \t]*(?:"note"|'note'))(?=[^>]*[ \t](?:l|xlink):href[ \t]*=[ \t]*(?:"#[^"]+"|'#[^']+'))[^>]*>
```

Výchozí testovací text:

```text
<a l:href="#note1" type="note">1</a>
```

Očekávaná shoda:

```text
<a l:href="#note1" type="note">
```

Protipříklad, který se nemá najít:

```text
<a type="link" l:href="#note1">1</a>
```


Omezení a poznámky: Povoluje i type před href, xlink a jednoduché uvozovky. Všechny kontrolované atributy musí být na stejném fyzickém řádku. Hodnoty s >, komentáře a neobvyklé značky potřebují XML parser. Cíl poznámky se nekontroluje.

#### K22. Možné číselné značky poznámek (Scintilla)

Najít čísla v hranatých, složených nebo kulatých závorkách.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
\[[0-9]+\]|\{[0-9]+\}|\([0-9]+\)
```

Výchozí testovací text:

```text
<p>Text [12], {3}, (4).</p>
```

Očekávané shody postupně:

```text
[12]
{3}
(4)
```

Protipříklad, který se nemá najít:

```text
<p>[note]</p>
```


Omezení a poznámky: Mohou to být bibliografické odkazy, čísla vzorců, vysvětlení nebo obyčejný text. Postup nevytváří poznámky ani nehlídá jedinečné číslování.

#### K23. Zapomenuté hodnoty Your/Name (Scintilla)

Zkontrolovat běžné anglické zástupné hodnoty jména v metadatech.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<first-name>Your</first-name>|<last-name>Name</last-name>
```

Výchozí testovací text:

```text
<first-name>Your</first-name>
```

Očekávaná shoda:

```text
<first-name>Your</first-name>
```

Protipříklad, který se nemá najít:

```text
<first-name>John</first-name>
```


Omezení a poznámky: Ověřte autora/tvůrce souboru a pravé jméno. Automaticky nepřebírejte údaje jiné edice.

#### K24. Nepřipojená ilustrace #undefined (Scintilla)

Najít image odkazující na obvyklý placeholder.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<image(?=[ \t/>])[^>]*[ \t](?:l|xlink):href[ \t]*=[ \t]*(?:"#undefined"|'#undefined')[^>]*>
```

Výchozí testovací text:

```text
<image l:href="#undefined"/>
```

Očekávaná shoda:

```text
<image l:href="#undefined"/>
```

Protipříklad, který se nemá najít:

```text
<image l:href="#cover"/>
```


Omezení a poznámky: FB2 zpravidla používá XLink-href, ne HTML-src. Binary s daným ID ověřte zvlášť. Chybějící obraz a chybný odkaz mají jiné příčiny.

#### K25. Deklarace windows-1251 (Scintilla)

Najít údaj staršího kódování v XML deklaraci.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
<\?xml[ \t]+[^?]*encoding[ \t]*=[ \t]*(?:"windows-1251"|'windows-1251')[^?]*\?>
```

Výchozí testovací text:

```text
<?xml version="1.0" encoding="windows-1251"?>
```

Očekávaná shoda:

```text
<?xml version="1.0" encoding="windows-1251"?>
```

Protipříklad, který se nemá najít:

```text
<?xml version="1.0" encoding="utf-8"?>
```


Omezení a poznámky: Sama o sobě to není chyba. Přepsání windows-1251 na utf-8 nepřekóduje bajty. Použijte uložení či konverzi odpovídající deklaraci.

#### K26. Ampersand bez známé standardní entity (Scintilla)

Najít & před zápisem, který neodpovídá běžným standardním odkazům.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
&(?!(?:amp|lt|gt|apos|quot);|#[0-9]+;|#x[0-9A-Fa-f]+;)
```

Výchozí testovací text:

```text
<p>A & B</p>
```

Očekávaná shoda:

```text
&
```

Protipříklad, který se nemá najít:

```text
<p>A &amp; B</p>
```


Omezení a poznámky: V CDATA a komentáři je & dovolen a DTD může definovat další entity. Jde o diagnostický filtr, ne validátor. & → &amp; bez kontextu způsobí dvojité escapování.

#### K27. Běžné vnitřní odkazy (Scintilla)

Najít místní cíl #id bez záměny za bookmark.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(?:l|xlink):href[ \t]*=[ \t]*(?:"#[^"]+"|'#[^']+')
```

Výchozí testovací text:

```text
<a l:href="#note1">1</a>
```

Očekávaná shoda:

```text
l:href="#note1"
```

Protipříklad, který se nemá najít:

```text
<a l:href="https://example.test">Text</a>
```


Omezení a poznámky: Ukazuje zápis odkazu, nepotvrzuje právě jeden cílový id. Chybějící a duplicitní cíle potřebují analýzu dokumentu.

#### K28. Rozdělit dvě empty-line po jednořádkovém hledání (Scintilla)

Ukázat rozdíl mezi omezením hledání a vložením nového řádku náhradou.

Akce: jedno kontrolované nahrazení.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
(<empty-line[ \t]*/>)[ \t]*(<empty-line[ \t]*/>)
```

Výchozí testovací text:

```text
<empty-line/> <empty-line/>
```

Nahradit za:

```text
\1\r\n\2
```

Výsledek nahrazení:

```text
<empty-line/>
<empty-line/>
```

Protipříklad, který se nemá najít:

```text
<empty-line/>
<empty-line/>
```


Omezení a poznámky: Scintilla rozvine náhradu do CRLF. Pro dokument LF použijte \1\n\2. Nejde o obecný XML formátovač ani zapnutí víceřádkového hledání.

#### K29. Dvojité mezery v jednoduchém XML textu (Scintilla)

Najít jednoduchý úsek mezi tagy s násobnými mezerami.

Akce: pouze vyhledání a kontrola.

„Regulární výraz“ zapnuto; „Pouze celá slova“ vypnuto. „Rozlišovat velikost písmen“ zapnuto.

Najít:

```regex
>[^<]*[ \t]{2,}[^<]*<
```

Výchozí testovací text:

```text
<p>one  two</p>
```

Očekávaná shoda:

```text
>one  two<
```

Protipříklad, který se nemá najít:

```text
<p>one two</p>
```


Omezení a poznámky: Shoda obsahuje úhlové oddělovače a celý jednoduchý fragment. Pro slova je obvykle vhodnější Návrh. Nenahrazujte celý úsek XML jedinou mezerou.

### 12. Proč regex nenahrazuje validaci XML

Výraz může ukázat, že fragment vypadá jako požadovaná posloupnost znaků. Neověří správnost celého dokumentu: vnoření, schéma FB2, deklarace jmenných prostorů, jedinečnost ID a existenci cílových prvků.

Dvě stejná `id` na odlišných fyzických řádcích nelze spolehlivě odhalit jedním srovnáním současného regex. Totéž platí pro chybějící cíl jinde v knize. Použijte kontrolu FBE a strukturální analýzu.

Nerozvíjejte všechny XML entity: `&lt;` a `&amp;` často chrání text před přeměnou na značky. Nemažte vše podobné HTML uvnitř CDATA, komentářů a citací kódu.

Změna značky musí zachovat pár, atributy a obsah. Přepsání samotného otevíracího `<strong>` nechá staré uzavření. Příklad se zpětným odkazem nezaručuje bezpečnost každé následné náhrady.

### 13. Časté chyby

#### 13.1. Místo velkých značek se nacházejí malé

Zapněte Rozlišovat velikost písmen. V XML to není kosmetika; `[A-Z]` bez rozlišování přestává kontrolovat právě velká písmena.

#### 13.2. V náhradě se objeví doslovné $1 (Scintilla)

Ve Scintille použijte pro první skupinu `\1`. `$1` a `${name}` lze použít v PCRE2 v Kódu.

#### 13.3. Nefunguje \p, \K nebo lookbehind (Scintilla)

Vlastnosti Unicode, `\K` a lookbehind jsou dostupné v PCRE2 v Kódu. Při přenosu staré šablony ověřte výraz i náhradu.

#### 13.4. Sousední značky se nenajdou

Zkontrolujte fyzický konec řádku, mezeru před `/>`, jednoduché uvozovky, doplňující atributy a prefix jmenného prostoru. Sousedství v sazbě zdroje není stejné jako sousedství ve stromu XML.

#### 13.5. Poznámka se nenajde při jiném pořadí atributů (Scintilla)

K21 ověřuje pořadí atributů v jednom fyzickém řádku. Pro značku na více řádcích použijte PCRE2 a ověřte hranice shody.

#### 13.6. strong/emphasis je chybně považováno za vadné vnoření

Různé platné styly se smějí vnořovat. Pro opakování stejného názvu je nutný odkaz jako K08, ne dvě nezávislé volby ze stejného seznamu.

#### 13.7. „Bookmark“ nachází všechny poznámky

Vnitřní odkaz s `#` není sám o sobě konverzní bookmark. Oddělte obecnou kontrolu K27 od konkrétního prefixu K19.

#### 13.8. Náhrada poškodí viditelný text

V Kódu mohou mezery a fragmenty patřit textu, atributu, komentáři nebo binárním datům. Vraťte změnu a zúžte rozsah či vzor. Název „bezpečná náhrada“ neruší potřebu XML kontextu.

### 14. Omezení Scintilly

Nepoužívejte UCP, PCRE2 vlastnosti, lookbehind, moderní pojmenované skupiny JavaScriptu/PCRE2, atomické skupiny, přivlastňovací kvantifikátory, branch reset, podprogramy, PCRE2 verby, `\K`, `\G` a formátovací příkazy náhrad Design.

Inline volby PCRE2 nenahrazují nastavení dialogu Kódu. Funkce novějšího JavaScriptu nejsou automaticky součástí C++11 ECMAScript.

MatchOnLines zpracovává jednotlivé řádky bez ohledu na zápis konce řádku ve vzoru. Kompilace jiným lokálním modulem nedokazuje kompatibilitu FBE.

Vlastnosti Unicode, `\K` a lookbehind jsou dostupné v PCRE2 v Kódu. Při přenosu staré šablony ověřte výraz i náhradu.

### 15. Výkon a dlouhé řádky XML

Krátký vzor není nutně rychlý. Neomezená opakování a dlouhé soupeřící alternativy mohou zpomalit obrovské řádky, zvlášť když jediná řádka obsahuje celý dokument nebo velké binary.

Začínejte konkrétním názvem značky či atributu a preferujte omezené třídy. Samostatné postupy se lépe kontrolují a vracejí než hledání všech myslitelných chyb najednou.

Nespojujte celé XML do jednoho řádku kvůli obcházení MatchOnLines. Změníte dokument a nezaručíte přijatelnou rychlost.

### 16. Kontrola po nahrazení

Porovnejte očekávaný a skutečný rozsah. U skupin ověřte uvozovky, prefixy, úhlové závorky a uzavírací značky. Zkontrolujte, že se nedotkly komentáře, CDATA a binary.

Validujte FB2, uložte a po významných změnách znovu otevřete. Ověřte přepínání Kód ↔ Návrh, poznámky, obrázky a viditelný text. Při přejmenování ID kontrolujte objekt i všechny související odkazy.

### 17. Zdroje a rozsah platnosti

[S1] [Oficiální dokumentace Scintilla, Searching: C++11 režim, vyhledávací volby a SCI_REPLACETARGETRE.](https://www.scintilla.org/ScintillaDoc.html#Searching)

[S2] [W3C XML 1.0 a Namespaces in XML: názvy, atributy, entity a jmenné prostory.](https://www.w3.org/TR/xml/) · [Namespaces in XML](https://www.w3.org/TR/xml-names/)
