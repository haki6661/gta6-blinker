# gta6-blinker

Blinker nach dem Navi für **GTA 6** auf der gejailbreakten PS5.

Sagt das Navi „links abbiegen" oder „rechts abbiegen", setzt das Spiel selbst den passenden
Blinker des Fahrzeugs, in dem man sitzt. Kein Tastendruck, keine Automatisierung von außen: der
Mod ist ein kleines Stück Code **im Spiel**, das jeden Bildaufbau die Navi-Anzeige liest und den
Blinker entsprechend schaltet.

Nach dem Einspielen braucht es kein laufendes Payload mehr. Der Mod hängt im Spiel und arbeitet
allein, bis GTA 6 beendet wird.

| | |
|---|---|
| Spielversion | **01.002.001** — alle Adressen stehen fest, andere Versionen gehen nicht |
| Konsole | PS5 mit Jailbreak und `elfldr` (Port 9021) |
| Stand | 08.12.2026 |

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
(„Blinker an, ab 45 m" bzw. „Blinker aus"). Läuft GTA 6 noch nicht, wartet das Payload bis zu zehn
Minuten darauf.

| | |
|---|---|
| Schwelle | Steht in `/data/gta6-blinker/meter` eine Zahl, gilt sie als Entfernung in Metern, ab der geblinkt wird. Ohne Datei: 45 m. Eine **0** schaltet immer aus |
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

**Ungerade heißt rechts, gerade heißt links.** Die Paare sind nach Art der Anweisung geordnet
(1/2 abbiegen, 3/4 halten), und darum gilt die Regel auch für die Kennungen, deren Anweisungstext
noch nicht zugeordnet ist.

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
Spiel über drei echte Funktionsaufrufe liefert: gleiches Ergebnis. Der Mod ruft darum nur die
eine Tabellensuche und sonst keine Spielfunktion.

Im Fahrzeug stehen Seite (`+0xA7E`, 10 = links, 11 = rechts) und das Blinkerbit (`+0xC6`, Bit 2),
dazu eine zweite Kopie der Seite über den Zeiger in `+0xA38` bei `+0x8E`.

### Einhängen

Der Aufruf von `scePadReadState` in der Controller-Abfrage des Spiels (`0x88123FD`, 5 Byte) zeigt
auf einen 13 Byte langen Ketten-Cave. Der ruft erst das bisherige Ziel und danach den
Blinker-Block. So laufen [gta6-wheel](https://github.com/haki6661/gta6-wheel) und das
Handy-Payload weiter, egal in welcher Reihenfolge eingehängt wird.

| Adresse | Inhalt |
|---|---|
| `0x9369700` | Daten: Schwelle (float, 0 = aus) und Stand |
| `0x9369710` | Blinker-Block, 218 Byte |
| `0x93697F0` | Ketten-Cave, 13 Byte |

Geschrieben wird erst der Code und zuletzt der 5-Byte-Aufruf, dieser mit angehaltenem Spiel
(`SIGSTOP`), und jeder Schreibzugriff wird zurückgelesen. Vorher prüft das Payload, dass die
Ladeadresse stimmt, an der Aufrufstelle wirklich ein Aufruf steht, das bisherige Ziel ein
bekanntes ist und die Codestellen leer sind oder genau unseren Code enthalten. Passt etwas nicht,
wird **nichts** geschrieben.

### Von Hand blinken bleibt möglich

Solange eine Anweisung in Reichweite ist, schreibt der Mod jeden Bildaufbau — das muss er, weil das
Spiel den Wert sonst zurücksetzt. Ist keine Anweisung in Reichweite, schaltet er den Blinker
**genau einmal** aus und lässt ihn danach in Ruhe. Zwischen zwei Anweisungen kann man also normal
selbst blinken.

## Lizenz

GPL-3.0-or-later.
