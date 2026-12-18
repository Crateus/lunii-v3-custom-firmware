; Story audio : 3 noeuds navigables, chacun affiche une image ET joue un WAV (R1).
; Convention evenement (R0 apres syscall 2) : bit0=OK, bit5=LEFT(0x20), bit6=RIGHT(0x40)
    jump .n0
$img0   DC8, "red.qoi", 0
$img1   DC8, "green.qoi", 0
$img2   DC8, "blue.qoi", 0
$imgE   DC8, "end.qoi", 0
$snd0   DC8, "s0.wav", 0
$snd1   DC8, "s1.wav", 0
$snd2   DC8, "s2.wav", 0
$sndE   DC8, "sE.wav", 0

.n0:
    lcons r0, $img0
    lcons r1, $snd0
    syscall 1
.w0:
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
    jump .n1
    jump .n2

.n1:
    lcons r0, $img1
    lcons r1, $snd1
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
    jump .n2
    jump .n0

.n2:
    lcons r0, $img2
    lcons r1, $snd2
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
    jump .n0
    jump .n1

.end:
    lcons r0, $imgE
    lcons r1, $sndE
    syscall 1
    halt
