option casemap:none

.code

PUBLIC CameraMouseDeltaHookStart
PUBLIC CameraMouseDeltaHookEnd
PUBLIC CameraMouseOriginalCallSlot

; Удалённый переход для FUN_1406ab2f0.
; В перехваченном вызове XMM15 содержит фактический шаг кадра игры.
CameraMouseDeltaHookStart LABEL BYTE
    sub rsp, 28h
    movss dword ptr [rsp+20h], xmm15

    ; Вызов исходного считывателя относительной мыши; C++ заполняет адрес ниже.
    db 048h, 0B8h
CameraMouseOriginalCallSlot LABEL QWORD
    dq 0
    call rax
    mov rdx, rax
    movss xmm0, dword ptr [rsp+20h]
    add rsp, 28h

    ; Коэффициент = ограничение шага кадра / (1/60) диапазоном 0,25–4,0.
    ; Вектор мыши умножается на обратный коэффициент, который камера применит позже.
    ucomiss xmm0, xmm0
    jp CameraMouseDeltaUseIdentity
    xorps xmm2, xmm2
    ucomiss xmm0, xmm2
    jbe CameraMouseDeltaUseIdentity

    mov eax, 03C888889h
    movd xmm1, eax
    divss xmm0, xmm1

    mov eax, 03E800000h
    movd xmm1, eax
    comiss xmm1, xmm0
    jbe CameraMouseDeltaCheckMaximum
    movaps xmm0, xmm1

CameraMouseDeltaCheckMaximum:
    mov eax, 040800000h
    movd xmm1, eax
    comiss xmm0, xmm1
    jbe CameraMouseDeltaCalculateReciprocal
    movaps xmm0, xmm1

CameraMouseDeltaCalculateReciprocal:
    mov eax, 03F800000h
    movd xmm1, eax
    divss xmm1, xmm0
    jmp CameraMouseDeltaApply

CameraMouseDeltaUseIdentity:
    mov eax, 03F800000h
    movd xmm1, eax

CameraMouseDeltaApply:
    movss xmm0, dword ptr [rdx]
    mulss xmm0, xmm1
    movss dword ptr [rdx], xmm0

    movss xmm0, dword ptr [rdx+4]
    mulss xmm0, xmm1
    movss dword ptr [rdx+4], xmm0

    mov rax, rdx
    ret
CameraMouseDeltaHookEnd LABEL BYTE

END
