	.text
	.intel_syntax noprefix
/* MSVC "__libm_sse2_*" convention: argument(s) in xmm0[/xmm1], result in xmm0, everything else preserved */
.macro SAVE
	push eax
	push ecx
	push edx
	sub esp, 112
	movups [esp+0], xmm1
	movups [esp+16], xmm2
	movups [esp+32], xmm3
	movups [esp+48], xmm4
	movups [esp+64], xmm5
	movups [esp+80], xmm6
	movups [esp+96], xmm7
.endm
.macro RESTORE
	movups xmm1,[esp+0]
	movups xmm2,[esp+16]
	movups xmm3,[esp+32]
	movups xmm4,[esp+48]
	movups xmm5,[esp+64]
	movups xmm6,[esp+80]
	movups xmm7,[esp+96]
	add esp,112
	pop edx
	pop ecx
	pop eax
.endm
.macro UNARY name, cfn
	.globl \name
\name:
	SAVE
	sub esp,16
	movsd [esp], xmm0
	call \cfn
	fstp qword ptr [esp]
	movsd xmm0,[esp]
	add esp,16
	RESTORE
	ret
.endm
UNARY sym_sin, c_sin
UNARY sym_cos, c_cos
UNARY sym_atan, c_atan
UNARY sym_sqrt, c_sqrt
	.globl sym_pow
sym_pow:
	SAVE
	movaps xmm7,xmm1
	sub esp,16
	movsd [esp], xmm0
	movsd [esp+8], xmm7
	call c_pow
	fstp qword ptr [esp]
	movsd xmm0,[esp]
	add esp,16
	RESTORE
	ret
/* _CIfmod: st(1)=x, st(0)=y -> st(0)=fmod(x,y) */
	.globl sym_CIfmod
sym_CIfmod:
	push eax
	fxch st(1)
	1:	fprem
	fnstsw ax
	test ax,0x400
	jnz 1b
	fstp st(1)
	pop eax
	ret
/* sym_ftol3 / sym_dtol3: double in xmm0 -> edx:eax (truncate) */
	.globl sym_ftol3
	.globl sym_dtol3
sym_ftol3:                      /* float in xmm0 */
	sub esp,8
	movss [esp],xmm0
	fld dword ptr [esp]
	fisttp qword ptr [esp]
	mov eax,[esp]
	mov edx,[esp+4]
	add esp,8
	ret
sym_dtol3:                      /* double in xmm0 */
	sub esp,8
	movsd [esp],xmm0
	fld qword ptr [esp]
	fisttp qword ptr [esp]
	mov eax,[esp]
	mov edx,[esp+4]
	add esp,8
	ret
	.globl sym_ltod3
sym_ltod3:
	ret
/* trivial no-op stubs for things the plain DSP path never executes */
	.globl sym_sec_check
sym_sec_check:
	ret
	.globl sym_cxxframe
sym_cxxframe:
	ret
	.globl sym_purecall
sym_purecall:
	ud2
	.globl sym_rangecheck
sym_rangecheck:
	ud2
	.globl dummyret
dummyret:
	xor eax,eax
	ret 40
	.data
	.globl sym_sec_cookie
sym_sec_cookie:	.long 0xBB40E64E
	.globl sym_fltused
sym_fltused:	.long 0
	.globl sym_type_info_vtbl
sym_type_info_vtbl:	.long 0,0,0,0
	.globl sym_imp_CloseHandle_4
sym_imp_CloseHandle_4:	.long win_CloseHandle
	.globl sym_imp_CreateFileA_28
sym_imp_CreateFileA_28:	.long win_CreateFileA
	.globl sym_imp_CreateThread_24
sym_imp_CreateThread_24:	.long dummyret
	.globl sym_imp_GetSystemDirectoryA_8
sym_imp_GetSystemDirectoryA_8:	.long win_GetSystemDirectoryA
	.globl sym_imp_QueryPerformanceCounter_4
sym_imp_QueryPerformanceCounter_4:	.long dummyret
	.globl sym_imp_QueryPerformanceFrequency_4
sym_imp_QueryPerformanceFrequency_4:	.long dummyret
	.globl sym_imp_ReadFile_20
sym_imp_ReadFile_20:	.long win_ReadFile
	.globl sym_imp_SetFilePointer_16
sym_imp_SetFilePointer_16:	.long win_SetFilePointer
	.globl sym_imp_SetThreadPriority_8
sym_imp_SetThreadPriority_8:	.long dummyret
	.globl sym_imp_Sleep_4
sym_imp_Sleep_4:	.long dummyret
	.globl sym_imp_free
sym_imp_free:	.long dummyret
	.globl sym_imp_malloc
sym_imp_malloc:	.long dummyret
	.text
	.globl sym_x__DirectSoundCreate8_12
	.globl sym_x__DirectSoundCreate_12
sym_x__DirectSoundCreate8_12:
sym_x__DirectSoundCreate_12:
	mov eax,1
	ret
