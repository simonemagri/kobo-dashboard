# kobo-dashboard

Dashboard e-ink per un vecchio Kobo Glo HD (N437): cose da fare da Todoist, lavori, scuola, calendario, meteo.

Il Kobo legge `versione.txt`: se il numero è più alto del suo, scarica i file dalla cartella `vNUMERO`, ne controlla l'impronta SHA-256 e li installa. Se la versione nuova non funziona, torna da solo a quella di prima.

- `versione.txt` numero dell'ultima versione, impronte e misure dei file
- `vNUMERO/` programma pronto per il Kobo
- `sorgenti/` codice sorgente; si compila con `build.sh`

Qui non ci sono password, token o dati personali: quelli stanno solo sulla scheda del Kobo.

## Licenze delle parti di altri

FBInk (GPL-3.0-or-later), mbedTLS (Apache-2.0 o GPL-2.0-or-later), cJSON (MIT), stb_truetype (pubblico dominio o MIT), font Red Hat (OFL 1.1). Gli script Wi-Fi derivano da KOReader (AGPL-3.0).
