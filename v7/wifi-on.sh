#!/bin/sh
# Accende il Wi-Fi del Glo HD e si collega. Uso: wifi-on.sh FILE_WPA
# Ridotto dagli script di KOReader (AGPL-3.0) al solo modello alyssum / modulo dhd.
# Esce: 0 collegato, 2 modulo o interfaccia, 3 rete non trovata, 4 password errata, 5 niente indirizzo IP, 6 altro
PATH=/sbin:/bin:/usr/sbin:/usr/bin
export PATH
IF=eth0
MODULI=${KDASH_MODULI:-/proc/modules}	# la variabile serve solo alle prove
M=/drivers/mx6sl-ntx/wifi
LOG=/tmp/kdash/wpa.log
CONF="$1"
CERCA=""
if [ "$1" = "--cerca" ]; then	# wifi-on.sh --cerca FILE: scrive in FILE le reti vicine, senza collegarsi
	CERCA="$2"
	CONF=/tmp/kdash/cerca.conf
	echo "ctrl_interface=/var/run/wpa_supplicant" > "$CONF"
fi
[ -s "$CONF" ] || exit 6
t() { s=$1; shift; timeout -t "$s" -s KILL "$@"; }
carica() {
	grep -q "^$1 " $MODULI && return 0
	t 20 insmod "$M/$1.ko"
	usleep 250000
	grep -q "^$1 " $MODULI
}

carica sdio_wifi_pwr || exit 2
usleep 250000
carica dhd || exit 2
sleep 1
i=0
while [ ! -e /sys/class/net/$IF ]; do
	[ $i -ge 20 ] && exit 2
	usleep 250000
	i=$((i + 1))
done
t 10 ifconfig $IF up || exit 2
t 10 wlarm_le -i $IF up

killall -q -TERM wpa_supplicant && usleep 500000
rm -rf /var/run/wpa_supplicant/$IF "$LOG"
( umask 077; true > "$LOG" )
t 15 wpa_supplicant -D wext -i $IF -c "$CONF" -f "$LOG" -B || exit 6

if [ -n "$CERCA" ]; then
	i=0
	while [ $i -lt 4 ]; do
		t 5 wpa_cli -p /var/run/wpa_supplicant -i $IF scan >/dev/null 2>&1
		sleep 3
		t 5 wpa_cli -p /var/run/wpa_supplicant -i $IF scan_results > "$CERCA" 2>/dev/null
		[ "$(grep -c '^..:..:' "$CERCA")" -gt 0 ] && [ $i -gt 0 ] && exit 0
		i=$((i + 1))
	done
	grep -q '^..:..:' "$CERCA" || exit 3
	exit 0
fi

i=0
ok=0
while [ $i -lt 35 ]; do
	if t 5 wpa_cli -p /var/run/wpa_supplicant -i $IF status 2>/dev/null | grep -q '^wpa_state=COMPLETED'; then ok=1; break; fi
	[ "$(grep -c 'pre-shared key may be incorrect' "$LOG")" -ge 2 ] && exit 4
	sleep 1
	i=$((i + 1))
done
if [ $ok = 0 ]; then
	grep -q 'pre-shared key may be incorrect' "$LOG" && exit 4
	grep -q 'Trying to associate' "$LOG" || exit 3
	exit 6
fi

t 5 wpa_cli -p /var/run/wpa_supplicant -i $IF status 2>/dev/null | sed -n 's/^ssid=//p' > /tmp/kdash/rete

# Come nickel: dhcpcd se c'e', altrimenti udhcpc
if [ -x /sbin/dhcpcd ]; then
	t 10 dhcpcd -k $IF >/dev/null 2>&1
	t 40 dhcpcd -t 30 -w $IF >/dev/null 2>&1
else
	t 40 udhcpc -S -i $IF -s /etc/udhcpc.d/default.script -x hostname:kobo -t 8 -T 3 -n -q >/dev/null 2>&1
fi
ifconfig $IF 2>/dev/null | grep 'inet addr:' | grep -qv 'inet addr:169\.254\.' || exit 5
exit 0
