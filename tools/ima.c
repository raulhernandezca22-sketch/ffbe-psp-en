/* IMA ADPCM (4 bits por muestra, nibble bajo primero) para build_se.py; lo compila él solo con gcc.
 * El estado del decodificador empieza en (0, 0); se devuelve el estado al llegar a loop_start para que el
 * bucle vuelva sin chasquidos. Debe decodificar igual que psp/src/se.c. */
#include <stdint.h>

static const int16_t STEP[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,
 97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,
 1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,
 9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int8_t IDX[16] = {-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8};

void ima_encode(const int16_t *in, int n, uint8_t *out, int loop_start, int16_t *lp, uint8_t *li) {
    int pred = 0, index = 0;
    *lp = 0; *li = 0;
    for (int i = 0; i < n; i++) {
        if (i == loop_start) { *lp = (int16_t)pred; *li = (uint8_t)index; }
        int step = STEP[index], diff = in[i] - pred, code = 0;
        if (diff < 0) { code = 8; diff = -diff; }
        int vd = step >> 3;
        if (diff >= step) { code |= 4; diff -= step; vd += step; }
        step >>= 1;
        if (diff >= step) { code |= 2; diff -= step; vd += step; }
        step >>= 1;
        if (diff >= step) { code |= 1; vd += step; }
        pred += (code & 8) ? -vd : vd;
        if (pred > 32767) pred = 32767;
        if (pred < -32768) pred = -32768;
        index += IDX[code];
        if (index < 0) index = 0;
        if (index > 88) index = 88;
        if (i & 1) out[i >> 1] |= (uint8_t)(code << 4);
        else out[i >> 1] = (uint8_t)code;
    }
}
