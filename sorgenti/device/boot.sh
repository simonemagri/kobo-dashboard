#!/bin/sh
# Chiamato da /etc/init.d/rcS prima di nickel.
#   esce 0 = la dashboard e' partita in sottofondo, rcS si ferma
#   esce 1 = deve partire il Kobo normale
# Per tornare al Kobo normale: creare un file di nome DISATTIVA in questa cartella.
# "tentativi" conta gli avvii non arrivati in fondo; lo azzera kdash dopo 60 s di vita.
PATH=/sbin:/bin:/usr/sbin:/usr/bin
TZ="CET-1CEST,M3.5.0,M10.5.0/3"
export PATH TZ
unset LD_LIBRARY_PATH
D=/mnt/onboard/.adds/kdash
T=/tmp/kdash
MAX=3

nota() { ( echo "$(date '+%Y-%m-%d %H:%M:%S') avvio: $*" >> "$D/avvio.log" ) 2>/dev/null; }
normale() { nota "Kobo normale: $*"; rm -rf "$T"; exit 1; }
scrivi() {	# scrive il contatore e controlla che sia davvero sul disco
	( echo "$1" > "$D/tentativi" ) 2>/dev/null
	sync
	[ "$(cat "$D/tentativi" 2>/dev/null)" = "$1" ]
}

for f in "$D"/DISATTIVA* "$D"/disattiva*; do
	[ -e "$f" ] && normale "trovato il file DISATTIVA"
done
[ -z "$PRODUCT" ] || [ "$PRODUCT" = alyssum ] || normale "modello diverso: $PRODUCT"
# Versione nuova che non e' partita bene due volte, o corrente mancata mentre si installava: torna quella di prima.
buoni() { ( cd "$1" && [ -s sha256.txt ] && sha256sum -c -s sha256.txt ) >/dev/null 2>&1; }
if [ -e "$D/in_prova" ] && buoni "$D/prec"; then
	p=$(cat "$D/tentativi" 2>/dev/null)
	case "$p" in ''|*[!0-9]*) p=0;; esac
	if [ "$p" -ge 2 ] || ! buoni "$D"; then
		nota "versione $(cat "$D/in_prova") tolta: torno a quella di prima"
		cat "$D/in_prova" > "$D/rifiutata"
		for f in kdash fbink run.sh wifi-on.sh wifi-off.sh sha256.txt; do cp "$D/prec/$f" "$D/$f.tmp" && mv -f "$D/$f.tmp" "$D/$f"; done
		rm -f "$D/in_prova"
		echo 0 > "$D/tentativi"
		sync
	fi
fi
for f in kdash fbink run.sh wifi-on.sh wifi-off.sh sha256.txt; do
	[ -s "$D/$f" ] || normale "manca $f"
done
if [ "$(( $(wc -c < "$D/avvio.log" 2>/dev/null || echo 0) + 0 ))" -gt 20000 ]; then rm -f "$D/avvio.log"; fi

n=0
if [ -e "$D/tentativi" ]; then
	n=$(cat "$D/tentativi" 2>/dev/null)
	case "$n" in ''|*[!0-9]*|????*) n=$((MAX - 1));; esac	# file rovinato: resta un solo tentativo
fi
[ "$n" -ge "$MAX" ] && normale "$n avvii falliti di fila (per riprovare cancellare il file tentativi)"
scrivi $((n + 1)) || normale "non riesco a scrivere sul disco"

# Si lavora da /tmp (memoria): cosi' un errore o un riempimento della FAT non tocca un programma in corsa.
annulla() { scrivi "$n"; normale "$*"; }
rm -rf "$T"
mkdir -p "$T" || annulla "niente /tmp"
chmod 700 "$T"
serve=$(( ($(cat "$D/kdash" "$D/fbink" | wc -c) + 1048576 * 5) / 1024 ))	# + 5 MB per immagini e log
libero=$(df -k "$T" | awk 'NR > 1 && NF >= 5 { print $(NF - 2) }')
[ "${libero:-0}" -ge "$serve" ] || annulla "/tmp ha solo ${libero:-0} KB, ne servono $serve"
cp "$D/kdash" "$D/fbink" "$D/run.sh" "$D/wifi-on.sh" "$D/wifi-off.sh" "$D/sha256.txt" "$T/" 2>/dev/null || annulla "copia fallita"
( cd "$T" && sha256sum -c -s sha256.txt ) >/dev/null 2>&1 || annulla "file rovinati (sha256 diverso)"
chmod 755 "$T/kdash" "$T/fbink"
timeout -t 20 -s KILL "$T/kdash" --selftest </dev/null >/dev/null 2>&1
rc=$?
[ $rc = 0 ] || annulla "autotest fallito ($rc)"

# Il Kobo conta le accensioni nel primo settore del disco (byte 489-493) e alla sesta senza nickel propone il
# ripristino di fabbrica. Di norma lo azzera nickel; qui nickel non parte, quindi lo azzeriamo noi. I nostri avvii falliti li conta "tentativi".
P3=${KDASH_P3:-/dev/mmcblk0p3}	# la variabile serve solo alle prove
if [ -e "$P3" ]; then dd if=/dev/zero of="$P3" bs=1 seek=489 count=5 conv=notrunc 2>/dev/null && sync || nota "contatore del Kobo non azzerato"; fi

nota "dashboard, tentativo $((n + 1))"
setsid /bin/sh "$T/run.sh" </dev/null >/dev/null 2>&1 &
exit 0
