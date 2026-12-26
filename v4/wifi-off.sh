#!/bin/sh
# Spegne il Wi-Fi e toglie corrente al chip. Ridotto dagli script di KOReader (AGPL-3.0). Esce sempre 0.
PATH=/sbin:/bin:/usr/sbin:/usr/bin
export PATH
IF=eth0
MODULI=${KDASH_MODULI:-/proc/modules}	# la variabile serve solo alle prove
t() { s=$1; shift; timeout -t "$s" -s KILL "$@"; }
exec >/dev/null 2>&1

if [ -x /sbin/dhcpcd ]; then t 8 dhcpcd -k $IF; killall -q -TERM dhcpcd; fi
killall -q -TERM udhcpc default.script
t 5 wpa_cli -p /var/run/wpa_supplicant -i $IF terminate
usleep 250000
killall -q -KILL wpa_supplicant
if grep -q '^dhd ' $MODULI; then
	t 5 wlarm_le -i $IF down
	t 5 ifconfig $IF down
	usleep 250000
	t 10 rmmod dhd
fi
if grep -q '^sdio_wifi_pwr ' $MODULI; then
	usleep 250000
	t 10 rmmod sdio_wifi_pwr
fi
rm -f /tmp/kdash/wpa.log
exit 0
