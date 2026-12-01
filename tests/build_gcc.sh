#!/bin/sh
# Build de teste com gcc (o build de entrega e' o build.sh com zig/musl). Uso: sh tests/build_gcc.sh [saida]
set -e
cd "$(dirname "$0")/../src"
OUT=${1:-/tmp/multics.test}
OPTS="-DCHECK_NEXTDCW -DSID_FILTER -DNEWCACHE -DCCCAM_CLI -DHTTP_SRV -DTELNET -DMGCAMD_SRV -DCCCAM_SRV -DSRV_CSCACHE -DCAMD35_SRV -DCS378X_SRV -DCAMD35_CLI -DCS378X_CLI -DEXPIREDATE -DDCWSWAP -DCACHEEX -DIPLIST -DTESTCHANNEL -DTHREAD_DCW -DEPOLL_NEWCAMD -DEPOLL_CCCAM -DEPOLL_MGCAMD -DEPOLL_ECM -DPEERLIST -DECMLIST -DSIG_HANDLER -DCLI_CSCACHE -DSRV_CSCACHE"
SRCS="sha1.c des.c md5.c aes.c dcw.c convert.c tools.c debug.c parser.c ipdata.c threads.c sockets.c msg-newcamd.c msg-cccam.c config.c ecmdata.c httpserver.c telnet.c main.c"
gcc -O1 -g -fpack-struct -I. -std=gnu90 -w $OPTS $SRCS -o "$OUT" -pthread
echo "$OUT: $(stat -c%s "$OUT") bytes"
