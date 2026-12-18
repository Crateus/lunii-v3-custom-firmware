; Story multi-noeuds : 3 images navigables (molette), OK = valider -> ecran final.
; Convention evenement (R0 apres syscall 2) : bit0=OK, bit5=LEFT(0x20), bit6=RIGHT(0x40)
    jump .n0
$img0   DC8, "red.qoi", 0
$img1   DC8, "green.qoi", 0
$img2   DC8, "blue.qoi", 0
$imgE   DC8, "end.qoi", 0

.n0:
    lcons r0, $img0
    lcons r1, 0
    syscall 1
.w0:
    lcons r0, 0x61          ; attendre OK|LEFT|RIGHT
    syscall 2
    mov r2, r0
    lcons r1, 1
    and r1, r2
    skipz r1
    jump .end               ; OK -> fin
    lcons r1, 0x40
    and r1, r2
    skipz r1
    jump .n1                 ; RIGHT -> noeud 1
    jump .n2                 ; sinon (LEFT) -> noeud 2 (wrap)

.n1:
    lcons r0, $img1
    lcons r1, 0
    syscall 1
.w1:
    lcons r0, 0x61
    syscall 2
    mov r2, r0
    lcons r1, 1
    and r1, r2
    skipz r1
    jump .end
    lcons r1, 0x40
    and r1, r2
    skipz r1
    jump .n2                 ; RIGHT -> noeud 2
    jump .n0                 ; LEFT -> noeud 0

.n2:
    lcons r0, $img2
    lcons r1, 0
    syscall 1
.w2:
    lcons r0, 0x61
    syscall 2
    mov r2, r0
    lcons r1, 1
    and r1, r2
    skipz r1
    jump .end
    lcons r1, 0x40
    and r1, r2
    skipz r1
    jump .n0                 ; RIGHT -> noeud 0 (wrap)
    jump .n1                 ; LEFT -> noeud 1

.end:
    lcons r0, $imgE
    lcons r1, 0
    syscall 1
    halt
