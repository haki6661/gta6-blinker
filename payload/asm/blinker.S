/* Blinker nach dem Navi fuer GTA 6 01.002.001.
 * Laeuft als eigener Block im Spiel und wird vom Ketten-Cave jeden Bildaufbau einmal gerufen,
 * naemlich da, wo das Spiel den Controller ausliest. Nach dem Einspielen braucht es kein
 * Payload mehr: der Mod haengt im Spiel und arbeitet allein.
 * Liest die beiden festen Navi-Felder, entscheidet links/rechts und setzt den Blinker des
 * Fahrzeugs, in dem die Spielfigur sitzt. Ruft dafuer nur den Handle-Aufloeser 0x411560 -
 * eine Blattfunktion aus drei Tabellenzugriffen, ohne Stapel und ohne Nebenwirkung.
 *
 * Weg zum Fahrzeug, abgeschrieben von der Spielfunktion "Fahrzeug der Figur" (0x719F040):
 *   [0xE0DBCB0] -> Halter, +0x9C ist das Handle der Spielfigur
 *   0x411560(Handle) -> Spielfigur
 *   Bit 5 in +0x10 und +0x8A8 ungleich 0 -> das Fahrzeug steht in +0x8A8, sonst in +0x8B8
 *
 * Navi-Felder (feste Adressen, am 08.12.2026 belegt):
 *   0xB30AD00 int32 Kennung der Anweisung: ungerade = rechts, gerade = links, 0 = keine
 *   0xB30AD28 float Entfernung in Metern, genau 0 solange keine Anweisung laeuft
 *
 * Eigene Daten (DATEN):
 *   +0x00 u32 Schwelle als Float-Bits. 0 schaltet den Mod ab, dann wird nichts angefasst.
 *   +0x04 u32 Stand: 1 solange der Mod blinkt. Das Ausschalten wird nur einmal geschrieben,
 *         damit man dazwischen von Hand blinken kann.
 *
 * Bauen: tools/asm.sh blinker 0x9369710 DATEN=0x9369700
 */
.intel_syntax noprefix
.set NAVI_ID,    0x0B30AD00
.set NAVI_DIST,  0x0B30AD28
.set SPIELER,    0x0E0DBCB0
.set AUFLOESER,  0x00411560
.set SCHWELLE,   DATEN
.set STAND,      DATEN+4
.set P_HANDLE,   0x9C
.set P_FLAG,     0x10
.set P_BIT,      0x20
.set P_VEH_A,    0x8A8
.set P_VEH_B,    0x8B8
.set V_SIDE,     0xA7E
.set V_FLAG,     0xC6
.set V_BIT,      0x04
.set V_COPY,     0xA38
.set V_COPY_OFF, 0x8E
.set LINKS,      10
.globl _start
_start:
    push rax
    push rcx
    push rdx
    push rsi
    push rdi
    push r8                     /* nur zum Ausgleich: 8 Ablagen halten den Stapel ausgerichtet */
    push r10
    push r11

    mov  r10d, ds:[SCHWELLE]
    test r10d, r10d
    je   fertig                 /* Mod aus */

    /* Beide Werte sind nichtnegative Floats. Fuer die vergleicht der ganzzahlige
     * Vergleich genauso wie der Float-Vergleich, darum ohne SSE. */
    mov  edx, ds:[NAVI_DIST]
    test edx, edx
    je   aus                    /* 0 m: keine Anweisung */
    cmp  edx, r10d
    ja   aus                    /* weiter weg als die Schwelle */
    mov  esi, ds:[NAVI_ID]
    test esi, esi
    jle  aus                    /* keine gueltige Kennung */
    and  esi, 1
    add  esi, LINKS             /* 10 = links, 11 = rechts */
    mov  edx, 1
    jmp  stand
aus:
    xor  esi, esi
    xor  edx, edx
stand:
    test edx, edx
    jne  merken                 /* an: jeden Bildaufbau schreiben, das Spiel setzt zurueck */
    cmp  dword ptr ds:[STAND], 0
    je   fertig                 /* war schon aus: nicht anfassen, sonst geht von Hand nicht */
merken:
    mov  dword ptr ds:[STAND], edx

    mov  r11, ds:[SPIELER]
    test r11, r11
    je   fertig
    mov  edi, [r11+P_HANDLE]
    call AUFLOESER              /* rax = Spielfigur; verwirft rax, rcx, rdi */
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
    je   fertig                 /* sitzt in keinem Fahrzeug */
    test edx, edx
    je   abschalten
    mov  [r11+V_SIDE], si
    mov  rcx, [r11+V_COPY]
    cmp  rcx, 0x10000
    jbe  nurbit
    mov  [rcx+V_COPY_OFF], si
nurbit:
    or   byte ptr [r11+V_FLAG], V_BIT
    jmp  fertig
abschalten:
    and  byte ptr [r11+V_FLAG], 0xFB
fertig:
    pop  r11
    pop  r10
    pop  r8
    pop  rdi
    pop  rsi
    pop  rdx
    pop  rcx
    pop  rax
    ret
