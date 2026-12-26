#include "pmpi.h"

int port10_receive()
{
    int word = 0;
    kernel_console_getc(10, &word);
    return word;
}

int port10_send(long word)
{
    int r;
    do
        r = kernel_console_putc(10, word);
    while (r != -6 && r != 0);
    return r;
}
