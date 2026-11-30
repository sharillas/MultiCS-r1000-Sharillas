# SID LIST - servir só os canais dos teus satélites

## O problema

Um perfil aceita pedidos por **CAID + provider**, não por canal. Outros
operadores usam o mesmo CAID: a DigiTV, a DIGI HU e a M7 (0.8°W) são Nagra
`1802`, tal como a NOS. Sem `SID LIST`, um cliente com a parabólica em 0.8°W
pede `1802:000000:<sid>` e o perfil `[NOS]` serve-o como se fosse NOS.

## A solução

`SID LIST:` no perfil = **lista permitida**. Só passam os SIDs listados; o
resto recebe `Channel denied` antes de chegar aos servers.

```
[NOS]
CAID: 1802
PROVIDERS: 000000, 004901, 004801
SID LIST: 0002,0003,0004,...
SID LIST: 0097,0098,0099,...      # várias linhas acumulam
```

Notas do parser (`config.c`):

- Cada perfil tem **uma** lista: ou permitida (`SID LIST:`) ou negada
  (`SID LIST!:` / `SID DENYLIST: yes`). Não coexistem.
- Limite: 4096 SIDs por perfil. Linhas até ~10 000 caracteres.
- Com lista permitida, pedidos com **SID 0** são recusados (o
  `ACCEPT NULL SID` deixa de se aplicar a esse perfil).
- SIDs que existam nos dois satélites continuam a passar (só o SID não os
  distingue).

## Gerar e aplicar

```
# 1. lamedb da box:  http://<box>/file?file=/etc/enigma2/lamedb
# 2. listas
python3 tools/gen_sidlist.py --lamedb lamedb --ns 0ce4 -o meo_sidlist.txt
python3 tools/gen_sidlist.py --lamedb lamedb --ns 0ce4 \
        --progdvb tools/nos_cabo/nos_cabo_progdvb_raw.txt -o nos_sidlist.txt
# 3. aplicar na VPS (faz backup do profiles.cfg; idempotente)
python3 tools/apply_sidlist.py /var/etc/profiles.cfg MEO=meo_sidlist.txt NOS=nos_sidlist.txt
```

O perfil **NOS tem de levar também os SIDs do cabo** (`--progdvb`), senão os
clientes de cabo ficam bloqueados.

## Verificar

- `Profiles` → perfil: aparece a tabela `SID:CHID:ECMLEN` com `ECMNB/ECMOK`.
- `Channel Health`: os canais de outros satélites deixam de somar CWs.

## Manutenção

Canal novo na NOS/MEO que não esteja na lista fica **bloqueado**. Depois de
uma re-sintonia da box (ou novo scan do cabo), regenerar e reaplicar.
Para reverter: apagar as linhas `SID LIST` do perfil (ou repor o
`profiles.cfg.bak-sidlist-*`).
