/* SPDX-License-Identifier: MIT
 * Dieser Block haengt an keinem SDK-Header und steht darum unter MIT:
 * nach Belieben in eigene Trainer und Mod-Menues einbauen. Eine Erwaehnung waere nett.
 */
/* Messfassung fuer gta6-blinker - ruft NICHTS.
 *
 * Nach dem Absturz vom 09.12.2026 steht die Frage im Raum, ob die Einhaengestelle
 * (0x707C1FB, Aufruf der Sperrfunktion in "Figur des Spielers") von mehreren Straengen
 * zugleich gerufen wird. Gemessen wurde, dass sie rund 500 Mal je Sekunde laeuft, also
 * etwa 17 Mal je Bild - das kann ein Strang sein, der oft laeuft, oder mehrere.
 *
 * Davon haengt ab, ob der Blinker-Block eine Absicherung braucht: laufen zwei Straenge
 * zugleich durch ihn, koennen beide denselben Wechsel sehen und beide das Native rufen.
 * ncall hat an derselben Stelle mit Absicht ein "lock cmpxchg".
 *
 * Dieser Block fasst ausschliesslich eigene Adressen an. Keine Spielfunktion, kein Feld
 * des Spiels, kein Schreiben ausserhalb von MESS und TAB. Er kann das Spiel nicht toeten,
 * ausser durch sein blosses Dasein an der Einhaengestelle.
 *
 * Woran man die Straenge auseinanderhaelt: jeder Strang hat seinen eigenen Stapel. Die
 * oberen Bits von rsp (ohne die untersten 20, also in Schritten von 1 MiB) sind damit eine
 * Kennung des Strangs. Acht Plaetze, je Platz die Kennung und wie oft er vorbeikam.
 *
 * MESS:
 *   +0x00 u32 Sperre (0 frei, 1 belegt) - nur zum Zaehlen, der Block haelt sie winzig kurz
 *   +0x04 u32 Takte insgesamt
 *   +0x08 u32 wie oft die Sperre schon belegt war
 *   +0x0C u32 wie oft die Tabelle voll war (mehr als acht Straenge)
 * TAB: acht Paare zu 16 Byte - Kennung des Strangs, Anzahl
 *
 * Bauen: tools/asm.sh messer 0x936A000 MESS=0x9369340 TAB=0x9369380
 */
.intel_syntax noprefix
.globl _start
_start:
    pushfq
    push rax
    push rcx
    push rdx

    inc  dword ptr ds:[MESS+4]       /* Takte insgesamt */

    /* Strang eintragen: Kennung ist rsp ohne die untersten 20 Bit */
    mov  rax, rsp
    shr  rax, 20
    mov  ecx, TAB
    mov  edx, 8
suche:
    cmp  [rcx], rax
    je   gefunden
    cmp  qword ptr [rcx], 0
    je   neuer_strang
    add  rcx, 16
    dec  edx
    jnz  suche
    inc  dword ptr ds:[MESS+12]      /* Tabelle voll */
    jmp  sperre
neuer_strang:
    mov  [rcx], rax
gefunden:
    inc  qword ptr [rcx+8]

    /* Sperre nehmen und gleich wieder abgeben. Dass hier etwas zusammentrifft, ist
     * unwahrscheinlich, weil das Fenster winzig ist - die Strangtabelle ist die
     * eigentliche Antwort. Der Zaehler kostet nichts und kann nur bestaetigen. */
sperre:
    xor  eax, eax
    mov  ecx, 1
    lock cmpxchg dword ptr ds:[MESS], ecx
    jne  besetzt
    mov  dword ptr ds:[MESS], 0
    jmp  fertig
besetzt:
    lock inc dword ptr ds:[MESS+8]
fertig:
    pop  rdx
    pop  rcx
    pop  rax
    popfq
    ret
