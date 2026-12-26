#!/bin/sh
# Tiene viva la dashboard. Gira da /tmp/kdash, staccato da rcS.
PATH=/sbin:/bin:/usr/sbin:/usr/bin
TZ="CET-1CEST,M3.5.0,M10.5.0/3"
export PATH TZ
D=/mnt/onboard/.adds/kdash
T=/tmp/kdash
MAX=5		# cadute...
FINESTRA=600	# ...in questi secondi: poi si torna al Kobo normale
cd "$T" || exit 1

nota() { ( echo "$(date '+%Y-%m-%d %H:%M:%S') run: $*" >> "$D/avvio.log" ) 2>/dev/null; }
FILE="kdash fbink run.sh wifi-on.sh wifi-off.sh"
# Versione nuova scaricata da kdash in nuovo/. La vecchia va in prec/; in_prova resta finche' la nuova non vive 60 secondi.
metti() {	# metti CARTELLA: porta i file di quella cartella al loro posto; sha256.txt per ultimo
	for f in $FILE sha256.txt; do
		cp "$1/$f" "$D/$f.tmp" && mv -f "$D/$f.tmp" "$D/$f" || return 1
	done
	sync
	( cd "$D" && sha256sum -c -s sha256.txt ) >/dev/null 2>&1
}
riparti() {	# ricopia in memoria e ricomincia da capo con il run.sh nuovo
	for f in $FILE sha256.txt; do cp "$D/$f" "$T/$f.tmp" && mv -f "$T/$f.tmp" "$T/$f"; done
	chmod 755 "$T/kdash" "$T/fbink"
	exec /bin/sh "$T/run.sh"
}
installa_nuovo() {
	v=$(cat "$D/nuovo/pronto" 2>/dev/null)
	case "$v" in ''|*[!0-9]*) v=0;; esac
	rm -f "$D/nuovo/pronto"
	mkdir -p "$T/n"
	cp "$D/nuovo/kdash" "$T/n/kdash" && chmod 755 "$T/n/kdash"
	if [ "$v" -gt 0 ] && ( cd "$D/nuovo" && sha256sum -c -s sha256.txt ) >/dev/null 2>&1 && timeout -t 20 -s KILL "$T/n/kdash" --selftest </dev/null >/dev/null 2>&1; then
		rm -rf "$T/n" "$D/prec"
		mkdir -p "$D/prec"
		for f in $FILE sha256.txt; do cp "$D/$f" "$D/prec/$f"; done
		sync
		if ( cd "$D/prec" && sha256sum -c -s sha256.txt ) >/dev/null 2>&1; then
			echo "$v" > "$D/in_prova"
			sync
			if metti "$D/nuovo"; then
				nota "installata la versione $v, in prova"
				rm -rf "$D/nuovo"
				riparti
			fi
			torna_prec
		fi
		nota "versione $v: spazio insufficiente, resto a quella di prima"
	else
		nota "versione $v scartata: controllo non superato"
	fi
	echo "$v" > "$D/rifiutata"
	rm -rf "$T/n" "$D/nuovo"
}
torna_prec() {	# la versione in prova non va: rimette quella di prima
	v=$(cat "$D/in_prova" 2>/dev/null)
	nota "versione $v tolta: non funziona, torno a quella di prima"
	echo "$v" > "$D/rifiutata"
	metti "$D/prec" || nota "ripristino non riuscito"
	rm -f "$D/in_prova"
	rm -rf "$D/nuovo"
	sync
	riparti
}
adesso() { cut -d. -f1 /proc/uptime; }	# non l'ora: quella cambia con la sincronizzazione

pidof nickel >/dev/null 2>&1 && exit 0	# mai insieme al Kobo normale

# L'animazione d'avvio disegna sopra e rimette lo schermo di traverso: fermarla e aspettare l'ultimo pickel.
i=0
while [ $i -lt 12 ]; do killall -q on-animator.sh && break; usleep 250000; i=$((i + 1)); done
i=0
while [ $i -lt 12 ] && pidof pickel >/dev/null 2>&1; do usleep 250000; i=$((i + 1)); done
( i=0; while [ $i -lt 20 ]; do killall -q on-animator.sh; usleep 500000; i=$((i + 1)); done ) &

# Stesso risparmio del processore che usa nickel, se il kernel lo offre.
G=/sys/devices/system/cpu/cpu0/cpufreq
if grep -q interactive $G/scaling_available_governors 2>/dev/null; then ( echo interactive > $G/scaling_governor ) 2>/dev/null; fi

arrenditi() {
	nota "$MAX cadute in poco tempo: creo DISATTIVA e riavvio, torna il Kobo normale"
	( echo "La dashboard si e' fermata troppe volte. Cancella questo file per riprovare." > "$D/DISATTIVA" ) 2>/dev/null
	[ -e "$D/DISATTIVA" ] || ( echo 3 > "$D/tentativi" ) 2>/dev/null
	timeout -t 40 -s KILL /bin/sh "$T/wifi-off.sh" >/dev/null 2>&1
	sync
	reboot
	sleep 45
	reboot -f
	exit 1
}

cadute=""
attesa=2
while :; do
	inizio=$(adesso)
	"$T/kdash"
	rc=$?
	fine=$(adesso)
	if [ $rc = 11 ]; then installa_nuovo; continue; fi	# pronta una versione nuova
	if [ $rc = 10 ]; then	# spegnimento chiesto col tasto: kdash ha gia' dato poweroff
		sleep 45
		poweroff -f
		exit 0
	fi
	[ $((fine - inizio)) -gt $FINESTRA ] && attesa=2
	nuove="$fine"
	n=1
	for c in $cadute; do
		if [ $((fine - c)) -lt $FINESTRA ]; then nuove="$nuove $c"; n=$((n + 1)); fi
	done
	cadute="$nuove"
	nota "kdash caduto (codice $rc, dopo $((fine - inizio)) s), numero $n"
	[ $n -ge 2 ] && [ -e "$D/in_prova" ] && [ -s "$D/prec/sha256.txt" ] && torna_prec
	[ $n -ge $MAX ] && arrenditi
	sleep $attesa
	attesa=$((attesa * 2))
	[ $attesa -gt 60 ] && attesa=60
done
