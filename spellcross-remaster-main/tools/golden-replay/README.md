# Spellcross Golden Replay Tool v4.0

Windows, Python 3.10+ (Tkinter), Git, funkční Visual Studio/MSBuild a wxWidgets x64. Spusť `Spustit.bat`.

1. Zadej candidate commit nebo ponech `main`.
2. Tlačítkem **Savy…** vyber jeden nebo více taktických `.scsave` souborů (Ctrl/Shift); **Složka…** vybere všechny `.scsave` přímo ve složce, bez podsložek.
3. Stiskni RUN. Do hry se nekliká. Kandidát se sestaví jednou pro celou dávku. Každý save a režim dostane vlastní scratch; pokud jeden scénář neprojde, pokračuje se dalším.

Baseline je připnutá na `0fdc4311c08695789ecd7ac237dfa92da606b81e`. První běh ji sestaví a uloží ověřovaný ZIP. V4 používá stejnou cache jako v3, takže již připravenou baseline znovu nestaví. Kandidát se sestavuje z přesného commitu v odděleném dočasném checkoutu. Pracovní repozitář se nemění. Obě binárky používají stejné vstupní retail a pomocné soubory (AUX z baseline). Změny samotných AUX dat nejsou tímto srovnáním pokryty.

Nastavení v1–v3 se využívá pro detekci retail DATA/CD, wxWidgets a poslední výběr savu. Pokud data nelze najít, aplikace požádá o jejich složku. Systémové závislosti se automaticky neinstalují. Originální herní data ani savy se nikam neodesílají.

## Volby

- Original, Enhanced nebo oba režimy (výchozí oba u čisté instalace; dřívější režim se zachová). Seed 197.
- Povinná reakční palba je při migraci na v4 vypnutá; zapni ji jen pro cílenou dávku scénářů reakční palby.
- Schválený trace lze přiřadit pro jednotlivý save a režim. Při výběru více savů je tato volba zakázána, aby nebyla tatáž reference omylem použita pro různé scénáře. Bez schválené reference je shoda pouze `EQUIVALENCE_MATCH_NOT_GOLDEN`; `GOLDEN_MATCH` vyžaduje schválený trace. Nástroj nikdy golden automaticky neschvaluje.
- Složku výsledků lze změnit ve Volbách, ale ne na systémový TEMP. Výchozí umístění je mimo repozitář.

## Výsledky a úklid

Tlačítko **Výsledky** otevře poslední adresář výsledků. Výchozí struktura:

```text
%LOCALAPPDATA%\SpellcrossGoldenReplay\
  baseline\Spellcross_Golden_Baseline_0fdc431.zip
  settings-v4.json
  results\YYYYMMDD-HHMMSS-xxxxxxxx\
    summary.txt
    session.json
    session.log
    001-example\original\
      comparison.json
      result.json
      run.log
      differences.diff
      baseline-a\replay.txt
      baseline-b\replay.txt
      candidate-a\replay.txt
      candidate-b\replay.txt
    001-example\enhanced\...
    002-next-save\...
```

Souhrn rozlišuje `GOLDEN_MATCH`, `EQUIVALENCE_MATCH_NOT_GOLDEN`, `FAILED_OR_INCOMPLETE` a `NOT_RUN`. Uchovává se i neúplný trace a log při selhání; porovnávač může skončit před provedením všech čtyř běhů. Diff je doplňková diagnostika, nikoli náhrada přesného porovnání. Manifest obsahuje SHA-256 vstupů a commitů, režim a seed, pokud jsou dostupné. Změna toolchainu nebo poškození baseline zastaví test; reference se nepřepisuje automaticky.

Pracovní checkout, EXE, rozbalená baseline a scratch se ukládají do `%TEMP%\SpellcrossGoldenReplay-*` a po dokončení i po běžné chybě se odstraňují. Výjimka: pokud selže archivace trace, dočasná složka se ponechá pro obnovu; aplikace to výslovně oznámí. Násilné ukončení procesu nebo OS může úklidu zabránit. Do Gitu nepatří uživatelské savy, data, reference ani výsledky; reporty mohou obsahovat lokální cesty.

## Ověření

`python -m unittest -v` — syntetické testy cache, konfigurace, výsledků, dávky, částečného selhání a úklidu. V3 byla uživatelem úspěšně ověřena na Windows v režimu Original (equivalence, nikoli golden); v4 vyžaduje praktické ověření dávky na Windows. Baseline 0fdc431 předchází modulárnímu refaktoringu, není však identická s v0.9.9.3.

## Schválené scénáře

[GR-001 – Enhanced Reaction Fire & Unit Death Transformation](../../tests/fixtures/golden/GR-001/README.md): referenční trace, manifest a návod. Původní save zůstává soukromým lokálním vstupem; ověř jeho hash podle manifestu. První běh proti schválenému trace ještě není doložen.
