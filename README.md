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
| Stand | 09.12.2026 — **im Fahrbetrieb erprobt**, beide Seiten richtig, läuft allein ohne weiteres Payload |

## Installation

Du brauchst nur die fertige Datei `gta6-blinker.elf` aus den
[Releases](../../releases) — nichts zu bauen, nichts zu installieren.

**Voraussetzungen**

| | |
|---|---|
| Konsole | PS5 mit Jailbreak und laufendem `elfldr` (hört auf Port **9021**). Erprobt auf Firmware 9.60 |
| Spiel | GTA 6 in Version **01.002.001**. Alle Adressen stehen fest — **andere Versionen gehen nicht** und sollten gar nicht erst probiert werden |
| Sonstiges | Ein Rechner oder Handy im selben Netz, von dem aus du eine Datei an die PS5 schicken kannst |

**Schritt für Schritt**

1. **Spielstand speichern.** Der Mod schreibt in ein laufendes Spiel. Beim ersten Versuch
   gehört das dazu.
2. `gta6-blinker.elf` herunterladen.
3. **GTA 6 starten und ins Spiel gehen** — nicht im Menü stehen bleiben. Dann **zwei Minuten
   warten**: ein frisch gestartetes GTA 6 wird absichtlich erst nach 120 Sekunden angefasst,
   weil zu frühes Lesen es in Vorversuchen zuverlässig zum Absturz gebracht hat.
4. **Die Datei an die PS5 schicken**, Port 9021. Der kürzeste Weg, auf jedem Rechner mit
   `netcat`:

   ```bash
   nc <PS5-IP> 9021 < gta6-blinker.elf
   ```

   Genauso gut geht jedes andere Werkzeug, das Payloads an den `elfldr` schickt — ein
   Payload-Sender auf dem Handy, der PS5 Payload Manager, oder die PS5Upload-Engine:

   ```bash
   curl -s -X POST "http://<Server-IP>:19113/api/payload/send?host=<PS5-IP>&port=9021"      --data-binary "@gta6-blinker.elf" -H "Content-Type: application/octet-stream"
   ```

5. **Auf die Meldung achten.** Die Konsole zeigt kurz „Blinker an, ab 110 m". Ab jetzt
   blinkt es.
6. **Fahren.** Ein Navi-Ziel setzen und losfahren. Rund 110 Meter vor dem Abbiegen setzt der
   Blinker auf der Seite, die das Navi ansagt.

**Ausschalten:** dieselbe Datei **noch einmal** schicken. Die Konsole meldet „Blinker aus".
Ein drittes Mal schaltet wieder ein.

**Nach dem Beenden von GTA 6 ist der Mod weg.** Das Spiel selbst wird nicht verändert, auf der
Konsole bleibt nichts dauerhaft liegen, und ein Spielstand kann durch den Mod nicht kaputtgehen.

### Was du vorher wissen solltest

