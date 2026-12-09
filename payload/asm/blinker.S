/* SPDX-License-Identifier: MIT
 * Dieser Block haengt an keinem SDK-Header und steht darum unter MIT:
 * nach Belieben in eigene Trainer und Mod-Menues einbauen. Eine Erwaehnung waere nett.
 */
/* Blinker nach dem Navi fuer GTA 6 01.002.001.
 *
 * Laeuft als eigener Block im Spiel. Eingehaengt wird im Skript-Takt: die Spielfunktion
 * "Figur des Spielers" (0x707C1D0) ruft bei 0x707C1FB die Sperrfunktion, und dieser Aufruf
 * zeigt stattdessen auf einen Ketten-Cave, der erst hierher und dann weiter zum bisherigen
 * Ziel geht. Dieselbe Stelle benutzt ncall, weil Spielfunktionen genau dort gefahrlos
 * gerufen werden koennen. Nach dem Einspielen braucht es kein Payload mehr.
 *
 * Gesetzt wird der Blinker ueber das Spiel-Native, nicht durch Schreiben in Fahrzeugfelder:
 *   0x71B07F0  SET_VEHICLE_INDICATOR_LIGHTS(handle[2 Plaetze], seite, an)
 *              seite 1 = links, seite 0 = rechts;  "aus" braucht beide Seiten
 * Das ist der am 08.12.2026 am Bildschirm belegte Weg. **Ein Aufruf genuegt**, das Spiel
 * blinkt von selbst weiter. Darum ruft dieser Block nur, wenn sich der Soll-Zustand aendert.
 * Das Schreiben in +0xA7E / +0xC6 war der falsche Weg: im Speicher sichtbar, am Bildschirm
 * ohne Wirkung (am 08.12.2026 abends geprueft).
 *
 * Weg zum Fahrzeug, abgeschrieben von "Fahrzeug der Figur" (0x719F040):
 *   [0xE0DBCB0] -> Halter, +0x9C ist das Handle der Spielfigur
 *   0x411560(Handle) -> Spielfigur
 *   Bit 5 in +0x10 und +0x8A8 ungleich 0 -> Fahrzeug in +0x8A8, sonst in +0x8B8
 *   0xC962F0(Fahrzeug, &aus16, 2) -> das 16-Byte-Handle, das das Native braucht
 *
 * Navi-Felder (feste Adressen):
 *   0xB30AD00 int32 Kennung der Anweisung: ungerade = rechts, gerade = links, 0 = keine
 *   0xB30AD28 float Entfernung in Metern, genau 0 solange keine Anweisung laeuft
 *
 * Eigene Daten (DATEN, 16 Byte, direkt vor dem Ketten-Cave):
 *   +0x00 u32 Schwelle als Float-Bits. 0 schaltet den Mod ab, dann wird nichts gerufen.
 *   +0x04 u32 Stand: 0 aus, 1 links, 2 rechts. Nur bei Wechsel wird gerufen.
 *   +0x08 u32 Nachlauf in Takten: so lange bleibt der Blinker nach der Anweisung noch an.
 *             Die Entfernung faellt schon an der Kreuzung auf 0; ohne Nachlauf ginge der
 *             Blinker dort aus, statt waehrend des Abbiegens zu laufen. 0 = kein Nachlauf.
 *   +0x0C u32 Zaehler des Nachlaufs.
 * TAKT: u32, laeuft frei mit, solange der Mod an ist - damit laesst sich von aussen messen,
 *       wie viele Takte eine Sekunde hat (der Haken haengt im Skript-Takt, nicht am Bild).
 *
 * Alle Register werden gesichert, auch rdi: der Ketten-Cave springt danach in die
 * Sperrfunktion weiter, die rdi erwartet.
 *
 * Absicherung gegen gleichzeitiges Betreten (SPERRE, 4 Byte): am 09.12.2026 gemessen, dass
 * die Einhaengestelle von drei Staengen gerufen wird (Stapel 7ee9/7eea/7eeb, 90k/478k/6
 * Durchlaeufe in knapp sieben Minuten). Laufen zwei zugleich durch den Block, sehen beide
 * denselben Wechsel und beide rufen das Native. Wer die Sperre nicht bekommt, tut diesmal
 * nichts - der naechste Takt kommt in Millisekunden. Das ncall von gta6-phone macht an
 * derselben Stelle dasselbe.
 *
 * Bauen: tools/asm.sh blinker 0x936A000 DATEN=0x9369340 TAKT=0x9369380 SPERRE=0x9369360
 */
