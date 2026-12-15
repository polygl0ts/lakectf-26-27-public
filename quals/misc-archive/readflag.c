#include <stdio.h>
#include <string.h>

static const char flag[] = "FLAG";

int main(int argc, char **argv)
{
    const char *expected[] = {"give", "me", "the", "flag"};

    if (argc != 5)
    {
        fprintf(stderr, "Usage: %s give me the flag\n", argv[0]);
        return 1;
    }

    for (int i = 1; i < 5; i++)
    {
        if (strcmp(argv[i], expected[i - 1]) != 0)
        {
            fprintf(stderr, "%s != %s\n", argv[i], expected[i - 1]);
            return 1;
        }
    }

    return puts(flag) == EOF;
}
