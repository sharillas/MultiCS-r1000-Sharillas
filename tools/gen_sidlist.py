#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================
# gen_sidlist.py - MultiCS r1000 by @Sharillas
# Gera linhas "SID LIST:" (lista PERMITIDA de um perfil) a partir
# do lamedb da box (enigma2) e, opcionalmente, de um dump do ProgDVB.
#
# Porque: o perfil aceita por CAID+provider. Outros operadores usam
# o mesmo CAID (ex. DigiTV/DIGI HU/M7 em 0.8W tambem sao Nagra 1802),
# por isso sem SID LIST o perfil serve canais de satelites que nao
# sao os teus. Com SID LIST so passam os SIDs listados; o resto leva
# "Channel denied" antes de chegar aos servers.
#
# Uso:
#   # MEO (30W):
#   python3 gen_sidlist.py --lamedb lamedb --ns 0ce4 -o meo_sidlist.txt
#   # NOS (30W + cabo DVB-C):
#   python3 gen_sidlist.py --lamedb lamedb --ns 0ce4 \
#           --progdvb nos_cabo/nos_cabo_progdvb_raw.txt -o nos_sidlist.txt
#
# --ns   prefixo(s) do namespace enigma2, separados por virgula
#        (posicao orbital em decimos de grau, hex: 0ce4 = 30W)
# Entram TODOS os servicos do namespace (com ou sem nome).
# Depois aplicar com apply_sidlist.py. Ver tools/SIDLIST.md.
# ============================================================
import re
import argparse

ap = argparse.ArgumentParser()
ap.add_argument('--lamedb')
ap.add_argument('--ns', default='0ce4')
ap.add_argument('--progdvb')
ap.add_argument('-o', '--out', required=True)
ap.add_argument('--per-line', type=int, default=32)
a = ap.parse_args()

sids = set()
if a.lamedb:
    pref = tuple(x.strip().lower() for x in a.ns.split(',') if x.strip())
    L = open(a.lamedb, encoding='utf-8', errors='replace').read().splitlines()
    i = L.index('services') + 1
    while i < len(L) and L[i].strip() != 'end':
        m = re.match(r'^([0-9a-fA-F]+):([0-9a-fA-F]+):[0-9a-fA-F]+:[0-9a-fA-F]+:\d+:', L[i])
        if m and i + 2 < len(L):
            if m.group(2).lower().startswith(pref):
                sids.add(int(m.group(1), 16))
            i += 3
        else:
            i += 1
if a.progdvb:
    for ln in open(a.progdvb, encoding='utf-8', errors='replace'):
        m = re.match(r'^[0-9A-Fa-f]{8}\.[0-9A-Fa-f]+\.([0-9A-Fa-f]+)\s*$', ln.strip())
        if m:
            sids.add(int(m.group(1), 16))

sids.discard(0)          # SID 0 e' o terminador interno da lista
s = sorted(sids)
if len(s) >= 4096:
    raise SystemExit('ERRO: %d SIDs (limite MAX_SIDS = 4096)' % len(s))
with open(a.out, 'w', newline='\n') as f:
    for k in range(0, len(s), a.per_line):
        f.write('SID LIST: ' + ','.join('%04X' % x for x in s[k:k + a.per_line]) + '\n')
print('%d SIDs -> %s' % (len(s), a.out))
