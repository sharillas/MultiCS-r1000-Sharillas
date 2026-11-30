#!/usr/bin/env python3
# Insere/actualiza "SID LIST:" (lista permitida) nos perfis indicados do profiles.cfg.
# Uso: apply_sidlist.py <profiles.cfg> <PERFIL>=<ficheiro_sidlist> [...]
# Idempotente: remove SID LIST / SID DENYLIST anteriores desse perfil antes de inserir.
import re, sys, shutil, time

cfg = sys.argv[1]
want = dict(a.split('=', 1) for a in sys.argv[2:])
raw = open(cfg, encoding='utf-8', errors='surrogateescape', newline='').read()
nl = '\r\n' if '\r\n' in raw else '\n'
lines = raw.split(nl)
shutil.copy2(cfg, cfg + '.bak-sidlist-%d' % int(time.time()))

out = []; sec = None; done = set(); removed = 0
def block(name):
    b = ['# --- SID LIST (lista permitida, gerada) - so estes SIDs sao aceites neste perfil ---']
    b += [l for l in open(want[name], encoding='ascii').read().split('\n') if l.strip()]
    return b
for ln in lines:
    m = re.match(r'^\s*\[([^\]]+)\]', ln)
    if m:
        if sec in want and sec not in done:      # perfil sem linha PROVIDERS: insere no fim
            out += block(sec); done.add(sec)
        sec = m.group(1).strip()
    if sec in want and re.match(r'^\s*(SID\s+(LIST!?|DENYLIST)\s*[:=]|# --- SID LIST \(lista permitida)', ln, re.I):
        removed += 1
        continue
    out.append(ln)
    if sec in want and sec not in done and re.match(r'^\s*PROVIDERS?\s*[:=]', ln, re.I):
        out += block(sec); done.add(sec)
if sec in want and sec not in done:
    out += block(sec); done.add(sec)

missing = [k for k in want if k not in done]
if missing:
    print('ERRO: perfil nao encontrado:', missing); sys.exit(1)
open(cfg, 'w', encoding='utf-8', errors='surrogateescape', newline='').write(nl.join(out))
print('perfis actualizados:', sorted(done), '| linhas antigas removidas:', removed)
