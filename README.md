# TSUKIHIME - A PIECE OF BLUE GLASS MOON (REMAKE)
Traduzione Italiana di Tsukihime Remake (arcueid.date)

> **Avviso:** Sono stati individuati alcuni errori nella traduzione attuale (tra cui imprecisioni, sfumature/ammorbidimenti e cambi di registro). Si tratta solo di circa lo 0.80% della visual novel, quindi é comunque godibile in italiano dall inizio alla fine. Comunque verrà tutto corretto e aggiornato nei prossimi giorni, salvate il repo per non perdere la versione migliore della patch !

### Questa é una patch italiana MTL (gpt 6.0 luna altissimo ragionamento)  revisionata e controllata da me totalmente a mano. La patch é basata su quella inglese di **Tsukihimates**.

Il lavoro è stato controllato più volte su:
* Concordanze maschili/femminili con articoli e pronomi
* Terminologia del Nasuverse adattata e uniformata
* Senso logico delle frasi e ripristino delle parti ammorbidite o censurate automaticamente
* Corrispondenza 1:1 delle stringhe con il testo originale e controllo dei marker del motore grafico

## Installazione 
1. Installare il gioco da **arcueid.date**, andando sulla sezione download.
2. Scaricare l'installer della patch ( https://github.com/KaRm3/Tsukihime-arcueid-date-ita/releases/tag/Transl1.0 ).
3. Avviate l'installer (.exe).
4. Selezionate la cartella del gioco e cliccate su installa patch ita.

## Installazione manuale (Windows)
1. **Scarica i file del progetto:** scarica la repository come archivio ZIP da GitHub (tramite il pulsante **Code** -> **Download ZIP**) ed estraila sul PC.
2. **Apri la cartella del gioco** (dove si trova `Tsukihime.exe`).
3. **Copia la traduzione:** entra in `resources`, poi `www`, poi `assets` e incolla qui dentro la cartella `it` (quella con `text.json` e `index.json`). Se Windows chiede di unire o sostituire, conferma.
4. **Attiva la lingua nel menu:**
   * Fai una copia di backup di `resources\www\js\languages.js`.
   * Aprilo con **Blocco note**.
   * Cerca `/* languages: */` e incolla il contenuto di `language_entry_it.json` dentro l'elenco delle lingue, separando le voci con una virgola `,` come le altre.
   * Salva (`Ctrl + S`).
5. **Avvia il gioco**, apri **LANGUAGE** e seleziona **ITALIANO**.

> **Se l'italiano non compare:** premi `Win + R`, incolla `%APPDATA%\Tsukihime\update` e dai Invio: se la cartella esiste, potrebbe nascondere i file locali del gioco.

**NON AGGIORNATE IL GIOCO ! POTREBBE ROMPERE LA PATCH**

> **Attenzione spoiler:** Se consulti la **Il Glossario** o la **scheda personaggi**, fermati al glossario e non leggere la scheda personaggi se vuoi evitare anticipazioni sulla trama.

https://github.com/KaRm3/Tsukihime-arcueid-date-ita/blob/main/glossario.txt

## Crediti e Disclaimer

* **Opera originale:** *Tsukihime -A piece of blue glass moon-* è proprietà intellettuale di **TYPE-MOON**.
* **Motore web / Client (`arcueid.date`):** Tutti i crediti relativi al motore web, al client e all'infrastruttura del progetto vanno a **waifwu** (`arcueid.date`).
* **Traduzione inglese di riferimento:** Basata sullo script inglese di **Tsukihimates** presente in `arcueid.date`.
* **Localizzazione italiana e Installer C++:** `[KaRm3]`.

Questo progetto è una fan-patch **amatoriale, non ufficiale e senza scopo di lucro**. Per giocare a *Tsukihime -A piece of blue glass moon-* è necessario possedere regolarmente l'opera originale e disporre dei relativi file di gioco.
