# gta6-blinker

Blinker nach dem Navi für **GTA 6** auf der gejailbreakten PS5.

Sagt das Navi „links abbiegen" oder „rechts abbiegen", setzt das Spiel selbst den passenden
Blinker des Fahrzeugs, in dem man sitzt. Kein Tastendruck, keine Automatisierung von außen: der
Mod ist ein kleines Stück Code **im Spiel**, das die Navi-Anzeige mitliest und den Blinker über
dieselbe Spielfunktion schaltet, die das Spiel selbst dafür benutzt.

Nach dem Einspielen braucht es kein laufendes Payload mehr. Der Mod hängt im Spiel und arbeitet
allein, bis GTA 6 beendet wird.

| | |
|---|---|
| Spielversion | **01.002.001** — alle Adressen stehen fest, andere Versionen gehen nicht |
| Konsole | PS5 mit Jailbreak und `elfldr` (Port 9021) |
| Stand | 08.12.2026 — **im Fahrbetrieb erprobt**, beide Seiten richtig |

## Bauen

Mit dem [ps5-payload-dev SDK](https://github.com/ps5-payload-dev/sdk):

```bash
bash payload/build_wsl.sh
```

Das Skript baut zuerst mit `tools/asm.sh` den Spiel-Code aus [`payload/asm/blinker.S`](payload/asm/blinker.S)
nach `payload/blinker.h` und danach das Payload.

## Laden

GTA 6 starten, ins Spiel gehen, dann das Payload an den `elfldr` schicken — zum Beispiel über
die PS5Upload-Engine:

```bash
curl -s -X POST "http://<Server-IP>:19113/api/payload/send?host=<PS5-IP>&port=9021" \
  --data-binary "@payload/gta6-blinker.elf" -H "Content-Type: application/octet-stream"
```

**Einmal laden schaltet ein, noch einmal laden schaltet aus.** Die Konsole meldet, was passiert ist
(„Blinker an, ab 110 m" bzw. „Blinker aus"). Läuft GTA 6 noch nicht, wartet das Payload bis zu zehn
Minuten darauf.

| | |
|---|---|
| Schwelle | Steht in `/data/gta6-blinker/meter` eine Zahl, gilt sie als Entfernung in Metern, ab der geblinkt wird. Ohne Datei: 110 m — das Navi kündigt bei 130 bis 145 m an, es wird also fast so früh geblinkt, wie das Spiel die Anweisung zeigt. Eine **0** schaltet immer aus |
| Protokoll | `/data/gta6-blinker/blinker.log` |
| Schonfrist | Ein frisch gestartetes GTA 6 wird erst nach 120 s angefasst — zu frühes Lesen hat das Spiel in Vorversuchen reproduzierbar abstürzen lassen |
| Beenden des Spiels | Der Mod ist danach weg, das Spiel ist nicht verändert. Nichts wird auf der Konsole dauerhaft gespeichert |

## Wie es arbeitet

### Die beiden Felder, auf die es ankommt

GTA 6 hält die laufende Navi-Anweisung an **festen Adressen** — denselben bei jedem Spielstart,
weil das Spiel immer nach `0x400000` lädt:

| Adresse | Inhalt |
|---|---|
| `0xB30AD00` | int32, Kennung der Anweisung |
| `0xB30AD28` | float, Entfernung zur Anweisung in Metern |
| `0xB30AD10` | derselbe Abstand als Text, so wie er über der Karte steht (`"108 m"`) |

Die Kennungen, am Spiel abgelesen:

| Kennung | Anweisung | | Kennung | Anweisung |
|---|---|---|---|---|
| 1 | Rechts abbiegen | | 2 | Links abbiegen |
| 3 | Rechts halten | | 4 | Links halten |
| 7 | (rechts) | | 6, 8 | (links) |
| 9 | (nach rechts umdrehen) | | 10 | Nach links umdrehen |

**Ungerade heißt rechts, gerade heißt links.** Die Paare sind nach Art der Anweisung geordnet
(1/2 abbiegen, 3/4 halten, 9/10 umdrehen), und darum gilt die Regel auch für die Kennungen, deren
Anweisungstext noch nicht zugeordnet ist. **10** wurde am 08.12.2026 im Spiel abgelesen
(„Nach links umdrehen", eine Wende) und hat die Regel bestätigt; **9** ist danach die Wende nach
rechts, noch nicht gesehen.

**Stolperstein:** die Kennung wird *nicht* zurückgesetzt, wenn keine Route läuft — sie bleibt auf
dem letzten Wert stehen. Verlässlich ist nur die Entfernung: die steht dann auf genau `0.00`.
Der Mod entscheidet deshalb an der Entfernung, nicht an der Kennung.

### Der Weg zum Fahrzeug

Abgeschrieben von der Spielfunktion „Fahrzeug der Figur" (`0x719F040`), die ihr übergebenes Handle
gar nicht benutzt, sondern selbst in ein Global greift:

```
[0xE0DBCB0]            Halter der Spielfigur
  +0x9C                Handle der Figur
0x411560(Handle)       Handle -> Objekt (Tabellensuche, 0x4B Byte, ohne Stapel und Nebenwirkung)
  +0x10 Bit 5 und +0x8A8 != 0 ? +0x8A8 : +0x8B8     das Fahrzeug
```

Dieser Weg wurde **lesend nachgerechnet** und gegen den Fahrzeugzeiger geprüft, den dasselbe
Spiel über drei echte Funktionsaufrufe liefert: gleiches Ergebnis. Aus dem Fahrzeugzeiger macht
`0xC962F0(Fahrzeug, &aus16, 2)` das 16-Byte-Handle, das die Blinker-Funktion erwartet.

### Wie der Blinker gesetzt wird

Über die Spielfunktion, die das Spiel selbst dafür benutzt:

```
0x71B07F0   SET_VEHICLE_INDICATOR_LIGHTS(Handle [2 Argumentplätze], Seite, An)
            Seite 1 = links, Seite 0 = rechts;  "aus" braucht beide Seiten
```

Gerufen wird sie wie eine Skript-Funktion: `rdi` zeigt auf drei Felder — Zeiger auf die
Argumentplätze, Zeiger auf das Ergebnis, Anzahl der Plätze (hier 4, das Handle belegt zwei).
Die Funktion überschreibt die Argumentplätze, sie werden darum vor jedem Aufruf neu gefüllt.

**Ein Aufruf genügt — das Spiel blinkt von selbst weiter.** Der Mod ruft deshalb nur, wenn sich
der Soll-Zustand ändert, nicht laufend.

> **Sackgasse, damit sie niemand zweimal läuft:** im Fahrzeugobjekt stehen Seite (`+0xA7E`,
> 10 = links, 11 = rechts) und ein Blinkerbit (`+0xC6`, Bit 2), dazu eine Kopie der Seite über
> `+0xA38` bei `+0x8E`. Die lassen sich schreiben, die Werte bleiben auch stehen — am Bildschirm
> leuchtet aber **keine Lampe**. Diese Felder sind nur Anzeige am Ende der Kette, nicht der Schalter.

### Einhängen

Eingehängt wird im **Skript-Takt**: die Spielfunktion „Figur des Spielers" (`0x707C1D0`) ruft bei
`0x707C1FB` eine Sperrfunktion, und genau dort lassen sich Spielfunktionen gefahrlos rufen — vor
dem Aufruf, also bevor irgendeine Sperre gehalten wird. Dieser 5-Byte-Aufruf zeigt stattdessen auf
einen 10 Byte langen Ketten-Cave: erst der Blinker-Block, dann weiter zum bisherigen Ziel.

| Adresse | Inhalt |
|---|---|
| `0x9369340` | Daten, 16 Byte: Schwelle (float, 0 = aus), Stand (0 aus, 1 links, 2 rechts), Nachlauf in Takten, Zähler |
| `0x9369350` | Ketten-Cave, 10 Byte |
| `0x9369380` | Takt-Zähler, läuft frei mit |
| `0x936A000` | Blinker-Block, 444 Byte |

Alle vier Werte lassen sich im laufenden Spiel verstellen, ohne das Payload neu zu laden —
ein zweites Laden würde den Mod abschalten. Die Schwelle steht bei `0x9369340`, der Nachlauf
bei `0x9369348`.

**Die Einhängestelle läuft rund 500 Mal je Sekunde**, nicht einmal je Bild — am Takt-Zähler
gemessen. Der Block kehrt im Normalfall nach etwa zwanzig Befehlen zurück, das fällt nicht ins
Gewicht; für den Nachlauf heißt es aber, dass 1000 Takte rund zwei Sekunden sind.

Dieselbe Stelle benutzen auch der VI-Patch, der LeonidaLoader und der `ncall` des Handy-Payloads
— der Mod kettet sich hinter ein dort bereits vorhandenes bekanntes Ziel und lässt fremden Code
unberührt. **VI-Patch oder LeonidaLoader und dieser Mod gehören nicht zusammen in eine Sitzung.**

Geschrieben wird erst der Code und zuletzt das Ziel des Aufrufs — und zwar **nur die vier Byte
des rel32 hinter dem `E8`**, nicht alle fünf. Diese vier Byte liegen bei `0x707C1FC`, also an
einer durch 4 teilbaren Adresse (ein `_Static_assert` sichert das zu). Ein Strang sieht damit
immer entweder das alte oder das neue Ziel, nie eine halb geschriebene Anweisung. **Deshalb
braucht es kein `SIGSTOP`:** das Spiel wird gar nicht erst angehalten. Bis zum 09.12.2026 wurden
alle fünf Byte geschrieben und das Spiel dazu angehalten — ein angehaltenes Spiel mit 60 Threads
und offenen GPU-Aufträgen war nach den Abstürzen jenes Tages selbst ein Verdächtiger. Jeder
Schreibzugriff wird zurückgelesen. Vorher prüft das Payload, dass die
Ladeadresse stimmt, an der Aufrufstelle wirklich ein Aufruf steht, das bisherige Ziel ein
bekanntes ist und die Codestellen leer sind oder genau unseren Code enthalten. Passt etwas nicht,
wird **nichts** geschrieben.

### Von Hand blinken bleibt möglich

Der Mod ruft nur bei einem Wechsel: eine Anweisung kommt in Reichweite (einmal an), sie fällt weg
oder wechselt die Seite (einmal aus, einmal an). Dazwischen rührt er den Blinker nicht an, man kann
also jederzeit selbst blinken. Steigt man aus, merkt er sich nur „aus" und schaltet nichts.

### Nachlauf

Die Entfernung fällt schon **an der Kreuzung** auf 0, nicht erst nach dem Abbiegen. Ohne
Nachlauf ginge der Blinker genau dort aus, während man noch einlenkt. Darum bleibt er nach dem
Wegfallen der Anweisung noch rund zwei Sekunden an (1000 Takte, `0x9369348`). Kommt in dieser
Zeit die nächste Anweisung, bleibt er einfach an bzw. wechselt die Seite.

## Stand: er läuft allein

Am 09.12.2026 im Spiel bestätigt: der Blinker setzt, **ohne ein weiteres Payload in der Kette**.
Vorher ging es nur, solange das Handy-Payload mit eingehängt war.

Der Unterschied ist das **atomare Umbiegen**. Vorher wurden fünf Byte der Aufrufstelle ersetzt
und das Spiel dabei mit `SIGSTOP` angehalten; das hat es zweimal zerlegt. Jetzt wird nur das
rel32 geschrieben — vier ausgerichtete Byte, ein einziger Schreibzugriff — und das `E8` bleibt
stehen, sodass jeder Strang entweder das alte oder das neue Ziel sieht und nichts angehalten
werden muss.

## Absicherung gegen gleichzeitiges Betreten

Am 09.12.2026 wurde gemessen, dass die Einhängestelle von **drei Strängen** gerufen wird
(Stapel-Kennungen `7ee9`, `7eea`, `7eeb` mit 89.893, 477.529 und 6 Durchläufen in knapp sieben
Minuten, zusammen rund 1.400 Takte je Sekunde). Laufen zwei Stränge zugleich durch den Block,
sehen beide denselben Wechsel und **beide rufen das Native**.

Deshalb nimmt der Block am Anfang eine Sperre — `lock cmpxchg` auf `0x9369360` — und gibt sie am
einzigen Ausgang wieder ab. Wer sie nicht bekommt, tut diesen Durchlauf nichts; der nächste Takt
kommt in Millisekunden. Das `ncall` des Handy-Payloads macht an derselben Stelle dasselbe.

Zwei Nebenwirkungen, die man kennen muss: der Takt-Zähler wird bei übersprungenen Durchläufen
nicht erhöht, fällt unter Last also etwas zu niedrig aus. Und stürbe ein Strang mitten im Block,
bliebe die Sperre auf 1 stehen und der Mod wäre still, bis er neu eingehängt wird — lautlos, aber
unwahrscheinlich, weil sie nur Mikrosekunden gehalten wird.

## Der Leser: sieht nach, ohne etwas anzufassen

`gta6-blinker-leser.elf` ist ein zweites Payload, das **nichts schreiben kann** — es bindet nur
`payload/gemein.h` ein, und dort gibt es keine Schreibfunktion. Es beantwortet die zwei Fragen,
die nach den Abstürzen vom 09.12.2026 offen sind:

1. **Was steht gerade an der Einhängestelle, und worauf zeigt der Aufruf?** Sperrfunktion,
   unser Cave, `ncall` oder fremder Code — das Payload benennt es.
2. **Ist der Speicher, den der Mod benutzt, wirklich frei?** Alle Adressen des Mods stammen aus
   einer Landkarte, nicht aus einer Prüfung. Ein einzelner Blick genügt dafür nicht: steht dort
   eine 0, kann das Spiel die Stelle trotzdem gelegentlich benutzen. Deshalb liest der Leser
   `0x9369340`–`0x93693FF` und `0x936A000` **zwanzigmal im Abstand einer Sekunde** und
   protokolliert jedes Byte, das sich dabei bewegt.

Das Protokoll liegt in `/data/gta6-blinker/leser.log`, eine Kurzfassung kommt als Meldung auf den
Bildschirm. Lesen läuft über den Kern und hängt sich nicht in den Spieltakt ein, kann das Spiel
also nicht umbringen.

## Messfassung: ruft nichts, zählt nur

Am 09.12.2026 ist GTA 6 ein bis zwei Minuten nach dem Einspielen abgestürzt. Belegt ist die
Ursache nicht — es gab keinen Absturzbericht —, aber beim Nachsehen kam ein echter Fehler
heraus: **der Blinker-Block hat keine Absicherung gegen gleichzeitiges Betreten.** `ncall`,
das an derselben Stelle hängt, hat mit Absicht eine (`lock cmpxchg`). Und die Stelle läuft
rund 500 Mal je Sekunde, also etwa 17 Mal je Bild — das kann ein Strang sein, der oft läuft,
oder mehrere, die sich überschneiden. Laufen zwei zugleich durch den Block, sehen beide
denselben Wechsel und **beide rufen das Native**.

Davon hängt ab, ob eine Absicherung reicht oder ob der Aufruf an dieser Stelle grundsätzlich
zu riskant ist. Deshalb gibt es `payload/asm/messer.S`, 107 Byte, die **keine einzige
Spielfunktion und kein Feld des Spiels** anfassen. Sie zählen nur:

| Adresse | Inhalt |
|---|---|
| `0x9369340` | Sperre (nur zum Zählen), Takte insgesamt, wie oft die Sperre belegt war, wie oft die Tabelle voll war — je 4 Byte |
| `0x9369380` | acht Plätze zu 16 Byte: Kennung des Strangs, Anzahl der Durchläufe |

Die Kennung eines Strangs sind die oberen Bits von `rsp` (ohne die untersten 20, also in
Schritten von 1 MiB) — jeder Strang hat seinen eigenen Stapel. **Beim Ablesen beachten:**
liegt ein Stapel knapp an einer MiB-Grenze, kann ein einziger Strang zwei Plätze belegen,
deren Kennungen sich um genau 1 unterscheiden. Mehrere Plätze sind also erst dann mehrere
Stränge, wenn die Kennungen weit auseinanderliegen.

Anschalten, auf der Konsole:

```sh
mkdir -p /data/gta6-blinker && touch /data/gta6-blinker/messen
```

Danach das Payload laden — es baut dann die Messfassung ein statt des Blinkers und meldet
„Messblock an". Eine Weile fahren, dann **noch einmal laden**: das Payload schreibt die
Zähler ins Protokoll `/data/gta6-blinker/blinker.log`, meldet sie kurz auf dem Bildschirm und
hängt die Messfassung wieder aus. Man braucht dafür also nichts, was im Spielspeicher liest.
Zurück zum Blinker: die Datei `messen` löschen.

Welche Fassung ausgehängt wird, entscheidet **der Speicher**, nicht die Schalterdatei: das
Payload vergleicht, was an der Codestelle steht, und richtet sich danach.

## Lizenz

GPL-3.0-or-later.
