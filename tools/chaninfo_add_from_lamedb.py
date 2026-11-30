#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ============================================================
# chaninfo_add_from_lamedb.py - MultiCS r1000 by @Sharillas
# Acrescenta ao CCcam.channelinfo os nomes de um namespace do
# lamedb (enigma2) que ainda NAO existam para o CAID indicado.
#
# Caso de uso: DigiTV / DIGI HU / M7 em 0.8W usam Nagra 1802,
# o mesmo CAID da NOS. Sem estes nomes a webif mostra
# "1802:000000:054E" em vez de "DIGI Life".
#
# Uso:
#   python3 chaninfo_add_from_lamedb.py <lamedb> <channelinfo_in> <channelinfo_out>
#          [--ns 0e08] [--caid 1802] [--tag "0.8W"]
#
# lamedb: /etc/enigma2/lamedb da box (OpenWebif:
#   http://<box>/file?file=/etc/enigma2/lamedb)
# Namespace = posicao orbital em decimos de grau (hex):
#   0e08 = 359.2E = 0.8W ; 0ce4 = 330.0E = 30W
# SIDs ja presentes no channelinfo para esse CAID sao mantidos
# (em SID partilhado prevalece a entrada existente).
# ============================================================
import re
import sys
import argparse
from collections import defaultdict

ap = argparse.ArgumentParser()
ap.add_argument('lamedb'); ap.add_argument('infile'); ap.add_argument('outfile')
ap.add_argument('--ns', default='0e08')
ap.add_argument('--caid', default='1802')
ap.add_argument('--tag', default='0.8W')
a = ap.parse_args()
CAID = a.caid.upper()


def clean(n):
    n = re.sub(r'[\u0080-\u009f]', '', n)      # chars de enfase do enigma2
    n = n.replace('"', "'").strip()
    n = re.sub(r'\s{2,}', ' ', n)
    return n.rstrip('.').strip()


def placeholder(n):
    return (not n) or re.search(r'SID 0x[0-9a-fA-F]+$', n) is not None


L = open(a.lamedb, encoding='utf-8', errors='replace').read().splitlines()
i = L.index('services') + 1
byns = defaultdict(list)
while i < len(L) and L[i].strip() != 'end':
    m = re.match(r'^([0-9a-fA-F]+):([0-9a-fA-F]+):[0-9a-fA-F]+:[0-9a-fA-F]+:(\d+):', L[i])
    if m and i + 2 < len(L):
        if m.group(2).lower().startswith(a.ns.lower()):
            byns[int(m.group(1), 16)].append((int(m.group(3)), L[i + 1], L[i + 2]))
        i += 3
    else:
        i += 1

cur = open(a.infile, encoding='utf-8').read().rstrip('\n').split('\n')
have = set(l.split(':')[2].split(' ')[0].upper() for l in cur if l.upper().startswith(CAID + ':000000:'))

new = []
skipped = 0
for sid in sorted(byns):
    c = [x for x in byns[sid] if not placeholder(clean(x[1]))]
    if not c:
        continue
    # prefere quem anuncia o CAID, depois TV a radio
    b = sorted(c, key=lambda x: (('C:' + CAID) in x[2].upper(), x[0] != 2), reverse=True)[0]
    h = '%04X' % sid
    if h in have:
        skipped += 1
        continue
    pm = re.search(r'p:([^,]*)', b[2])
    prov = (pm.group(1).strip() if pm else '')
    label = (prov + ' ' + a.tag).strip()
    new.append('%s:000000:%s "%s [%s]"' % (CAID, h, clean(b[1]), label))
    have.add(h)

out = cur + ['', '# --- namespace %s (%s) - caid %s ---' % (a.ns, a.tag, CAID)] + new + ['']
open(a.outfile, 'w', encoding='utf-8', newline='\n').write('\n'.join(out))
print('acrescentados: %d | ja existiam (mantidos): %d | total linhas: %d' % (len(new), skipped, len(out)))