.intel_syntax noprefix
.set NAVI_ID,    0x0B30AD00
.set NAVI_DIST,  0x0B30AD28
.set SPIELER,    0x0E0DBCB0
.set AUFLOESER,  0x00411560     /* Handle -> Objekt; Tabellensuche, ohne Stapel */
.set ZUHANDLE,   0x00C962F0     /* Objekt -> 16-Byte-Handle: (rdi=obj, rsi=&aus16, edx=2) */
.set SPIELZEIT,  0x0EB99610     /* Millisekunden-Zaehler des Spiels (u32, laeuft ueber) */
.set NATIVE,     0x071B07F0     /* SET_VEHICLE_INDICATOR_LIGHTS */
.set SCHWELLE,   DATEN
.set STAND,      DATEN+4
.set NACHLAUF,   DATEN+8
.set ABLAUF,     DATEN+12     /* Spielzeit, zu der der Nachlauf endet; 0 = kein Nachlauf */
.set P_HANDLE,   0x9C
.set P_FLAG,     0x10
.set P_BIT,      0x20
.set P_VEH_A,    0x8A8
.set P_VEH_B,    0x8B8
/* Platz auf dem Stapel. Nichts darf in Registern ueber einen Aufruf hinweg leben. */
.set L_HANDLE,   0x00           /* 16 Byte Fahrzeug-Handle                      */
.set L_ARGS,     0x10           /* vier Argumentplaetze zu 8 Byte               */
.set L_ERG,      0x30           /* 16 Byte Ergebnis                             */
.set L_KTX,      0x40           /* Zeiger Argumente, Zeiger Ergebnis, Anzahl    */
.set L_SOLL,     0x58           /* u32 Soll-Zustand                             */
.set L_REST,     0x5C           /* u32 noch offene Aufrufe                      */
.globl _start
_start:
    push rax
    push rcx
    push rdx
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    sub  rsp, 0x68              /* 9*8 + 0x68 = 176, der Stapel bleibt ausgerichtet */

    /* Sperre nehmen. Bekommt sie ein anderer Strang gerade nicht her, macht dieser Durchlauf
     * gar nichts - auch der Takt wird dann nicht gezaehlt. */
    xor  eax, eax
    mov  ecx, 1
    lock cmpxchg dword ptr ds:[SPERRE], ecx
    jne  raus                   /* schon einer drin */

    mov  r10d, ds:[SCHWELLE]
    test r10d, r10d
    je   fertig                 /* Mod aus */
    inc  dword ptr ds:[TAKT]

    /* Soll-Zustand: 0 aus, 1 links, 2 rechts.
     * Beide Navi-Werte sind nichtnegative Floats; fuer die vergleicht der ganzzahlige
     * Vergleich wie der Float-Vergleich, darum ohne SSE. */
    mov  edx, ds:[NAVI_DIST]
    test edx, edx
    je   aus                    /* 0 m: keine Anweisung */
    cmp  edx, r10d
    ja   aus                    /* weiter weg als die Schwelle */
    mov  edx, ds:[NAVI_ID]
    test edx, edx
    jle  aus                    /* keine gueltige Kennung */
    and  edx, 1
    add  edx, 1                 /* gerade -> 1 links, ungerade -> 2 rechts */
    jmp  vergleich
aus:
    xor  edx, edx
vergleich:
    test edx, edx
    je   kein_soll
    mov  dword ptr ds:[ABLAUF], 0    /* Blinker soll an: eine laufende Frist verfaellt */
    cmp  edx, ds:[STAND]
    je   fertig                 /* nichts geaendert: kein Aufruf, das Spiel blinkt selbst weiter */
    jmp  handeln
