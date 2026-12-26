/* Frasi per la schermata da spento, una al giorno. Scritte apposta per questa dashboard: nessuna citazione. */
#include "frasi.h"
static const char *const F[] = {
"Una cosa alla volta, ma fatta bene.", "Anche oggi hai fatto un passo avanti.", "Il lavoro fatto con calma si vede.", "Meglio iniziare male che non iniziare.",
"Domani ringrazierai quello che hai fatto oggi.", "La luce giusta arriva a chi la aspetta.", "Finisci una cosa prima di aprirne un'altra.", "Le idee buone nascono da quelle brutte provate prima.",
"Riposare fa parte del lavoro.", "Un dettaglio curato vale più di dieci effetti.", "Chi prova sbaglia, chi sbaglia impara.", "Non serve essere pronti, serve cominciare.",
"Se è difficile, stai crescendo.", "Oggi è bastato esserci. Domani si spinge.", "Le foto migliori sono dietro alla curva.", "Venticinque minuti fatti bene cambiano la giornata.",
"Il talento apre la porta, la costanza resta dentro.", "Fai spazio: togliere è già progettare.", "Ogni esperto è stato un principiante testardo.", "Un no detto bene salva una settimana.",
"Il momento perfetto è quello che usi.", "Conta quanto hai fatto, non solo quanto manca.", "Prima capisci, poi abbellisci.", "Le cose semplici sono le più difficili. Continua.",
"Sii curioso: è un superpotere gratuito.", "Spegni tutto, dormi bene, riparti.", "Un'ora di studio oggi vale tre la sera prima.", "Il tuo ritmo va bene, se non ti fermi.",
"Hai già superato giornate peggiori.", "Fidati del lavoro che non si vede.", "La prossima versione sarà migliore. Anche di te.", "Chiedere aiuto è un modo veloce di imparare.",
"Fatto è meglio che perfetto. Poi si migliora.", "Le buone abitudini lavorano mentre dormi.", "Guarda da dove sei partito.", "Se ti emoziona, vale la fatica.",
"Una giornata storta non fa una settimana storta.", "Scatta prima con gli occhi, poi con la macchina.", "Ordina la scrivania, si ordinano le idee.", "Non correre: arriva.",
"Quello che ripeti diventa quello che sei.", "Il coraggio è fare con la paura in tasca.", "Tieni il telefono lontano e il sogno vicino.", "Ogni cliente contento ne porta un altro.",
"Le scorciatoie fanno perdere il panorama.", "Pensa in grande, inizia in piccolo.", "Oggi impara una cosa che ieri non sapevi.", "Un errore corretto vale una lezione intera.",
"Fai la parte noiosa: quella divertente arriva dopo.", "Sei più avanti di quanto pensi.", "La calma è una tecnica, si allena.", "Lascia un po' di energia per te.",
"Le cose belle chiedono tempo.", "Se funziona, festeggia. Anche se è piccolo.", "Meno confronti, più tentativi.", "Prenditi sul serio, ma non troppo.",
"Chi finisce le cose si nota.", "Domani è una pagina bianca. Buonanotte.", "Hai fatto abbastanza per oggi.", "Il prossimo passo basta."
};
const char *kd_frase(int n) { const int q = (int)(sizeof F / sizeof *F); return F[((n % q) + q) % q]; }
