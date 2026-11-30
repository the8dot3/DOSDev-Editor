; DE's ticker (DOS.C, tick_code): INT 1Ch, 18.2 times a second, while a
; build runs. DOS.C holds these bytes; nasm -f bin TICKER.ASM makes them
; again (test/run.sh checks they are the same when nasm is there).
bits 16
org 0
ticks:  dw 0                    ; 0: ticks in this second
secs:   dw 0                    ; 2: seconds so far
vseg:   dw 0B800h               ; 4: the text screen's segment
pos:    dw 0                    ; 6: the last digit's cell, in it
old:    dd 0                    ; 8: the handler before
entry:                          ; 12
        push ax
        push bx
        push dx
        push di
        push ds
        push es
        push cs
        pop ds
        inc word [ticks]
        cmp word [ticks], 18
        jb .done
        mov word [ticks], 0
        inc word [secs]
        mov ax, [secs]
        mov es, [vseg]
        mov di, [pos]
        mov bx, 10
.digit: xor dx, dx
        div bx
        add dl, '0'
        mov [es:di], dl
        sub di, 2
        test ax, ax
        jnz .digit
.done:  pop es
        pop ds
        pop di
        pop dx
        pop bx
        pop ax
        jmp far [cs:old]
