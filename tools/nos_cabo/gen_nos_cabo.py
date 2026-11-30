#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================
# gen_nos_cabo.py - MultiCS r1000 by @Sharillas
# Gera entradas CCcam.channelinfo para o CABO NOS (DVB-C, caid 1802)
# a partir de um dump do ProgDVB.
#
# Como obter o dump (nos_cabo_progdvb_raw.txt):
#   No ProgDVB, com o tuner DVB-C (NOS) selecionado, clicar na lista
#   de canais -> Ctrl+A (selecionar tudo) -> Ctrl+C (copiar) e colar
#   num ficheiro de texto. O formato copiado e:
#       >Nome do Canal
#       8001DDAC.<transponder-hex>.<SID-hex>
#   O ultimo campo apos o ultimo ponto e o SID (hex).
#
# Uso:
#   python3 gen_nos_cabo.py [raw.txt] [saida.channelinfo]
#   (por omissao: nos_cabo_progdvb_raw.txt -> nos_cabo.channelinfo
#    na pasta do script)
#
# Notas:
#   - CAID do cabo NOS = 1802 (igual ao NOS SAT; os SIDs distinguem).
#   - Prefixo "SID " / "SID - " que o ProgDVB coloca e removido.
#   - Corrige mojibake a-breve (U+0103) -> a-til (ção/são/...).
#   - Em caso de SID partilhado com NOS SAT 30W, convem a entrada de
#     cabo prevalecer (ver tools/nos_cabo/README.md).
# ============================================================
import re
import sys
import os

CAID = "1802"
PROV = "000000"
TAG  = "[NOS CABO]"

HERE = os.path.dirname(os.path.abspath(__file__))
raw_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "nos_cabo_progdvb_raw.txt")
out_path = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "nos_cabo.channelinfo")


def clean(name):
    name = re.sub(r'^SID\s*-?\s*', '', name)      # tira prefixo "SID"/"SID -"
    name = name.replace('ă', 'ã')        # a-breve -> a-til
    name = re.sub(r'\s{2,}', ' ', name).strip()
    return name


def main():
    out = []
    cur = None
    seen = False
    with open(raw_path, encoding='utf-8') as f:
        for ln in f:
            ln = ln.rstrip('\n').rstrip()
            if not ln:
                continue
            if ln.startswith('>'):
                cur = clean(ln[1:])
                seen = False
                continue
            m = re.match(r'^8001DDAC\.[0-9A-Fa-f]+\.([0-9A-Fa-f]+)$', ln)
            if m and cur and not seen:
                sid = m.group(1).upper().zfill(4)   # 1o SID apos cada nome
                seen = True
                out.append((sid, cur))

    by_sid = {}
    for sid, name in out:
        by_sid.setdefault(sid, name)

    with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        for sid in sorted(by_sid):
            f.write(f'{CAID}:{PROV}:{sid} "{by_sid[sid]} {TAG}"\n')

    print(f"entradas lidas: {len(out)}  | SIDs unicos: {len(by_sid)}")
    print(f"escrito: {out_path}")


if __name__ == '__main__':
    main()
