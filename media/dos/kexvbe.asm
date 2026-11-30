; KernelExEx - KEXVBE.COM: the VESA BIOS's mode list, into C:\KEXVBE.TXT
; Copyright (C) 2026, KernelExEx contributors. GPLv2.
;
; For the hardware report (kexinfo runs it): VBE version, OEM strings, video
; memory, and for every mode the BIOS lists: number, resolution, bits per
; pixel, memory model, attributes and linear framebuffer address. Only the
; VBE information calls (4F00h, 4F01h): no mode is set.

	org 100h

start:
	push cs
	pop es
	mov dx, fname
	xor cx, cx
	mov ah, 3Ch                 ; create
	int 21h
	jc .exit
	mov [fh], ax
	; VBE controller info, asking for VBE 2.0 fields
	mov dword [info], 'VBE2'
	mov di, info
	mov ax, 4F00h
	int 10h
	cmp ax, 004Fh
	jne .novbe
	cmp dword [info], 'VESA'
	jne .novbe
	mov si, s_vbe
	call puts
	mov ax, [info + 4]
	call hex4
	mov si, s_mem
	call puts
	mov ax, [info + 12h]        ; 64 KB units
	shr ax, 4                   ; MB
	call dec5
	mov si, s_mb
	call puts
	lds si, [info + 6]          ; OEM string
	call putfar
	mov si, s_sep
	call puts
	lds si, [info + 16h]        ; vendor (VBE 2.0)
	call putfar
	mov si, s_sep
	call puts
	lds si, [info + 1Ah]        ; product
	call putfar
	mov si, s_sep
	call puts
	lds si, [info + 1Eh]        ; product revision
	call putfar
	mov si, s_nl
	call puts
	; copy the mode list: it may point into the info block, which 4F01h reuses
	lds si, [info + 0Eh]
	mov di, modes
	mov cx, 255
.copy:
	lodsw
	stosw
	cmp ax, 0FFFFh
	je .copied
	loop .copy
	mov word [es:di], 0FFFFh
.copied:
	push cs
	pop ds
	mov si, modes
.mode:
	lodsw
	cmp ax, 0FFFFh
	je .done
	push si
	mov [cur], ax
	mov cx, ax
	mov di, minfo
	mov ax, 4F01h
	int 10h
	cmp ax, 004Fh
	jne .next
	mov si, s_mode
	call puts
	mov ax, [cur]
	call hex4
	mov si, s_colon
	call puts
	mov ax, [minfo + 12h]
	call dec5
	mov si, s_x
	call puts
	mov ax, [minfo + 14h]
	call dec5
	mov si, s_x
	call puts
	xor ah, ah
	mov al, [minfo + 19h]
	call dec5
	mov si, s_model
	call puts
	xor ah, ah
	mov al, [minfo + 1Bh]
	call dec5
	mov si, s_attr
	call puts
	mov ax, [minfo]
	call hex4
	mov si, s_lfb
	call puts
	mov ax, [minfo + 2Ah]
	call hex4
	mov ax, [minfo + 28h]
	call hex4
	mov si, s_nl
	call puts
.next:
	pop si
	jmp .mode
.novbe:
	mov si, s_novbe
	call puts
.done:
	mov bx, [fh]
	mov ah, 3Eh
	int 21h
.exit:
	mov ax, 4C00h
	int 21h

; write the 0-terminated string at DS:SI (DS = CS for our own strings)
puts:
	push ds
	push cs
	pop ds
	call putfar
	pop ds
	ret

; write the 0-terminated string at DS:SI (at most 80 characters)
putfar:
	mov ax, ds
	or ax, si
	jz .r
	push cx
	push dx
	mov dx, si
	xor cx, cx
.len:
	cmp byte [si], 0
	je .w
	inc si
	inc cx
	cmp cx, 80
	jb .len
.w:
	jcxz .p
	mov bx, [cs:fh]
	mov ah, 40h
	int 21h
.p:
	pop dx
	pop cx
.r:
	push cs
	pop ds
	ret

hex4:
	push ax
	mov di, numbuf
	mov cx, 4
.h:
	rol ax, 4
	mov bl, al
	and bl, 0Fh
	add bl, '0'
	cmp bl, '9'
	jbe .d
	add bl, 7
.d:
	mov [di], bl
	inc di
	loop .h
	mov byte [di], 0
	mov si, numbuf
	call puts
	pop ax
	ret

dec5:
	mov di, numbuf + 6
	mov byte [di], 0
	mov bx, 10
.l:
	xor dx, dx
	div bx
	add dl, '0'
	dec di
	mov [di], dl
	or ax, ax
	jnz .l
	mov si, di
	call puts
	ret

fname	db 'C:\KEXVBE.TXT', 0
s_vbe	db 'VBE ', 0
s_mem	db ', ', 0
s_mb	db ' MB video memory', 13, 10, 'OEM: ', 0
s_sep	db ' | ', 0
s_nl	db 13, 10, 0
s_mode	db 'mode ', 0
s_colon	db ': ', 0
s_x	db 'x', 0
s_model	db ' bpp, model ', 0
s_attr	db ', attributes ', 0
s_lfb	db ', framebuffer ', 0
s_novbe	db 'no VESA BIOS (4F00h failed)', 13, 10, 0

fh	dw 0
cur	dw 0
numbuf	times 8 db 0
info	times 512 db 0
minfo	times 256 db 0
modes	times 256 dw 0
