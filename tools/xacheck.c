// tools/sound.py check: decodes one channel of MUSIC.XA whole, as sound.py's unpack() does (the hardware's ADPCM), and
// compares it with the PCM it was made from. Prints: SNR dB, samples off by more than LIMIT, the worst error and where (s).
// usage: xacheck MUSIC.XA CHANNEL REF.pcm LIMIT
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    FILE *xa = fopen(argv[1], "rb"), *ref = fopen(argv[3], "rb");
    const int ch = atoi(argv[2]), limit = atoi(argv[4]);
    if (!xa || !ref) return 2;
    static const int kF[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    uint8_t sec[2336];
    int state[2][2] = {{0, 0}, {0, 0}}, worst = 0;
    long over = 0, n = 0, worstAt = 0, s = 0;
    double sig = 0, noise = 0;
    for (;; s++) {
        if (fseek(xa, (s * 8 + ch) * 2336L, SEEK_SET) || fread(sec, 1, 2336, xa) != 2336) break;
        if (sec[0] != 1 || sec[1] != ch || sec[2] != 0x64 || sec[3] != 1) { fprintf(stderr, "sector %ld: bad subheader\n", s); return 1; }
        for (int g = 0; g < 18; g++) {
            const uint8_t* grp = sec + 8 + g * 128;
            int16_t out[2][112];
            for (int unit = 0; unit < 8; unit++) {
                const int head = grp[4 + unit], shift = head & 15, f = head >> 4, c = unit & 1;
                for (int i = 0; i < 28; i++) {
                    int nib = grp[16 + i * 4 + unit / 2] >> (unit & 1) * 4 & 15;
                    if (nib > 7) nib -= 16;
                    int v = (nib << 12 >> shift) + ((state[c][0] * kF[f][0] + state[c][1] * kF[f][1] + 32) >> 6);
                    v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
                    state[c][1] = state[c][0], state[c][0] = v;
                    out[c][unit / 2 * 28 + i] = (int16_t)v;
                }
            }
            for (int i = 0; i < 112; i++)
                for (int c = 0; c < 2; c++, n++) {
                    int16_t want;
                    if (fread(&want, 2, 1, ref) != 1) want = 0;
                    const int e = abs(out[c][i] - want);
                    sig += (double)want * want, noise += (double)e * e;
                    if (e > limit) over++;
                    if (e > worst) worst = e, worstAt = n;
                }
        }
    }
    printf("%.1f %ld %d %.2f\n", 10 * log10((sig + 1) / (noise + 1)), over, worst, worstAt / 2.0 / 37800.0);
    return 0;
}
