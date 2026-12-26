#define FUNC(name) \
	.section ".opd","aw"; .align 3; .globl name; \
name:	.quad .name, .TOC.@tocbase, 0; \
	.text; .align 2; .globl .name; .type .name,@function; \
.name:
#define END(name) \
	.long 0; .long 1; .long 0; \
	.size .name,.-.name

FUNC(_Z11memset_stubPvim)
	b	.memset
END(_Z11memset_stubPvim)

FUNC(_Z11memcpy_stubPvPKvm)
	b	.memcpy
END(_Z11memcpy_stubPvPKvm)

FUNC(_Z11strlen_stubPKc)
	b	.strlen
END(_Z11strlen_stubPKc)

FUNC(_Z10abort_stubv)
	b	.abort
END(_Z10abort_stubv)

FUNC(__cxa_pure_virtual)
	b	._Z10abort_stubv
END(__cxa_pure_virtual)
