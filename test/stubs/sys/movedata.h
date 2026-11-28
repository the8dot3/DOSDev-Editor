/* Test stand-in: copying to and from the first megabyte, from DJGPP's <sys/movedata.h>. */
void dosmemget(unsigned long _offset, unsigned long _length, void *_buffer);
void dosmemput(const void *_buffer, unsigned long _length, unsigned long _offset);
