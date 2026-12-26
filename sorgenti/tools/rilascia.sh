#!/bin/bash
# Prepara una consegna nel repository: tools/rilascia.sh CARTELLA_REPO   (dopo build.sh e le prove; poi commit e push a mano)
set -euo pipefail
cd "$(dirname "$0")/.."; R="$1"; A=build/adds/kdash
N=$(sed -n 's/^#define KDASH_VERS //p' src/versione.h); NOME=$(sed -n 's/^#define KDASH_NOME "\(.*\)"/\1/p' src/versione.h)
[ -n "$N" ] && [ -n "$NOME" ] && ! [ -e "$R/v$N" ] || { echo "versione $N gia' consegnata o numero mancante"; exit 1; }
[ build/bin/kdash -nt src/versione.h ] || { echo "prima ricompila"; exit 1; }
(cd $A && sha256sum -c --status sha256.txt)
mkdir -p "$R/v$N"
{ echo "KDASH $N"; for f in kdash fbink run.sh wifi-on.sh wifi-off.sh; do cp $A/$f "$R/v$N/"; echo "$(sha256sum < $A/$f | cut -c1-64) $(stat -c %s $A/$f) $f"; done; } > "$R/versione.txt"
rm -rf "$R/sorgenti"; mkdir "$R/sorgenti"
cp -r src include device assets third_party tools build.sh "$R/sorgenti/"      # mai tests/ e install/: contengono dati personali
echo "versione $NOME ($N) pronta in $R"
