/*
  !!DESCRIPTION!! the memory and string functions over all lengths and the borders of pages
  !!ORIGIN!!      Turbo65
  !!LICENCE!!     as cc65, see LICENSE
*/

#include <stdio.h>
#include <string.h>

static unsigned char a[1100], b[1100];
static unsigned failures;

static void fail (const char* what, unsigned n, unsigned d)
{
    if (++failures < 20) {
        printf ("%s: length %u, distance %u\n", what, n, d);
    }
}

static void fill (void)
{
    unsigned i;
    unsigned char x = 7;
    for (i = 0; i < sizeof (a); ++i) {
        a[i] = x = (unsigned char) (x * 5 + 3);
        b[i] = 0xEE;
    }
}

/* b[from .. from + n - 1] is a[0 ..], and nothing else has changed */
static int same (unsigned from, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; ++i) {
        if (b[from + i] != a[i]) return 0;
    }
    return b[from + n] == 0xEE && (from == 0 || b[from - 1] == 0xEE);
}

static const unsigned len[] = { 0, 1, 2, 3, 4, 7, 127, 128, 129, 254, 255, 256, 257, 258, 511, 512, 513, 768, 1000 };

int main (void)
{
    unsigned char i, k;
    unsigned n, d;
    char* s = (char*) a;
    char* t = (char*) b;

    for (i = 0; i < sizeof (len) / sizeof (len[0]); ++i) {
        n = len[i];
        for (k = 0; k < 3; ++k) {
            d = k * 37;
            fill ();
            if (memcpy (b + d, a, n) != b + d || !same (d, n)) fail ("memcpy", n, d);
            if (memcmp (a, b + d, n) != 0) fail ("memcmp ==", n, d);
            if (n) {
                b[d + n - 1] ^= 0x80;           /* the last byte counts, without a sign */
                if (memcmp (a, b + d, n) == 0 || (memcmp (a, b + d, n) > 0) != (a[n - 1] > 127) ||
                    (memcmp (b + d, a, n) > 0) == (a[n - 1] > 127)) fail ("memcmp !=", n, d);
                if (memcmp (a, b + d, n - 1) != 0) fail ("memcmp n - 1", n, d);
            }
            fill ();
            memcpy (b, a, sizeof (b) - 1);
            memmove (b + 1, b, n);
            if (n && b[1] != a[0]) fail ("memmove up", n, d);
            if (memcmp (b + 1, a, n) != 0) fail ("memmove up", n, d);
            memmove (b, b + 1, n);
            if (memcmp (b, a, n) != 0) fail ("memmove down", n, d);
            fill ();
            if (memset (b + d, 0x5A, n) != b + d) fail ("memset", n, d);
            for (n = 0; n < len[i]; ++n) {
                if (b[d + n] != 0x5A) { fail ("memset", len[i], d); break; }
            }
            if (b[d + n] != 0xEE) fail ("memset", n, d);

            /* strings: nothing in a is 0 before s[n] */
            fill ();
            for (n = 0; n < sizeof (a); ++n) a[n] |= 1;
            n = len[i];
            s[n] = 0;
            if (strlen (s) != n) fail ("strlen", n, d);
            if (strcpy (t + d, s) != t + d || !same (d, n + 1)) fail ("strcpy", n, d);
            if (strcmp (s, t + d) != 0) fail ("strcmp ==", n, d);
            if (strchr (s, 0) != s + n) fail ("strchr 0", n, d);
            if (n) {
                t[d + n - 1] = 0;
                if (strcmp (s, t + d) <= 0 || strcmp (t + d, s) >= 0) fail ("strcmp shorter", n, d);
                t[d + n - 1] = 2;
                if ((strcmp (s, t + d) > 0) != ((unsigned char) s[n - 1] > 2)) fail ("strcmp !=", n, d);
                s[n - 1] = 2;
                if (strchr (s, 2) != s + n - 1) fail ("strchr", n, d);
            }
            if (strchr (s, 4) != 0) fail ("strchr none", n, d);
            strcpy (t + d, "xyz");
            if (strcat (t + d, s) != t + d || strlen (t + d) != n + 3 || strcmp (t + d + 3, s) != 0) fail ("strcat", n, d);
        }
    }
    printf ("failures: %u\n", failures);
    return failures != 0;
}
