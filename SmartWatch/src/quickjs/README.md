# QuickJS
JavaScript für den Browser der Uhr (`webjs.cpp`). Quelle: [quickjs-ng](https://github.com/quickjs-ng/quickjs) **v0.19.0**, Lizenz MIT (`LICENSE`).

Gegenüber der Quelle geändert, im Code mit `watch` markiert:
- Auf der Uhr mit `-Os` und ohne `assert` übersetzt, damit die Firmware in ihre Partition passt.
- Von jeder Funktion bleiben höchstens 200 Zeichen Quelltext im Speicher (`watch_source_len`). `toString()` ist bei längeren darum gekürzt.
- Beim Übersetzen fragt der Parser zwischen zwei Wörtern, ob er aufhören soll oder der Speicher knapp ist, und darf bis dahin 400 KB über die Grenze (`watch_compile`). Ohne das schreibt die Engine bei vollem Speicher neben ihre Puffer. Zur Sicherheit hat jeder Puffer 16 Bytes Rand (`cutils.h`), und `libregexp.c` prüft vor Wiederholungen, ob der Ausdruck vollständig ist.

`webdom.h` (die Seite, wie Skripte sie sehen) entsteht aus `tools/webdom.js` mit `python3 tools/make_webdom.py`.