kein_soll:
    cmp  dword ptr ds:[STAND], 0
    je   fertig                 /* schon aus */
    /* Nachlauf nach echter Spielzeit, nicht nach Takten: die Aufrufstelle laeuft je nach Last
     * zwischen 640 und 1400 Mal je Sekunde, ein Takt-Zaehler waere also keine Sekunde. */
    mov  eax, ds:[ABLAUF]
    test eax, eax
    jnz  frist_pruefen
    mov  eax, ds:[SPIELZEIT]
    add  eax, ds:[NACHLAUF]
    jnz  frist_setzen
    inc  eax                    /* 0 heisst "keine Frist", darum ausweichen */
frist_setzen:
    mov  ds:[ABLAUF], eax
    jmp  fertig                 /* Nachlauf beginnt, Blinker bleibt an */
frist_pruefen:
    mov  ecx, ds:[SPIELZEIT]
    sub  ecx, eax
    js   fertig                 /* Frist nicht erreicht; ueberlaufsicher durch den Vorzeichentest */
    mov  dword ptr ds:[ABLAUF], 0
handeln:
    mov  [rsp+L_SOLL], edx

    /* Fahrzeug suchen */
    mov  r11, ds:[SPIELER]
    test r11, r11
    je   fertig
    mov  edi, [r11+P_HANDLE]
    call AUFLOESER
    test rax, rax
    je   fertig
    mov  r11, [rax+P_VEH_A]
    test byte ptr [rax+P_FLAG], P_BIT
    je   zweites
    test r11, r11
    jne  gefunden
zweites:
    mov  r11, [rax+P_VEH_B]
gefunden:
    test r11, r11
    jne  nimm_handle
    mov  dword ptr ds:[STAND], 0   /* in keinem Fahrzeug: nur merken */
    mov  dword ptr ds:[ABLAUF], 0
    jmp  fertig
nimm_handle:
    mov  rdi, r11
    lea  rsi, [rsp+L_HANDLE]
    mov  edx, 2
    call ZUHANDLE

    /* Aufrufrahmen des Natives: Zeiger auf die Argumente, Zeiger auf das Ergebnis, Anzahl */
    lea  rax, [rsp+L_ARGS]
    mov  [rsp+L_KTX+0x00], rax
    lea  rax, [rsp+L_ERG]
    mov  [rsp+L_KTX+0x08], rax
    mov  dword ptr [rsp+L_KTX+0x10], 4

    /* "an" braucht einen Aufruf, "aus" zwei - erst Seite 1, dann Seite 0 */
    mov  eax, 1
    cmp  dword ptr [rsp+L_SOLL], 0
    jne  anzahl_steht
    mov  eax, 2
anzahl_steht:
    mov  [rsp+L_REST], eax

schleife:
    mov  eax, [rsp+L_SOLL]
    test eax, eax
    je   seite_aus
    mov  r9d, 1                 /* an */
    mov  ecx, 1                 /* 1 = links */
    cmp  eax, 2
    jne  fuellen
    xor  ecx, ecx               /* 0 = rechts */
    jmp  fuellen
seite_aus:
    xor  r9d, r9d
    mov  ecx, [rsp+L_REST]
    dec  ecx                    /* Rest 2 -> Seite 1, Rest 1 -> Seite 0 */
fuellen:
    /* Das Native ueberschreibt die Argumentplaetze, darum vor jedem Aufruf neu fuellen. */
    mov  rax, [rsp+L_HANDLE]
    mov  [rsp+L_ARGS+0x00], rax
    mov  rax, [rsp+L_HANDLE+8]
    mov  [rsp+L_ARGS+0x08], rax
    mov  [rsp+L_ARGS+0x10], rcx
    mov  [rsp+L_ARGS+0x18], r9
    lea  rdi, [rsp+L_KTX]
    call NATIVE
    mov  eax, [rsp+L_REST]
    dec  eax
    mov  [rsp+L_REST], eax
    jnz  schleife

    mov  eax, [rsp+L_SOLL]
    mov  ds:[STAND], eax
fertig:
    mov  dword ptr ds:[SPERRE], 0   /* Sperre abgeben */
raus:
    add  rsp, 0x68
    pop  r11
    pop  r10
    pop  r9
    pop  r8
    pop  rdi
    pop  rsi
    pop  rdx
    pop  rcx
    pop  rax
    ret
