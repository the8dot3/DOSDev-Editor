/* Test stand-in: DJGPP's <go32.h>, the selector for the first megabyte. */
extern unsigned short _dos_ds;
/* ... and the transfer buffer in the first megabyte, for BIOS calls that
 * fill in memory (in DJGPP a macro, its linear address). */
extern unsigned long __tb;
