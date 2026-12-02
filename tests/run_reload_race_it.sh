#!/bin/sh
# ============================================================
# Ensaio do crash "Server Conn" ao recarregar a config (v1.80.1)
#
# Cenario: um server cuja ligacao TCP fica pendurada (o listener tem a fila cheia),
# a linha e' mudada no Servers.cfg (identidade nova = server antigo removido no reload)
# e a ligacao antiga so' acaba depois. Na v1.80.0 a thread de ligacao escrevia em memoria
# libertada (cs_connect_srv_th: srv->error = errno) -> SIGSEGV em producao.
#
# Compila com AddressSanitizer e falha se aparecer heap-use-after-free / SEGV.
# Uso:   sh tests/run_reload_race_it.sh [pasta-src]      (por omissao ../src)
# Precisa: gcc com libasan, python3. NAO correr na VPS de producao (usa as portas 5500/5599/5600).
# Usa configs numa pasta temporaria (os INCLUDE sao reescritos), nao toca em /var/etc.
# ============================================================
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${1:-$HERE/../src}
T=$(mktemp -d /tmp/mcs-race.XXXXXX)
trap 'kill $(cat $T/pid 2>/dev/null) 2>/dev/null || true; rm -rf $T' EXIT

OPTS="-DCHECK_NEXTDCW -DSID_FILTER -DNEWCACHE -DCCCAM_CLI -DHTTP_SRV -DTELNET -DMGCAMD_SRV -DCCCAM_SRV \
-DSRV_CSCACHE -DCAMD35_SRV -DCS378X_SRV -DCAMD35_CLI -DCS378X_CLI -DEXPIREDATE -DDCWSWAP -DCACHEEX -DIPLIST \
-DTESTCHANNEL -DTHREAD_DCW -DEPOLL_NEWCAMD -DEPOLL_CCCAM -DEPOLL_MGCAMD -DEPOLL_ECM -DPEERLIST -DECMLIST \
-DSIG_HANDLER -DCLI_CSCACHE"
SRCS="sha1.c des.c md5.c aes.c dcw.c convert.c tools.c debug.c parser.c ipdata.c threads.c sockets.c \
msg-newcamd.c msg-cccam.c config.c ecmdata.c httpserver.c telnet.c main.c"
( cd "$SRC" && gcc -O1 -g -fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer \
  -fpack-struct -I. -std=gnu90 -w $OPTS $SRCS -o "$T/mcs" -pthread )

cp "$HERE"/../Configs/* "$T"/
sed -i "s#/var/etc/#$T/#g" "$T/multics.cfg"

python3 - "$T" <<'EOF'
import os, re, socket, subprocess, sys, time
T = sys.argv[1]
def write_srv(user):
    open(T + '/Servers.cfg', 'w').write('C: 127.0.0.1 19001 %s pw { name="t" }\n' % user)
write_srv('u1')
ls = socket.socket(); ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
ls.bind(('127.0.0.1', 19001)); ls.listen(0)
fill = []
for _ in range(3):                      # enche a fila do listener: o proximo connect() fica pendurado
    s = socket.socket(); s.setblocking(False)
    try: s.connect(('127.0.0.1', 19001))
    except BlockingIOError: pass
    fill.append(s)
log = open(T + '/out.log', 'w')
p = subprocess.Popen([T + '/mcs', '-C', T + '/multics.cfg'], stdout=log, stderr=subprocess.STDOUT,
                     env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0:halt_on_error=0'))
open(T + '/pid', 'w').write(str(p.pid))
time.sleep(7)                           # a thread de ligacao fica no connect()
write_srv('u2')                         # host/porta/user mudou: o server antigo sai no reload
time.sleep(5)
ls.setblocking(False)
for _ in range(20):                     # liberta a ligacao pendente do server antigo
    try: ls.accept()[0].close()
    except BlockingIOError: pass
    time.sleep(0.3)
time.sleep(6)
alive = p.poll() is None
p.terminate(); time.sleep(1); p.kill(); log.close()
t = open(T + '/out.log', errors='replace').read()
bad = re.search(r'ERROR: AddressSanitizer: (heap-use-after-free|SEGV)[^\n]*', t)
print('processo vivo no fim:', alive)
if bad or not alive:
    print('FALHOU:', bad.group(0) if bad else 'o processo morreu'); sys.exit(1)
print('OK: sem use-after-free ao recarregar com uma ligacao pendente')
EOF
