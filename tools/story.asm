; Histoire de test minimale OST
    jump .entry
$img    DC8, "bars.qoi", 0
.entry:
    lcons r0, $img      ; adresse du nom d'image en ROM
    lcons r1, 0         ; pas de son
    syscall 1           ; afficher le media
    lcons r0, 1         ; masque event = bouton OK
    syscall 2           ; attendre un evenement
    halt