- **Allein laden.** Das ist der wichtigste Punkt, und er ist schlimmer, als es aussieht. Der
  Blinker legt Code und Daten in den freien Rest des Code-Segments — RVA `0x8F69340`,
  `0x8F69350`, `0x8F69360`, `0x8F69380` und `0x8F6A000` bis `0x8F6A1F8`. Dieselben Bytes sind in
  der gemeinsamen Speicherkarte von [VI-Patch](https://github.com/ZiZc3/VI-Patch)
  (`src/caves.map`) **anderen Mods zugeteilt**:

  | Unsere Bytes (RVA) | Dort eingetragen für |
  |---|---|
  | `0x8F69340`–`0x8F69360` | First person (Kamera-Cave) |
  | `0x8F69380` | Own block loader |
  | `0x8F6A000`–`0x8F6A1F8` | No clothing — und zusätzlich beansprucht von rawaim |
  | alles davon | **CheatRunner** (`0x8F69300`–`0x8F6A7B0`) und GTA VI TR |

  Heisst: **nicht zusammen mit VI-Patch**, nicht mit etwas, das auf dessen Karte gebaut ist, und
  nicht mit CheatRunner. Dazu hängen am Skript-Takt `0x707C1FB` auch der LeonidaLoader und das
  `ncall` von gta6-phone. Wer zwei davon gleichzeitig lädt, überschreibt sich gegenseitig.

  Dass es hier trotzdem lief, heisst nur, dass die anderen Mods ihren Platz nicht wirklich
  benutzt haben. Darauf ist kein Verlass. Der saubere Weg für ein Payload ist eigener
  Speicher — siehe [offene Punkte](#was-noch-fehlt).
- **Nur Einzelspieler.** In GTA Online hat so ein Eingriff nichts zu suchen.
- **Keine Garantie.** Code in ein laufendes Spiel zu schreiben kann es zum Absturz bringen. Bei
  diesem Mod hält es, aber die Verantwortung liegt bei dir.

### Einstellungen

| | |
|---|---|
| Schwelle | Steht in `/data/gta6-blinker/meter` eine Zahl, gilt sie als Entfernung in Metern, ab der geblinkt wird. Ohne Datei: 110 m — das Navi kündigt bei 130 bis 145 m an, es wird also fast so früh geblinkt, wie das Spiel die Anweisung zeigt. Eine **0** schaltet immer aus |
| Protokoll | `/data/gta6-blinker/blinker.log` — dort steht, was beim Ein- und Aushängen passiert ist |

### Wenn es nicht blinkt

| Beobachtung | Woran es liegt |
|---|---|
| Keine Meldung auf der Konsole | Der `elfldr` läuft nicht oder hört auf einem anderen Port |
| Meldung „GTA 6 läuft nicht" | Das Spiel war nicht offen. Das Payload wartet bis zu zehn Minuten darauf |
| Meldung kommt, aber es blinkt nie | Fast sicher die falsche Spielversion. Prüfe, dass es **01.002.001** ist |
| Es blinkt einmal und dann nicht mehr | Ein anderer Mod hat sich über dieselbe Stelle gelegt |
| Das Spiel stürzt ab | Ein zweiter Mod an derselben Stelle, oder zu früh geladen (die zwei Minuten abwarten) |

## Selbst bauen

Nur nötig, wenn du etwas ändern willst. Mit dem
[ps5-payload-dev SDK](https://github.com/ps5-payload-dev/sdk):

```bash
bash payload/build_wsl.sh
```

Das Skript baut zuerst mit `tools/asm.sh` den Spiel-Code aus [`payload/asm/blinker.S`](payload/asm/blinker.S)
nach `payload/blinker.h` und danach das Payload. Heraus kommen `payload/gta6-blinker.elf` und
der Leser `payload/gta6-blinker-leser.elf`.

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

Nach dem Wegfallen der Anweisung blinkt es noch **eine Sekunde** weiter — die Entfernung fällt
schon an der Kreuzung auf `0.00`, der Blinker soll aber noch im Abbiegen stehen.

Gezählt wird in **echter Spielzeit**, nicht in Takten: der Mod liest den Millisekunden-Zähler des
Spiels bei `0xEB99610`. Ein Takt-Zähler wäre keine Zeit, weil die Einhängestelle je nach Last
zwischen 640 und 1400 Mal je Sekunde läuft — derselbe Zählerstand wäre also einmal 0,4 und
einmal 1,6 Sekunden. Beim Einhängen liest das Payload den Zähler zweimal im Abstand von 300 ms;
läuft er nicht wie eine Uhr, hängt es sich **gar nicht** ein, denn dann würde der Blinker nach
dem Abbiegen nie wieder ausgehen.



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

## Weiterverwenden — gerne

**Baut das ein, wo ihr wollt.** In euren eigenen Trainer, in ein Mod-Menü, in eine grössere
Mod-Sammlung, umgeschrieben oder in Stücken. Die Adressen, der Weg zum Fahrzeug, die
Argumentfolge des Natives und die Art, den Aufruf atomar umzubiegen, stehen hier ausdrücklich
zum Nachmachen — das Herausfinden war die Arbeit, nicht das Abschreiben.

**Eine Erwähnung wäre nett.** Keine Pflicht, kein Formular, eine Zeile im Readme oder in den
Credits reicht. Ein Hinweis zurück auf dieses Projekt hilft dem Nächsten, der dieselbe Stelle
im Spiel sucht.

Damit das auch rechtlich gilt und nicht nur freundlich gemeint ist, liegt der Teil, den man
tatsächlich einbaut, unter **MIT**:

| Teil | Lizenz | Was das bedeutet |
|---|---|---|
| [`payload/asm/blinker.S`](payload/asm/blinker.S), [`payload/asm/messer.S`](payload/asm/messer.S) | **MIT** | Der eigentliche Mod. Hängt an keinem fremden Header. Nimm ihn in einen geschlossenen Trainer, in ein Mod-Menü, in was du willst |
| Die Erkenntnisse: Adressen, Feldbedeutungen, Argumentfolge, das atomare Umbiegen | **frei** | Fakten lassen sich nicht lizenzieren. Benutze sie, ohne hier irgendetwas beachten zu müssen |
| `payload/main.c`, `payload/leser.c`, `payload/gemein.h` | **GPL-3.0-or-later** | Das Lade-Payload. Es bindet `<ps5/kernel.h>` aus dem ps5-payload-dev-SDK ein, und das steht selbst unter GPL-3 — anders geht es nicht. Wer diesen Teil kopiert, erbt die GPL. Wer nur den Block oder das Wissen nimmt, nicht |

## Was noch fehlt

**Eigener Speicher statt des gemeinsamen Restes.** Der Blinker sitzt im freien Ende des
Code-Segments, und dort ist jeder Byte mehrfach vergeben (siehe oben). VI-Patch macht es für
seine reinen Payload-Mods richtig: ein kurzer Einmal-Code ruft `mmap` **im Spiel** und bekommt
einen eigenen RWX-Block (bei ihm 256 KB ab RVA `0xE800000`), der niemandem gehört. Genau das
bräuchte dieser Mod auch, dann wäre er mit allem verträglich.

## Dank

- [GTA6-Remote-Engine-Start](https://github.com/Diner0l/GTA6-Remote-Engine-Start) von Diner0l:
  dort stand der Millisekunden-Zähler `0xEB99610`, mit dem der Nachlauf jetzt eine echte Sekunde
  ist statt einer geschätzten. Dort stehen auch der Pad-Zustand (`0xE463660`) und der Hinweis,
  dass die Sperre des Spiels **rekursiv** ist — was erklärt, warum an dieser Stelle überhaupt
  Natives gerufen werden können.
- [VI-Patch](https://github.com/ZiZc3/VI-Patch) von ZiZc3 und Mitwirkenden: die gemeinsame
  Speicherkarte `src/caves.map`, aus der hervorgeht, wem die Bytes gehören, in denen dieser Mod
  sitzt.



Zweigeteilt, aus einem technischen Grund:

- **MIT** für `payload/asm/blinker.S` und `payload/asm/messer.S` — siehe [LICENSE.MIT](LICENSE.MIT).
- **GPL-3.0-or-later** für das übrige Payload — siehe [LICENSE](LICENSE). Es bindet
  `<ps5/kernel.h>` aus dem [ps5-payload-dev-SDK](https://github.com/ps5-payload-dev/sdk) ein,
  das unter GPL-3 steht und keine Linking-Ausnahme gibt. Diese Lizenz ist also nicht gewählt,
  sondern geerbt.
