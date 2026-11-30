# NOS CABO - nomes de canais (DVB-C) para a webif

Gera entradas `CCcam.channelinfo` para o **cabo NOS** (DVB-C), que usa
o mesmo **CAID `1802`** do NOS SAT — os **SIDs** é que distinguem as
duas redes.

A box do utilizador é só de satélite, por isso o `lamedb` dela não tem
os canais de cabo. A fonte dos nomes/SIDs do cabo é um **ProgDVB** num
PC com placa **Hauppauge** ligada ao coaxial da NOS.

## 1. Obter o dump do ProgDVB

No ProgDVB, com o tuner **DVB-C (NOS)** selecionado:

1. Clicar na lista de canais.
2. `Ctrl+A` (selecionar tudo) → `Ctrl+C` (copiar).
3. Colar num ficheiro de texto → `nos_cabo_progdvb_raw.txt`.

Formato copiado:

```
>Nome do Canal
8001DDAC.<transponder-hex>.<SID-hex>
```

O **último campo** (depois do último ponto) é o **SID** em hexadecimal.

## 2. Gerar as entradas

```
python3 gen_nos_cabo.py            # usa nos_cabo_progdvb_raw.txt
```

Produz `nos_cabo.channelinfo` com linhas:

```
1802:000000:1E7F "CNN Portugal HD [NOS CABO]"
```

O gerador:
- usa o **1º SID** a seguir a cada nome;
- remove o prefixo `SID ` / `SID - ` que o ProgDVB põe em alguns nomes;
- corrige mojibake `ă`→`ã` (ção/são/...);
- marca cada canal com a tag `[NOS CABO]`.

## 3. Juntar ao CCcam.channelinfo

As entradas de cabo são **anexadas** ao `CCcam.channelinfo` da VPS
(que já tem MEO SAT `1814` e NOS SAT `1802`). Para evitar confusão na
webif:

- as entradas NOS SAT passam a estar marcadas `[NOS SAT 30W]`;
- as de cabo ficam `[NOS CABO]`.

Quando um **SID coincide** entre NOS SAT 30W e NOS CABO (são redes
diferentes no mesmo CAID 1802), **prevalece a entrada de cabo** — na
prática as colisões caem em rádios/feeds 30W de pouco interesse, e os
nomes de cabo foram validados no ProgDVB.

> Nota: isto é só a camada de **nomes** (cosmético na webif). Não
> altera decifragem nem cache; o MultiCS continua a servir por CAID.
