# MultiCS r1000 v1.80.0 - by Sharillas

![C](https://img.shields.io/badge/C-00599C?style=flat&logo=c&logoColor=white) ![Python](https://img.shields.io/badge/Python-3776AB?style=flat&logo=python&logoColor=white) ![Shell](https://img.shields.io/badge/Shell-4EAA25?style=flat&logo=gnubash&logoColor=white) ![PowerShell](https://img.shields.io/badge/PowerShell-5391FE?style=flat&logoColor=white) ![JavaScript](https://img.shields.io/badge/JavaScript-F7DF1E?style=flat&logo=javascript&logoColor=black) ![CSS](https://img.shields.io/badge/CSS-1572B6?style=flat&logo=css3&logoColor=white)

Multics | Cardserver proxy | reconstruído | Melhorias implementadas | Atualizado ao novo Mecanismo Crypto Nagra3 (em constante desenvolvimento): 
GUI web moderna, 
Softcam BISS/CW, 
Proteções contra CWs falsas (SKIPCWC, CWC, NAGRA protection, anti-fake XOR 0xF0, nano e0), 
Health scoring, Fallback cross-protocol, 
Timing budget, BUILD LITE, **DEDUP de ECMs**, 
Login guard anti brute-force, 
NOK cache, 
Validação de uploads sem crash, 
Pacote anti-“cartões marcados”: 
**ECM FILTER rule engine**, 
**DCW FILTER CWPK** com modo AUTO, 
**FAILBAN**, 
**ANTICASCADE**, 
**ECMRATELIMIT**
**SILENT NOK adiado** (2.5s): falhas respondem antes do timeout da box — elimina reconexões e storms de retries (CCcam/Newcamd/Camd35/cs378x/Mgcamd)
**DCW CAK7** ( MEO / NOS).
**DCW PROBE** (sondas de integridade dos readers — um card real não responde a uma ECM lixo nem muda a CW para a mesma ECM), 
**DCW AGREE** por grupo de backend (dois fronts do mesmo gerador deixam de contar como consenso), 
**filtro CAID/SID por cliente** (`onlycaid`/`ignore` — anti troca de CW quando um canal vem em 2 CA systems)
**SERVER FASTEST** (o load-balance prefere genericamente as fontes mais rápidas, por escalão de tempo de resposta).

> **Versão:** v1.80.0 | **Licença:** Sharillas@2026

---

## Dashboard

| Light mode | Dark mode |
|---|---|
| ![Dashboard Light](screenshot/dashboard-light.png) | ![Dashboard Dark](screenshot/dashboard-dark.png) |

## Outras páginas (dark mode)

| | |
|---|---|
| **Servers** | **Channel Health** |
| ![Servers](screenshot/servers.png) | ![Channel Health](screenshot/chanhealth.png) |
| **Clients - CCcam** | **Clients - Newcamd** |
| ![Clients - CCcam](screenshot/cccam.png) | ![Clients - Newcamd](screenshot/newcamd.png) |
| **Clients - MGcamd** | **Clients - cs378x** |
| ![Clients - MGcamd](screenshot/mgcamd.png) | ![Clients - cs378x](screenshot/cs378x.png) |
| **Clients - camd35** | **Cache** |
| ![Clients - camd35](screenshot/camd35.png) | ![Cache](screenshot/cache.png) |
| **CacheEX** | **Profiles** |
| ![CacheEX](screenshot/cacheex.png) | ![Profiles](screenshot/profiles.png) |
| **Profile (detalhe)** | **Monitoring** |
| ![Profile (detalhe)](screenshot/profile.png) | ![Monitoring](screenshot/monitoring.png) |
| **Settings** |  |
| ![Settings](screenshot/settings.png) |  |

> As capturas são de uma instância de demonstração: os readers, os clientes e as contas são fictícios e os endereços IP estão mascarados.

---

## Instalação (em qualquer VPS Linux x86/x64)

Os binários são **estáticos musl** — correm em Debian, Ubuntu, CentOS, Rocky, Alma, Arch, Alpine… sem dependências.

**Sem git** (binário + configs da release):

```bash
# 1. descarrega o binário e o pack de configs da release (v1.80.0)
wget https://github.com/sharillas/MultiCS-r1000-Sharillas/releases/download/v1.80.0/multics.x64
wget https://github.com/sharillas/MultiCS-r1000-Sharillas/releases/download/v1.80.0/multics-r1000-v1.80.0-configs.zip
# 2. instala o binário e as configs (o serviço systemd está descrito nas notas da release)
sudo mkdir -p /opt/multics /var/etc
sudo install -m 755 multics.x64 /opt/multics/multics.x64
unzip multics-r1000-v1.80.0-configs.zip -d /tmp/mcs-configs
sudo cp /tmp/mcs-configs/configs/* /var/etc/
```

**Com git** (usa o instalador):

```bash
git clone https://github.com/sharillas/MultiCS-r1000-Sharillas.git
cd MultiCS-r1000-Sharillas
sudo bash install.sh            # ou: sudo bash install.sh /meu/caminho
```

O instalador:
- copia só os **binários** e as **configs de exemplo** (não precisa do repo completo)
- cria o serviço systemd `multics` (inicio automático, restart em falha)
- abre as portas no ufw (se existir)
- no fim mostra um **guia completo** (onde estão os ficheiros, como funciona, primeiros passos)

Depois abre `http://SEU_IP:5500` → login (default `admin`/`admin`) → **Dashboard**.

---

## Portas (default)

| Serviço | Porta |
|---|---|
| Web UI (HTTP) | 5500 |
| Telnet (gestão) | 5600 |
| CCcam (F-lines) | 16000 |
| **CCcam3 (boxes CCcam 3.0.1)** | 16001 |
| MGcamd | 21000 |
| Newcamd (por perfil) | 15000–15025 (definido no `PORT` de cada perfil) |
| camd35 (UDP) | 7502 |
| cs378x (TCP) | 8600 (exemplo; definido por `CS378X PORT:`) |
| Cache | 5599 |

---

## Ficheiros de configuração (`/var/etc/`)

| Ficheiro | O que faz |
|---|---|
| `multics.cfg` | **Mestre**: portas, credenciais, cache, telnet, HTTP, FAILBAN, ANTICASCADE e INCLUDEs. **Pode conter tudo num só ficheiro** (manter tudo no mestre continua a funcionar). |
| `profiles.cfg` | **Perfis de saída** (portas virtuais): CAID, PROVIDERS, DCW checks, SKIPCWC, CWC, NAGRA, HEALTH, FALLBACK, TIMING, LITE, EMULATOR BISS, ICAM, filtros ECM/DCW… + **users newcamd de cada perfil** (`USER:` dentro da secção; `USER:` antes do 1º perfil = global) |
| `Servers.cfg` | **Readers/servidores** onde a GUI grava (editor linha-a-linha, v1.51+) |
| `Clients.cfg` | **Clientes** (F-lines e `USER:`) onde a GUI grava (v1.51+) |
| `servidores.cfg` | **Readers/servidores** (fonte de cards): linhas `N:` (newcamd), `C:` (cccam), `L:` (radegast), `CACHE:` (peers CSP), `C: ... { cacheex_mode=3 }` |
| `clientes_cccam.cfg` | **F-lines** (clientes CCcam) |
| `clientes_mgcamd.cfg` | Utilizadores MGcamd |
| `clientes_cs378x.cfg` | Utilizadores cs378x (TCP) |
| `clientes_camd35.cfg` | Utilizadores camd35 (UDP) |
| `clientes_cache.cfg` | Utilizadores de cache (CSP) que se ligam a ti |
| `Softcam.cfg` | Chaves CONSTCW (BISS/Tandberg) — gerido pelo Softcam |
| `blocked_ips.cfg` | IPs bloqueados (gerido na GUI) |
| `CCcam.channelinfo` | Nomes de canais para a GUI (gerado pelo Update Channel Info) |
| `CCcam.providers` | Nomes de providers para a GUI |
| `CCcam.lite` | BUILD LITE: canais activos (CAID:PROVID:SID) |
| `ip2country.csv` | Base IP → país (bandeiras na GUI) |

**Nota (v1.70.28)**: o código e a GUI gravam em `Servers.cfg` e `Clients.cfg` (é a convenção usada em produção); os ficheiros `servidores.cfg` / `clientes_*.cfg` são alternativas válidas via `INCLUDE`.

**Estrutura v1.28 (PT)**: os antigos `profiles.cfg`, `Nlines.cfg`, `users.cfg`, `Mgcamd.cfg`, `Camd35.cfg`, `Cache.cfg`, `CacheEX.cfg`, `1-Clients.cfg` foram reorganizados nos ficheiros acima. Os nomes antigos continuam aceites no editor/upload da GUI (compatibilidade).**Todos os ficheiros têm exemplos comentados completos** em `configs_exemplos/` (cada opção explicada em PT). Guia de configuração detalhado: **[docs/CONFIGS.md](docs/CONFIGS.md)**

### Pack pronto a usar — Hispasat 30W (MEO + NOS) + cabo NOS

A pasta **`Configs/`** é um pack limpo, pronto a copiar para `/var/etc/` (é o que vai no pacote de release):

| Ficheiro | O que tens de fazer |
|---|---|
| `multics.cfg` | mudar `HTTP PASS` e `TELNET PASS` |
| `Servers.cfg` | pôr os teus servidores/fontes (exemplos comentados) |
| `Clients.cfg` | pôr os teus clientes (exemplos comentados) |
| `profiles.cfg` | nada — perfis `[MEO]` (1814) e `[NOS]` (1802, satélite + cabo) já com `SID LIST` |
| `CCcam.channelinfo` | nada — nomes `[MEO SAT]`, `[NOS SAT 30W]`, `[NOS CABO]` |

Os perfis só aceitam os canais do Hispasat 30W (e do cabo NOS): pedidos de outros satélites que usem o mesmo CAID (ex. DigiTV/M7 em 0.8°W, também Nagra `1802`) recebem `Channel denied`. Ver [`tools/SIDLIST.md`](tools/SIDLIST.md) para regenerar as listas. `configs_exemplos/` continua a ser a referência comentada de todas as opções (com todas as linhas de clientes/servidores de exemplo comentadas).

Fluxo mínimo para funcionar:

1. Define o teu CAID no perfil (`perfis.cfg`): `[Meu Perfil]` + `PORT: 15000` + `CAID: XXXX`
2. Adiciona readers: `N:` (newcamd) ou `C:` (cccam) — no multics.cfg ou servidores.cfg
3. Adiciona clientes: `F:` (CCcam), `USER:`/N-lines (newcamd) nos perfis
4. Aplica na hora pela GUI (**Configs → Edit** ou **Upload**) — sem restart
5. Vê os clientes na GUI: Newcamd / CCcam / Mgcamd…

---

## Features desta build (v1.80.0)

### Novo na v1.80.0 — SERVER STANDBY
- **Reader sem resposta deixa de ser desligado**: um reader CCcam ou newcamd que fica 9 s sem responder a um ECM ficava desligado e voltava a ligar — cada religação é um login novo no reader. Agora fica ligado, em **standby**, durante `SERVER STANDBY` segundos (30 por omissão); o pedido segue para as outras fontes.
- **Pausa por canal**: o canal que ficou sem resposta fica em pausa nesse reader durante `SERVER STANDBY RETRY` minutos (10 por omissão) e depois volta a ser pedido uma vez; se falhar de novo a pausa dobra, até 60 minutos. Uma CW boa limpa o histórico.
- **Resposta atrasada**: se o reader responder durante o standby, a resposta é lida e deitada fora e o reader acorda logo. **Rede de segurança**: `SERVER STANDBY MAXFAILS` timeouts seguidos sem resposta (5 por omissão) = ligação morta, religar.
- `SERVER STANDBY: 0` repõe o comportamento antigo. A página Servers mostra `Standby Ns` e os canais em pausa. Detalhe e limite conhecido (CCcam) no `CHANGELOG.md`.

### Novo na v1.70.20 – v1.70.28 — integridade de readers e velocidade
- **DCW PROBE** (v1.70.20): sondas de integridade dos readers newcamd e CCcam — um card real não responde com CW a uma ECM lixo e devolve sempre a mesma CW para a mesma ECM. `LOG` só regista; `YES` exclui o reader que responde ao lixo. Coluna *Probe* no Monitoring.
- **DCW AGREE por grupo de backend** (v1.70.23): o consenso passa a contar backends independentes também em `DCW PROBE: LOG` — dois fronts do mesmo gerador deixam de satisfazer o `AGREE` sozinhos.
- **Filtro CAID/SID por cliente** (v1.70.24): `onlycaid=` / `ignore=` (CAID ou CAID:SID) no bloco do cliente — quando um canal vem em 2 CA systems com o mesmo SID (ex. 1802 e 1814), o servidor não responde ao CAID errado a esse cliente, sem CWs trocadas.
- **SERVER FASTEST** (v1.70.25): `SERVER FASTEST: <ms>` — o load-balance prefere genericamente as fontes mais rápidas (por escalão de tempo de resposta), mantendo rotação dentro do mesmo escalão. Default off.
- Correção do crash (v1.70.22): SIGSEGV na sonda DCW PROBE (buffer) + core dumps a funcionar.
- **Auditoria + fixes** (v1.70.26): fix de overflow no webif (dump de ECM grande), `DCW BADCW RECONNECT` passa a respeitar o valor por perfil, e limpeza de opções mortas (`SEND SID/CAID/PROVIDER`, `FSHARE EXPIRED`).
- **CHANHEALTH** (v1.70.27): página `/chanhealth` no webif com a saúde por canal (CWs, NOK%, latência média/máx, estado) — distingue freeze por **latência** (fonte lenta) de freeze por **envenenamento** (porta com CW falsa). Auto-deteção de porta envenenada `DCW CAIDGUARD: OFF|LOG|ENFORCE` (default OFF): deteta um CAID:SID com NOK alto e um CAID irmão saudável no mesmo SID, e em ENFORCE devolve NOK na porta má — genérico, sem hardcode, nunca penaliza um canal que é mesmo só de uma porta.
- **Chanhealth no menu** (v1.70.28): a página `/chanhealth` passa a ter entrada própria no menu do webif e usa o tema do MultiCS.

### Novo na v1.48 – v1.63 — consenso, árbitro e anti-veneno
- **DCW ARBITER** (+ PRE-ASK ~300 ms em paralelo): cada CW é validada contra um reader de confiança; `DCW ARBITER SERVE`, `RATE` e `MAX` (fair-share por cliente)
- **DCW AGREE** (consenso: N fontes com a mesma CW) e **SERVER ASK** (fan-out em paralelo por ECM)
- **DCW HALFROTATE / HALFREPEAT**, **STUCK RECOVERY**, **SILENT NOK** desligável
- **SHEEP DETECTOR**: deteção automática da fonte divergente (candidata a árbitro), coluna *Truth* na página Servers
- **VERDICT** end-to-end: anel de CWs servidas, endpoint `/verdict` e marcação da fonte má
- **BUDGET ENGINE / BUDGET ASK**: tecto de pedidos por segundo por fonte (anti rate-limit upstream)
- **Dashboard**: saúde por perfil, referee (ask/match/disagree), fair-share, proteções
- **Editor linha-a-linha** e popup para `Servers.cfg` / `Clients.cfg`
- v1.63.2: correção crítica do consenso (estava invertido). v1.63.4: filtro de paridade NOS 1802 guardado mas desativado
- Opções e intervalos: **[docs/CONFIGS.md](docs/CONFIGS.md)**, secção 13. Histórico: **[CHANGELOG.md](CHANGELOG.md)**


### Novo na v1.28 — pacote anti-"cartões marcados" (análise do MultiCS r120)
- **DCW FILTER (CWPK)**: blacklist de CWs de cartões marcados com 35 valores conhecidos; modos `AUTO` (recomendado: desligado por defeito, **ativa-se sozinho no 1º hit** e passa a bloquear — sem ninguém ver o log), `LOGONLY` (só log) e `DROP`; regras `EXACT` (até 8 CWs por regra), `MASK` (wildcard) e `ALLEQUAL` (fake CW)
- **ECM FILTER (rule engine)**: validação genérica do ECM por perfil — `PREFIX` (header whitelist), `LEN` (multi-comprimento), `BYTE <pos> INMASK <mask64>` (ex.: validação iCAM `BYTE 21 INMASK 1300010012`); modo `DROP`/`LOGONLY`
- **FAILBAN**: ban automático de IPs com eventos maus por protocolo (CCCAM/NEWCAMD/MGCAMD/CAMD35/CS378X/CACHE) com `BANTIME`
- **ANTICASCADE**: deteção de reshare por zapping excessivo (`MAXZAP`/`WINDOW`/`BANTIME`)
- **ECMRATELIMIT**: proteção do cartão físico (`SIDTIME` entre ECMs do mesmo canal, `MAXECM` por segundo)
- **DCW CAK7 (CAK7 Merlin)**: transformação iCAM da CW (permutação de bits + checksum dos quads — algoritmo extraído por reverse engineering do r120) para Sky DE 098D / MEO / NOS; perfil `[SkyDE-098D]` de exemplo
- Estado de tudo visível na GUI (página do perfil + DBG)

### Novo na v1.24 — SILENT NOK
- **SILENT NOK adiado** (2.5s): falhas respondem antes do timeout da box — elimina reconexões e storms de retries (CCcam/Newcamd/Camd35/cs378x/Mgcamd)

### GUI web
- Páginas: Dashboard, Servers, Cache, CacheEX, Newcamd, Mgcamd, CCcam, Cs358x/Camd35, Profiles, **Packages**, Softcam, Configs
- Temas Dark/Light, login com sessões persistentes, tabelas sortáveis, bandeiras de país (base diária iplocate), menu sticky, responsivo em telemóvel (tabelas com scroll)
- **Packages**: dashboard por satélite (30W/13E/19.2E) — package, CAID:Ident, perfil ligado, Ecm OK, readers que servem
- **Test Channel**: define um canal de teste pela GUI (ativo na sessão ou gravado no multics.cfg) e segue-o no Debug Log
- **Servers**: coluna Cards com ident a 6 dígitos + nomes de ident e pacote (ex: `1814: 005211 MEO ID (ident real transmissao)`), cores de estado na linha, stats de **ECM Dedup**
- **Softcam**: upload SoftCam.Key com feedback, Update SoftCam.Key (download remoto + merge), Reload Keys
- **Configs**: Upload Configs + editor com todos os ficheiros, save por AJAX, caminhos resolvidos da config, botão **Terminar todas as sessões**
- **Debug**: filtros, 500 entradas, botão Download Log (txt)

### Segurança (GUI)
- **Login guard anti brute-force**: 5 falhas → bloqueio 30s por IP (configurável: `HTTP LOGIN MAXFAIL` / `HTTP LOGIN LOCKTIME`), throttle global contra rajadas de IPs, reset no login com sucesso
- Cookie de sessão `HttpOnly; SameSite=Lax`; sessões persistentes em ficheiro; **todas as sessões são invalidadas quando a password muda**
- Log com `vsnprintf` (sem stack overflow com nomes longos), validação de datagramas UDP da cache, fuzz-testing do parser HTTP
- Crash handler gera core dump + serviço `multics-crashreport` regista o backtrace automaticamente

### Proteções e otimizações
- **SKIPCWC** (default ON): ignora CWs exatamente iguais à anterior no mesmo canal (fakes repetidas) — por perfil, com SIDLIST de exclusões
- **CWC — CW Cycle Check** (estilo OSCam): aprende o ciclo CW0/CW1 e descarta CWs fora do ciclo, ECMs antigos (replay) e bad cycles — por perfil
- **NAGRA protection** (18xx/19xx/1a0x): checksum das 4 quads, provider, ciclo com aprendizagem (6 amostras), similaridade, duplicate/conflicting/fake half — por perfil
- **Anti-fake embutido (não configurável)**: CWs com assinatura XOR 0xF0 no último byte e CRC nano e0 (viaccess 0500) são descartadas
- **DCW MINTIME / CYCLE_CHECK**: tempo mínimo entre CWs e alternância obrigatória da metade que muda (NDS)
- **CCcam 3.0.1** (projeto `CCcam-3.0.1-by-Sharillas`): suporte completo nos dois sentidos —
  - **Server**: `CCCAM3 PORT: 16001` — boxes CCcam3 ligam-se com as mesmas F-lines; handshake encriptado **RSA+AES-GCM** (PBKDF2-SHA256, 10000 iterações)
  - **Reader**: linha `C3: host porta user pass` — o MultiCS lê cards de um server CCcam3
  - Crypto implementada em **C puro** (sem OpenSSL): SHA1/SHA256, HMAC, PBKDF2, RC4, AES-256 (ECB+GCM) — binário continua estático musl sem dependências
- **DEDUP de ECMs**: 1 pedido único ao reader por ECM em voo (clientes com o mesmo ECM ficam à espera do mesmo CW) — resolve o flood em canais críticos (ex: TVCine) e protege o card de throttling
- **NOK cache por reader+canal** (~8s): um reader que responde NOK num canal é saltado nos zappings seguintes (só quando há alternativa) — menos tráfego NOK
- **Fallback mais rápido**: intervalo adaptativo — se o reader atual está lento, o próximo é tentado mais cedo
- **Health scoring / Fallback cross-protocol / Timing budget**: ordenação por saúde, ordem de protocolos, budget de cryptoperíodo
- **BUILD LITE**: filtro de canais activos (CCcam.lite) — o perfil ignora ECMs fora da lista
- **ENABLE EMULATOR BISS** por perfil
- **DCW TIMEOUT 2500ms** recomendado nos perfis NAGRA (NOK mais rápido, cryptoperíodo ~10s)

### Robustez e gestão
- **Upload validado**: deteta erros de parse por ficheiro/linha, comenta automaticamente as linhas más, aplica defaults, e em último recurso faz rollback do backup (`.bak-<timestamp>`) — nunca crasha nem fica sem arrancar
- Escrita atómica (tmp+rename) com mensagens de erro claras (permissões, etc.)
- Opções legadas de builds antigas aceites como no-op (compatibilidade)
- Serviço systemd `User=root` + `chmod 666` nas configs + log em ficheiro com rotação (`-f` → `/var/tmp/multics.log`)
- Restart fiável em qualquer setup (systemd/crontab/paths diferentes)
- SIG_HANDLER: registos de crash com RIP/CR2 no log + **core dump** para análise post-mortem
- **ip2country diário**: base do repo iplocate/ip-address-databases via `tools/update_ip2country.py` (cron: `30 5 * * * python3 /opt/multics/update_ip2country.py /var/etc/ip2country.csv`)
- **CI GitHub Actions**: build musl automático em cada push
- **Assinaturas de protocolo** na coluna info server: `Newcamd v6.06`, `Mgcamd v1.46`, `Camd35 v0.3.x`, `Cs738x TCP v0.3.x`, `Cs357x UDP v0.3.x`, `Csp-Cache | Mcs1000`, `Cache EX | Mcs1000` (CCcam mantém versão + build + nodeid da config)
- Ferramentas GUI: **Update Channel Info** (KingOfSat → CCcam.channelinfo + CCcam.lite) e **Update SoftCam.Key** — resolvidas junto do binário

Lista completa de fixes e implementação: **[docs/IMPLEMENTACAO.md](docs/IMPLEMENTACAO.md)**

---

## Desenvolvimento (Windows)

```powershell
# compilar (cross-compile Zig 0.15.2, sem Linux)
powershell -ExecutionPolicy Bypass -File build.ps1

# empacotar (dist/)
powershell -ExecutionPolicy Bypass -File package.ps1

# deploy para a VPS (credenciais em deploy.secrets.ps1 - gitignored)
powershell -ExecutionPolicy Bypass -File deploy.ps1

# regenerar CSS/JS embutido (httpstyle.c) depois de mudar gui_embedded_style.css / gui_embedded_customjs.js
python tools_generate_httpstyle.py
```

Build flags (equivalentes ao Makefile original):
`-DCHECK_NEXTDCW -DSID_FILTER -DNEWCACHE -DCCCAM_CLI -DRADEGAST_CLI -DCAMD35_CLI -DCS378X_CLI -DHTTP_SRV -DTELNET -DMGCAMD_SRV -DCCCAM_SRV -DCAMD35_SRV -DCS378X_SRV -DSRV_CSCACHE -DEXPIREDATE -DDCWSWAP -DCACHEEX -DIPLIST -DTESTCHANNEL -DTHREAD_DCW -DEPOLL_NEWCAMD -DEPOLL_CCCAM -DEPOLL_MGCAMD -DEPOLL_ECM -DPEERLIST -DECMLIST -DEPOLL_FREECCCAM -DSIG_HANDLER -DCLI_CSCACHE -std=gnu90 -O3 -fpack-struct`

---

## Segurança

- **Muda já** o `HTTP USER/PASS` e `TELNET USER/PASS` no `multics.cfg`
- Login guard ativo por defeito (5 falhas/30s por IP) — ajustável em `HTTP LOGIN MAXFAIL` / `HTTP LOGIN LOCKTIME`
- Expõe só as portas que precisas (a web UI 5500 é a mais sensível)
- Credenciais de deploy vivem **fora do repo** (`deploy.secrets.ps1`, gitignored)
- Binários estáticos: sem dependências da libc da VPS

---

## Créditos

Base: (evileyes). Mod, GUI e fixes: **Sharillas@2026** — v1.70.28
