# Italian Translation Pack for Tsukihime (arcueid.date)

Complete Italian (`it`) localization package ready for integration into `arcueid.date`.

## Package Contents
- `assets/it/text.json` ? Full Italian script (`43,960 / 43,960` strings, 1:1 index alignment with `assets/text.json`, UTF-8 without BOM).
- `assets/it/index.json` ? Language asset manifest (`{"files": ["text.json"]}`).
- `language_entry_it.json` ? Language table entry to append to `js/languages.js`.
- `SHA256SUMS.txt` ? SHA-256 checksums for file verification.

## Integration Steps
1. Copy the `assets/it/` folder into the repository's `assets/` directory.
2. Add the JSON object from `language_entry_it.json` into the `/* languages: */ ... /* :languages */` array inside `js/languages.js`.

## Verification Summary (2026-11-28)
- **String count & alignment:** `43,960 / 43,960` (zero shifted blocks, zero emptied strings).
- **Encoding:** Valid JSON, UTF-8 without BOM, LF line endings.
- **Engine markup parity:** 100% match with English source for `@g`, `@b`, `@k`, `@t`, `@t2`, `@x`, `@c0..@c5`, `[ber00]`, `[zap00]`, `?` redaction blocks, balanced `<i>...</i>` tags, `<base|ruby>` tags, and leading `MSAD` continuation spaces.
