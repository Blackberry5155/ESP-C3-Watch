#!/usr/bin/env python3
"""Packt tools/webdom.js für die Uhr ein: python3 SmartWatch/tools/make_webdom.py erzeugt SmartWatch/webdom.h."""
import gzip
import re
from pathlib import Path

here = Path(__file__).parent
source = (here / 'webdom.js').read_text(encoding='utf-8')
source = re.sub(r'^//.*\n', '', source, flags=re.M)             # ganze Kommentarzeilen und Einrückungen braucht die Uhr nicht
source = re.sub(r'^ +', '', source, flags=re.M)
packed = gzip.compress(source.encode(), 9, mtime=0)
lines = [''.join(f'{b},' for b in packed[i:i + 40]) for i in range(0, len(packed), 40)]
(here.parent / 'webdom.h').write_text('// Aus tools/webdom.js erzeugt mit tools/make_webdom.py, nicht von Hand ändern\n#pragma once\nstatic const unsigned char WEB_DOM[] = {\n'
                                      + '\n'.join(lines) + '\n};\n', encoding='utf-8')
print(f'{len(source)} Zeichen, gepackt {len(packed)}')
