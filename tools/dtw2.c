/*
 * dtw2.c — alignement temporel dynamique entre deux suites de trames (audio contre audio).
 *
 * Pas autorisés : (1,1), (2,1), (1,2) -> le rapport de tempo reste entre 1/2 et 2.
 * Couloir : |j - i*M/N| <= W trames. Coût local : 1 - cosinus.
 *
 * Usage : dtw2 X.bin N Y.bin M B W chemin.txt
 *   X : N trames × B (enregistrement) ; Y : M trames × B (référence synthétisée)
 * Sortie : une ligne "i j" par point du chemin, du début à la fin.
 */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static float *load(const char *path, size_t count)
{
    float *p = malloc(count * sizeof(float));
    FILE *f = fopen(path, "rb");
    if (!f || fread(p, sizeof(float), count, f) != count) {
        fprintf(stderr, "lecture impossible : %s\n", path);
        exit(1);
    }
    fclose(f);
    return p;
}

static void normalize(float *a, int n, int B)
{
    for (int i = 0; i < n; i++) {
        double s = 1e-9;
        for (int b = 0; b < B; b++) s += (double)a[(size_t)i * B + b] * a[(size_t)i * B + b];
        s = sqrt(s);
        for (int b = 0; b < B; b++) a[(size_t)i * B + b] /= (float)s;
    }
}

static int N, M, B, W;
static float *X, *Y;

static float cost(int i, int j)
{
    double d = 0;
    const float *a = X + (size_t)i * B, *b = Y + (size_t)j * B;
    for (int k = 0; k < B; k++) d += a[k] * b[k];
    return (float)(1.0 - d);
}

static int jc(int i) { return (int)((double)i * M / N); }

int main(int argc, char **argv)
{
    if (argc < 8) return 1;
    N = atoi(argv[2]); M = atoi(argv[4]); B = atoi(argv[5]); W = atoi(argv[6]);
    if (N <= 0 || M <= 0 || B <= 0 || W <= 0) return 1;
    X = load(argv[1], (size_t)N * B);
    Y = load(argv[3], (size_t)M * B);
    normalize(X, N, B);
    normalize(Y, M, B);

    int S = 2 * W + 1;
    float *D = malloc((size_t)N * S * sizeof(float));
    unsigned char *P = malloc((size_t)N * S);
#define AT(i, j) ((size_t)(i) * S + ((j) - jc(i) + W))
#define IN(i, j) ((i) >= 0 && (j) >= 0 && (j) < M && (j) - jc(i) >= -W && (j) - jc(i) <= W)
    for (int i = 0; i < N; i++) {
        for (int j = jc(i) - W; j <= jc(i) + W; j++) {
            if (j < 0 || j >= M) continue;
            size_t k = AT(i, j);
            float c = cost(i, j);
            if (i == 0 && j == 0) { D[k] = c; P[k] = 0; continue; }
            float best = FLT_MAX;
            unsigned char bp = 0;
            if (IN(i - 1, j - 1) && D[AT(i - 1, j - 1)] < FLT_MAX) {
                float v = D[AT(i - 1, j - 1)] + 2 * c;
                if (v < best) { best = v; bp = 1; }
            }
            if (IN(i - 2, j - 1) && D[AT(i - 2, j - 1)] < FLT_MAX) {
                float v = D[AT(i - 2, j - 1)] + 2 * cost(i - 1, j) + c;
                if (v < best) { best = v; bp = 2; }
            }
            if (IN(i - 1, j - 2) && D[AT(i - 1, j - 2)] < FLT_MAX) {
                float v = D[AT(i - 1, j - 2)] + 2 * cost(i, j - 1) + c;
                if (v < best) { best = v; bp = 3; }
            }
            D[k] = best;
            P[k] = bp;
        }
        /* cases hors couloir de la ligne : marquées inatteignables */
        for (int s = 0; s < S; s++) {
            int j = jc(i) - W + s;
            if (j < 0 || j >= M) D[(size_t)i * S + s] = FLT_MAX;
        }
    }
    if (!IN(N - 1, M - 1) || D[AT(N - 1, M - 1)] >= FLT_MAX) {
        fprintf(stderr, "pas de chemin (couloir trop étroit ?)\n");
        return 2;
    }
    fprintf(stderr, "coût moyen : %.4f\n", D[AT(N - 1, M - 1)] / (N + M));

    /* remontée du chemin */
    int *pi = malloc(sizeof(int) * (size_t)(N + M) * 2), *pj = malloc(sizeof(int) * (size_t)(N + M) * 2);
    int n = 0, i = N - 1, j = M - 1;
    while (1) {
        pi[n] = i; pj[n] = j; n++;
        unsigned char bp = P[AT(i, j)];
        if (bp == 0) break;
        if (bp == 1) { i -= 1; j -= 1; }
        else if (bp == 2) { pi[n] = i - 1; pj[n] = j; n++; i -= 2; j -= 1; }
        else { pi[n] = i; pj[n] = j - 1; n++; i -= 1; j -= 2; }
    }
    FILE *o = fopen(argv[7], "w");
    for (int k = n - 1; k >= 0; k--) fprintf(o, "%d %d\n", pi[k], pj[k]);
    fclose(o);
    return 0;
}
