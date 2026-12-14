/* T.C: the program the trial debugger runs. */
#include <stdio.h>

int counter = 5;

static int twice(int n)
{
    int doubled = n * 2;
    return doubled;
}

int main(void)
{
    int i, total = 0;
    char name[8] = "abc";
    for (i = 1; i <= 3; i++) {
        total += twice(i);
        counter++;
    }
    printf("total %d counter %d %s\n", total, counter, name);
    return 3;
}
