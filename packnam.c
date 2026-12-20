/*
    This file is part of packnam.

    packnam is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    packnam is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with packnam.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TILES 1024
#define ROW_STRIDE 32
#define MAX_ADDRESS 0xffffu
#define MAX_RUN 0x3f

static const char program_version[] = "packnam 1.0";

/* Prints usage message and exits. */
static void usage(void)
{
    printf(
        "Usage: packnam [--width=NUM] [--vram-address=NUM]\n"
        "               [--output=FILE] [--zero-terminate]\n"
        "               [--verbose]\n"
        "               [--help] [--usage] [--version]\n"
        "                FILE\n");
    exit(0);
}

/* Prints help message and exits. */
static void help(void)
{
    printf("Usage: packnam [OPTION...] FILE\n\n"
           "packnam encodes a raw NES nametable.\n\n"
           "Options:\n\n"
           "  --width=NUM                     Tiles per row, 1 to %d (default %d)\n"
           "  --vram-address=NUM              VRAM start address, 0 to %#x (default 0x2000)\n"
           "  --output=FILE                   Store encoded data in FILE\n"
           "  --zero-terminate                Zero-terminate the output\n"
           "  --verbose                       Print statistics\n"
           "  --help                          Give this help list\n"
           "  --usage                         Give a short usage message\n"
           "  --version                       Print program version\n",
           MAX_TILES, ROW_STRIDE, MAX_ADDRESS);
    exit(0);
}

/* Prints version and exits. */
static void version(void)
{
    printf("%s\n", program_version);
    exit(0);
}

static size_t parse_number(const char *name, const char *value, long min, long max)
{
    char *end;
    errno = 0;
    long number = strtol(value, &end, 0);
    if (errno == ERANGE || end == value || *end || number < min || number > max) {
        fprintf(stderr, "packnam: invalid %s `%s' (expected %ld to %ld)\n",
                name, value, min, max);
        exit(EXIT_FAILURE);
    }
    return (size_t)number;
}

static int starts_run(const unsigned char *tiles, size_t remaining)
{
    return remaining >= 4 && tiles[0] == tiles[1] &&
           tiles[0] == tiles[2] && tiles[0] == tiles[3];
}

/* Emit horizontal records, each with a two-byte address and six-bit count. */
static int pack_nametable(const unsigned char *nametable, size_t nametable_sz,
                          size_t width, size_t vram_address, int zero_terminate,
                          unsigned char *out, size_t *out_sz)
{
    size_t pos = 0;
    while (nametable_sz > 0) {
        size_t row_sz = nametable_sz < width ? nametable_sz : width;
        if (vram_address + row_sz - 1 > MAX_ADDRESS)
            return 0;

        size_t x = 0;
        while (x < row_sz) {
            const unsigned char *tiles = nametable + x;
            size_t remaining = row_sz - x;
            /* Skip zero tiles between records. Short gaps fit in a literal. */
            if (tiles[0] == 0) {
                ++x;
                continue;
            }

            size_t addr = vram_address + x;
            out[pos++] = (unsigned char)(addr >> 8);
            out[pos++] = (unsigned char)(addr & 0xff);

            size_t count;
            if (starts_run(tiles, remaining)) {
                count = 4;
                while (count < remaining && count < MAX_RUN && tiles[count] == tiles[0])
                    ++count;
                out[pos++] = (unsigned char)(0x40 | count);
                out[pos++] = tiles[0];
            } else {
                count = 1;
                while (count < remaining && count < MAX_RUN &&
                       !starts_run(tiles + count, remaining - count))
                    ++count;
                out[pos++] = (unsigned char)count;
                memcpy(out + pos, tiles, count);
                pos += count;
            }
            x += count;
        }
        nametable += row_sz;
        nametable_sz -= row_sz;
        vram_address += ROW_STRIDE;
    }
    if (zero_terminate)
        out[pos++] = 0;
    *out_sz = pos;
    return 1;
}

int main(int argc, char **argv)
{
    /* Read one extra byte to detect oversized input. */
    unsigned char nametable[MAX_TILES + 1];
    /* At worst each tile needs its own three-byte header, plus a final zero. */
    unsigned char out[4 * MAX_TILES + 1];
    size_t out_sz;
    size_t width = ROW_STRIDE;
    size_t vram_address = 0x2000;
    int verbose = 0;
    int zero_terminate = 0;
    const char *input_filename = NULL;
    const char *output_filename = "packnam.dat";

    for (int i = 1; i < argc; ++i) {
        const char *p = argv[i];
        if (!strncmp("--width=", p, 8)) {
            width = parse_number("width", p + 8, 1, MAX_TILES);
        } else if (!strncmp("--vram-address=", p, 15)) {
            vram_address = parse_number("VRAM address", p + 15, 0, MAX_ADDRESS);
        } else if (!strncmp("--output=", p, 9)) {
            output_filename = p + 9;
        } else if (!strcmp("--zero-terminate", p)) {
            zero_terminate = 1;
        } else if (!strcmp("--verbose", p)) {
            verbose = 1;
        } else if (!strcmp("--help", p)) {
            help();
        } else if (!strcmp("--usage", p)) {
            usage();
        } else if (!strcmp("--version", p)) {
            version();
        } else if (!strncmp("--", p, 2)) {
            fprintf(stderr, "packnam: unrecognized option `%s'\n"
                    "Try `packnam --help' or `packnam --usage' for more information.\n", p);
            return EXIT_FAILURE;
        } else if (input_filename) {
            fprintf(stderr, "packnam: expected a single input file\n");
            return EXIT_FAILURE;
        } else {
            input_filename = p;
        }
    }

    if (!input_filename) {
        fprintf(stderr, "packnam: no filename given\n"
                "Try `packnam --help' or `packnam --usage' for more information.\n");
        return EXIT_FAILURE;
    }

    if (verbose)
        printf("reading `%s'\n", input_filename);
    FILE *fp = fopen(input_filename, "rb");
    if (!fp) {
        fprintf(stderr, "packnam: failed to open `%s' for reading\n", input_filename);
        return EXIT_FAILURE;
    }
    size_t nametable_sz = fread(nametable, 1, sizeof nametable, fp);
    int read_error = ferror(fp);
    if (fclose(fp) != 0 || read_error) {
        fprintf(stderr, "packnam: failed to read `%s'\n", input_filename);
        return EXIT_FAILURE;
    }
    if (nametable_sz > MAX_TILES) {
        fprintf(stderr, "packnam: input exceeds %d bytes\n", MAX_TILES);
        return EXIT_FAILURE;
    }

    if (verbose)
        printf("processing\n");
    if (!pack_nametable(nametable, nametable_sz, width, vram_address,
                        zero_terminate, out, &out_sz)) {
        fprintf(stderr, "packnam: nametable exceeds the 16-bit VRAM address range\n");
        return EXIT_FAILURE;
    }

    if (verbose)
        printf("writing data to `%s'\n", output_filename);
    fp = fopen(output_filename, "wb");
    if (!fp) {
        fprintf(stderr, "packnam: failed to open `%s' for writing\n", output_filename);
        return EXIT_FAILURE;
    }
    size_t written = fwrite(out, 1, out_sz, fp);
    if (fclose(fp) != 0 || written != out_sz) {
        fprintf(stderr, "packnam: failed to write `%s'\n", output_filename);
        return EXIT_FAILURE;
    }

    if (verbose) {
        if (nametable_sz)
            printf("compressed size: %zu%%\n", out_sz * 100 / nametable_sz);
        else
            printf("compressed size: %zu B (empty input)\n", out_sz);
    }
    return 0;
}
