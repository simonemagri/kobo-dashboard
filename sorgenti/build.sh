#!/bin/bash
# Compila tutto e prepara build/adds/kdash/, da copiare cosi' com'e' in .adds/kdash sulla memoria del Kobo.
# Serve: python3 con il pacchetto ziglang (pip install ziglang). Uso: ./build.sh
set -euo pipefail
cd "$(dirname "$0")"
ZIG="${ZIG:-python3 -m ziglang}"
CC="$ZIG cc -target arm-linux-musleabihf -mcpu=cortex_a9"
C="-std=gnu11 -Os -ffunction-sections -fdata-sections -fno-strict-aliasing -D_GNU_SOURCE"
B=build
O=$B/obj
mkdir -p $O/mbedtls $O/fbink $B/bin

lavori=()
cc() { # sorgente oggetto opzioni...
  local s=$1 o=$2; shift 2
  $CC $C "$@" -c "$s" -o "$o" & lavori+=($!)
  if [ ${#lavori[@]} -ge "${J:-$(nproc)}" ]; then aspetta; fi
}
aspetta() { local p; for p in ${lavori[@]+"${lavori[@]}"}; do wait "$p"; done; lavori=(); }

rm -f $O/*.o $O/fbink/*.o
MB="-Ithird_party/mbedtls/include -Ithird_party/mbedtls/library -Ithird_party"
MB="$MB -DMBEDTLS_CONFIG_FILE=\"mbedtls_config.h\""
for f in third_party/mbedtls/library/*.c; do
  o=$O/mbedtls/$(basename "$f" .c).o
  if [ ! -s "$o" ] || [ "$f" -nt "$o" ] || [ third_party/mbedtls_config.h -nt "$o" ]; then cc "$f" "$o" -w $MB; fi
done
for f in third_party/mbedtls/*.c third_party/cJSON/cJSON.c assets/*.c; do [ -f "$f" ] && cc "$f" "$O/x_$(basename "$f" .c).o" -w $MB; done
for f in src/*.c; do [ "$(basename $f)" = wasm_api.c ] && continue; cc "$f" "$O/$(basename "$f" .c).o" -Wall -Wextra -Iinclude -Isrc $MB; done
FB="-w -DNDEBUG -DFBINK_FOR_KOBO -DFBINK_MINIMAL -DFBINK_WITH_IMAGE -DFBINK_WITH_DRAW -DFBINK_VERSION=\"kdash\" -Ithird_party/FBInk"
for f in third_party/FBInk/fbink.c third_party/FBInk/cutef8/utf8.c third_party/FBInk/cutef8/dfa.c third_party/FBInk/qimagescale/qimagescale.c device/schermo.c; do
  cc "$f" "$O/fbink/$(basename "$f" .c).o" $FB
done
aspetta
$CC -static -s -Wl,--gc-sections -o $B/bin/kdash $O/*.o $O/mbedtls/*.o -lm
$CC -static -s -Wl,--gc-sections -o $B/bin/fbink $O/fbink/*.o -lm

A=$B/adds/kdash
rm -rf $B/adds
mkdir -p $A
cp $B/bin/kdash $B/bin/fbink device/boot.sh device/run.sh device/wifi-on.sh device/wifi-off.sh $A/
chmod 755 $A/*
( cd $A && sha256sum kdash fbink run.sh wifi-on.sh wifi-off.sh > sha256.txt )
# impostazioni.txt d'esempio, 4096 byte. Se sul Kobo c'e' gia' quello compilato NON va sovrascritto.
python3 - "$A/impostazioni.txt" <<'P'
import sys
t = """# Impostazioni della dashboard. Una riga per voce: CHIAVE=valore
WIFI_NOME=
WIFI_PASSWORD=
TODOIST_TOKEN=
CITTA=Ferrara
LAT=44.84
LON=11.62
# Calendari iCloud, facoltativi (indirizzo https:// o webcal://)
#CALENDARIO_FOTO=
#CALENDARIO_VIDEO=
#CALENDARIO_APPUNTAMENTI=
#CALENDARIO_LAVORO=
"""
open(sys.argv[1], "wb").write(t.encode().ljust(4096, b"\n"))
P
( cd $A && sha256sum * ) > $B/elenco-sha256.txt
file $B/bin/kdash $B/bin/fbink 2>/dev/null || true
ls -l $A
