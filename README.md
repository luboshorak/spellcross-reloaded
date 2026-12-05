<p align="center">
  <img src="./spellcross-remaster-main/data/logo.png" alt="Spellcross Reloaded" width="430">
</p>

**Čeština** | [English](README.en.md)

# Spellcross Reloaded – Spellcross znovu na moderních Windows

**Druhá strana se vrátila. A s ní i Spellcross.**

Fanouškovský open-source remake a obnova legendární tahové strategie **Spellcross: Poslední bitva (1997)** pro moderní Windows. Tanky a dělostřelectvo proti orkům, nemrtvým a magii — opět v původní kampani, s novými možnostmi ovládání a zobrazení.

Spellcross Reloaded přináší původní tahovou strategii jako nativní aplikaci pro Windows. Velte Alianci Země v boji proti Druhé straně (Other Side), spravujte své jednotky na strategické mapě a veďte je do taktických bitev. Projekt využívá původní data kampaně, grafiku a zvuky namísto toho, aby původní hru nahrazoval novou.

**[Vydané verze](https://github.com/luboshorak/spellcross-reloaded/releases)** · **[Nahlásit chybu](https://github.com/luboshorak/spellcross-reloaded/issues)** · **[Editor map](https://github.com/luboshorak/spellcross-reloaded-editor)**

## Co přináší Reloaded

Původní Spellcross, pohodlnější ovládání a možnost upravit si vzhled bojiště podle sebe:

| Funkce | Co přináší při hraní |
| --- | --- |
| **Nativní hra pro Windows** | Původní kampaň v samostatné aplikaci bez DOSBoxu, s českými nebo anglickými herními daty. |
| **Fullscreen a přiblížení mapy** | Přepínání přes Alt+Enter, zoom kolečkem myši v rozsahu 50–300 % a posouvání mapy pravým tlačítkem. |
| **Rychlý výběr jednotek** | Volitelný kompaktní panel s počty jednotek: pěchota, tanky, dělostřelectvo, PVO, radary, letectvo i průzkumná skupina Scout. Zapíná se přes nabídku Jednotky nebo Ctrl+U. |
| **Hromadné rozkazy** | Výběr skupiny tažením myši, společné přesuny a kontextové akce pro rozvinutí, vzlet, přistání, radary či věže. Hromadné léčení a opravy respektují akční body a pravidla jednotlivých jednotek. |
| **Taktické hlášení** | Přepínatelný panel s cíli mise, kolem, ztrátami, připraveností skupiny a údaji o jednotkách i terénu. Zapnutí klávesou I. |
| **Původní i rozšířená obranná palba** | Volba mezi chováním originálu a režimem Enhanced, ve kterém má každý obránce vlastní příležitost reagovat na spatřeného nepřítele při vstupu do dostřelu. Stejná pravidla platí pro obě strany. |
| **Strategie v původní grafice** | Rekonstruované obrazovky strategické mapy, výzkumu, nákupu, správy jednotek a bojové hierarchie; dostupné je i alternativní rozhraní wx. |
| **Původní videa přímo ve hře** | Nativní přehrávání filmových sekvencí z vybraných dat původní hry. Samostatný videobalíček není potřeba. |
| **Ukládání a aktualizace** | Ukládání strategické i taktické hry, pokračování v kampani a nabídka stažení novější vydané verze přímo ze hry. |
| **Samostatný editor map** | Součást distribučních balíčků pro tvorbu a úpravy vlastních taktických map a misí. |

### Původní pixely, nebo výraznější bojiště?

V **Nastavení → Obrazovka** lze zvolit původní grafiku nebo předvolby s dalšími efekty a jednotlivé volby doladit:

- **Světlo a hloubka:** směrové a kontaktní stíny, okolní zastínění a nastavitelná intenzita osvětlení.
- **Terén a voda:** procedurální detaily povrchů a rozšířené vykreslování vody.
- **Atmosféra:** mlha, prach, déšť a sníh jako volitelné vizuální efekty.
- **Zpracování obrazu:** filtry zvětšení, omezení ditheringu, doostření, záře světel, kontrast, vinětace a filmové zrno.
- **Nastavení pro váš monitor:** velikost rozhraní, jas, gama a teplota barev. Ve Windows je akcelerace Direct3D 11 ve výchozím nastavení zapnutá, s náhradní cestou přes CPU. Vypnutí při zapnutých grafických efektech může hru učinit nehratelnou.

Efekty lze vypínat a kombinovat; není nutné vzdát se původního vzhledu. Jejich náročnost závisí na nastavení a počítači.

**Tento přehled popisuje aktuální větev `main`. Nejnovější doplněné funkce se ve staženém balíčku objeví až s příslušným vydáním — ověřte jeho poznámky v [Releases](https://github.com/luboshorak/spellcross-reloaded/releases).**

## Ze hry

Ukázky z aktuálního hraní: lesní bojiště s kombinovanými silami, rychlý výběr jednotek a pouštní mise s taktickým hlášením. Kliknutím otevřete celý obrázek.

[![Spellcross Reloaded – tanky, pěchota a dělostřelectvo na lesním bojišti s taktickým hlášením](docs/screenshots/tactical-forest-report.png)](docs/screenshots/tactical-forest-report.png)

| Výběr a velení jednotkám | Pouštní mise |
| --- | --- |
| [![Spellcross Reloaded – kompaktní panel výběru jednotek a skupina na taktické mapě](docs/screenshots/tactical-unit-selection.png)](docs/screenshots/tactical-unit-selection.png) | [![Spellcross Reloaded – pouštní bitva proti Druhé straně, dočasné jednotky a cíle mise](docs/screenshots/tactical-desert.png)](docs/screenshots/tactical-desert.png) |

## Stažení a spuštění hry

1. Stáhněte si balíček pro Windows **x64** ze sekce [vydaných verzí](https://github.com/luboshorak/spellcross-reloaded/releases). Balíček ZIP je přenosný (nevyžaduje instalaci); některé verze nabízejí také instalační soubor EXE.
2. Rozbalte celý ZIP do složky, do které máte právo zapisovat, nebo použijte instalační program, pokud je k dispozici.
3. Spusťte `Spellcross.exe`. Při prvním spuštění podle pokynů vyberte umístění **dat původní hry Spellcross** (například z CD, připojeného obrazu ISO nebo existující instalace).

**Data původní komerční hry nejsou součástí balíčku.** Podporovány jsou české a anglické edice. Kompatibilita s daty polské a italské verze je zatím experimentální a nelze ji považovat za plně podporovanou.

Chcete-li později vybrat jiný zdroj herních dat, ukončete hru a spusťte:

```text
Spellcross.exe --select-game-data
```

Pokud Windows hlásí chybějící knihovny Microsoft Visual C++, nainstalujte [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vc14/vc_redist.x64.exe).

## Herní principy

Spellcross kombinuje dvě roviny tahové strategie:

- **Strategická kampaň:** dobývejte a braňte území, nakupujte jednotky a doplňujte jejich ztráty, vyvíjejte nové technologie, pořizujte vylepšení a organizujte velitele a bojové formace.
- **Taktické bitvy:** rozmísťujte roty, využívejte terén a dohled ve svůj prospěch a řiďte pohyb, útoky, morálku a bojové zkušenosti jednotek.

Reloaded také přidává moderní škálování zobrazení, podporu režimu celé obrazovky a nápovědu přímo ve hře, přičemž zachovává původní vizuální a zvukovou podobu hry.

Jedná se o **aktivně vyvíjený fanouškovský projekt obnovy hry**, nikoli o dokončený komerční remaster. Některé herní mechaniky a okrajové situace se mohou od hry z roku 1997 lišit a stále se mohou objevit chyby nebo regrese.

## Ovládání a uložené hry

Aktuální přehled klávesových zkratek a ovládání myší najdete ve hře v nabídce **Nápověda → Ovládání**. Klávesová zkratka **Alt+Enter** přepíná režim celé obrazovky. Taktickou mapu lze posouvat tažením pravým tlačítkem myši; výběr skupin jednotek lze zapnout nebo vypnout v nastavení.

Rychlé volby: **Ctrl+U** zobrazí panel výběru jednotek, **I** taktické hlášení a **mezerník** střídá běžný pohled, dosah pohybu a dosah útoku. Skupiny lze aktivovat klávesami **1–8**. Taktickou hru uložíte přes **Ctrl+Shift+S** a načtete přes **Ctrl+Shift+L**.

Pro návrat k uloženému postupu použijte volbu **Pokračovat**. Před opuštěním taktické bitvy nechte probíhající akce a tahy nepřítele dokončit a **před aktualizací na jinou verzi si zazálohujte uložené hry**.

## Editor map

Distribuční balíčky obsahují samostatný editor v umístění:

```text
Editor/spellcross_map_editor.exe
```

Editor umožňuje pracovat s taktickými mapami, jednotkami, terénem, objekty a daty misí. V Reloaded lze pomocí **Ctrl+Alt+O** otevřít vlastní taktickou mapu.

Editor je spravován ve [vlastním repozitáři](https://github.com/luboshorak/spellcross-reloaded-editor).

## Chyby, vývoj a sestavení

Narazili jste na problém? [Založte hlášení](https://github.com/luboshorak/spellcross-reloaded/issues) a uveďte verzi hry, popis situace a postup, jak chybu zopakovat. Při pádu hry mohou pomoci soubory `debug.log` a `crash-last.txt`; viz [návod k hlášení pádů](./docs/runtime-crash-diagnostics.md). Před sdílením diagnostických souborů zkontrolujte, zda neobsahují soukromé údaje.

Pro práci se zdrojovým kódem a technickou dokumentací začněte [příručkou pro vývojáře](./docs/README.md). Požadavky na sestavení pro Windows, tvorbu balíčků a vydávání verzí najdete v [návodu k sestavení](./packaging/README.md). Změny jednotlivých verzí patří do [poznámek k vydání](./packaging/releases/), nikoli na tuto stránku.

## Poděkování a právní informace

Spellcross Reloaded je nezávislý fanouškovský projekt, **nikoli oficiální vydání společnosti Cauldron**.

Projekt navazuje na práci **Stanislava Mašláně**, autora původního open-source [editoru map pro Spellcross](https://github.com/smaslan/spellcross-map-edit), a na práci přispěvatelů k této obnově.

Zakladatel projektu a správce obnovy: **Luboš Horák**. Kód ve vlastnictví projektu, na který se vztahuje pojem Covered Code, je licencován pod [Common Public Attribution License 1.0](./LICENSE), která vyžaduje viditelné uvedení autorství v odvozených aplikacích. Převzatý kód pod licencí MIT a komponenty třetích stran si ponechávají své licence; dříve udělená oprávnění podle licence MIT zůstávají v platnosti. Viz [rozsah licencování](./docs/legal/LICENSING.md), [autoři](./docs/legal/AUTHORS.md) a [licenční informace třetích stran](./docs/legal/THIRD_PARTY_NOTICES.md). **Tyto licence se nevztahují na původní herní data, grafiku, hudbu, zvuky, videa ani ochranné známky hry Spellcross**, které zůstávají majetkem příslušných držitelů práv.
