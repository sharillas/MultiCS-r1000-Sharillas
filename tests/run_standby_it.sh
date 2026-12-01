#!/bin/sh
# Ensaio de ponta a ponta do SERVER STANDBY (v1.80.0): cliente CCcam -> MultiCS -> reader CCcam falso.
# Uso: sh tests/run_standby_it.sh BINARIO_MULTICS [pasta de trabalho]
# Precisa de /tmp/cctool (gcc -std=gnu90 -fpack-struct -w -Isrc -DCCCAM_CLI -DCCCAM_SRV -DCACHEEX tests/cctool.c src/msg-cccam.c src/sha1.c -o /tmp/cctool)
BIN=$1; W=${2:-/tmp/sbit}; CC=${CCTOOL:-/tmp/cctool}; FAIL=0
ok() { if eval "$2"; then echo "ok    $1"; else echo "FALHA $1"; FAIL=1; fi; }
conf() { # conf STANDBY RETRY MAXFAILS
  rm -rf "$W"; mkdir -p "$W"
  cat > "$W/multics.cfg" <<CFG
LOGFILE: $W/multics.log
LOGLEVEL: 3
HTTP PORT: 25880
HTTP USER: admin
HTTP PASS: teste-so-local
CCCAM PORT: 26000
CCCAM VERSION: 2.3.0
[TEST]
PORT: 26010
CAID: 0B00
PROVIDERS: 000000
KEY: 01 02 03 04 05 06 07 08 09 10 11 12 13 14
DCW TIMEOUT: 2000
ENABLE CACHE: NO
SERVER STANDBY: $1
SERVER STANDBY RETRY: $2
SERVER STANDBY MAXFAILS: $3
F: tester testpass
C: 127.0.0.1 26100 srvuser srvpass
CFG
}
start() { "$CC" server 26100 srvuser srvpass 0B00 "$W/reader.log" & RP=$!; sleep 0.3; "$BIN" -f -C "$W/multics.cfg" > "$W/multics.out" 2>&1 & MP=$!; sleep 4; }
stop() { kill $MP $RP 2>/dev/null; wait $MP $RP 2>/dev/null; }
res() { grep "RESULT $1 " "$W/client.log" | awk '{print $5}'; }       # resultado do pedido n
sentto() { grep -c "ECM sid=$1" "$W/reader.log"; }                     # vezes que o reader recebeu este canal
logins() { grep -c "LOGIN [0-9]" "$W/reader.log"; }

echo "== 1. reader calado, resposta atrasada (CW e recusa), pausa por canal  [standby 10 s, retry 1 min, maxfails 5]"
conf 10 1 5; start
"$CC" client 127.0.0.1 26000 tester testpass 0B00 "500:0001,200:0002,6000:0001,200:0001,2500:0001,200:0002,200:0003,6000:0001,500:0001,200:0004,6000:0001,500:0001" > "$W/client.log" 2>&1
sleep 1; stop
ok "1  canal normal: CW certa"                                '[ "$(res 1)" = CW-CERTA ]'
ok "2  reader calado: o cliente recebe recusa, nao fica pendurado" '[ "$(res 2)" = NOK ]'
ok "3  timeout detetado: reader NAO e desligado (1 login)"     '[ "$(logins)" = 1 ]'
ok "4  durante o standby o reader nao recebe pedidos"          '[ "$(res 4)" = NOK ]'
ok "5  depois do standby volta a servir na mesma ligacao"      '[ "$(res 5)" = CW-CERTA ]'
ok "6  canal sem resposta fica em pausa nesse reader (nao e pedido de novo)" '[ "$(sentto 0002)" = 1 ] && [ "$(res 6)" = NOK ]'
ok "9  CW atrasada deitada fora; o pedido seguinte recebe a CW CERTA" '[ "$(res 9)" = CW-CERTA ] && grep -q "LATECW" "$W/reader.log"'
ok "12 recusa atrasada: reader acorda e serve a seguir"         '[ "$(res 12)" = CW-CERTA ] && grep -q "LATENOK" "$W/reader.log"'
ok "   nenhuma CW errada entregue ao cliente"                   '! grep -q "CW-ERRADA" "$W/client.log"'
ok "   um unico login no reader em todo o ensaio"               '[ "$(logins)" = 1 ] && ! grep -q DISCONNECT "$W/reader.log"'
ok "   log do MultiCS diz standby"                              'grep -q "standby 10s" "$W/multics.log"'
cp "$W/client.log" "$W.client1.log" 2>/dev/null; cp "$W/reader.log" "$W.reader1.log" 2>/dev/null; cp "$W/multics.log" "$W.multics1.log" 2>/dev/null

echo "== 2. rede de seguranca: 2 timeouts seguidos sem resposta -> religar  [standby 10 s, maxfails 2]"
conf 10 1 2; start
"$CC" client 127.0.0.1 26000 tester testpass 0B00 "500:0005,6000:0001,6500:0006,6000:0001,3000:0001" > "$W/client.log" 2>&1
sleep 1; stop
ok "   2a falha seguida: liga de novo (2 logins)"               '[ "$(logins)" = 2 ]'
ok "   depois de religar volta a servir"                        '[ "$(res 5)" = CW-CERTA ]'

echo "== 3. SERVER STANDBY: 0 = comportamento antigo (desliga no timeout)"
conf 0 1 5; start
"$CC" client 127.0.0.1 26000 tester testpass 0B00 "500:0002,6000:0001,4000:0001" > "$W/client.log" 2>&1
sleep 1; stop
ok "   desliga e volta a ligar (2 logins)"                      '[ "$(logins)" = 2 ]'
ok "   depois de religar volta a servir"                        '[ "$(res 3)" = CW-CERTA ]'
[ $FAIL = 0 ] && echo "standby: tudo ok" || { echo "standby: ha falhas"; exit 1; }
