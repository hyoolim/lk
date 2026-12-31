#include "deflate.h"
#include <stdlib.h>
#include <string.h>

enum {
    WINDOW = 32768,        // How far back a match can be
    MIN_MATCH = 3,         // How long it is
    MAX_MATCH = 258,       //
    HASH_BITS = 15,        //
    MAX_TRIES = 128,       // Places with the same start to look at for a longer match
    GOOD_MATCH = 64,       // Long enough to take without looking at the next place
    BLOCK_SYMBOLS = 32768, // Texts and matches with the same codes
    LITERAL_CODES = 288,   // Bytes, the end of a block, and lengths
    DISTANCE_CODES = 32,
    LENGTH_CODES = 19, // For the lengths of the codes themselves
    MAX_CODE = 15,
    END = 256,
    TABLE_BITS = 10, // Codes up to this long are found at once
    MAX_STORED = 65535
};

// What the codes stand for, from the RFC
static const uint16_t length_base[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t length_extra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                       2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t distance_base[] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                         33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                         1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t distance_extra[] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                         6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
static const uint8_t length_order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

#pragma region buffer
static bool reserve(struct deflate_buffer *self, size_t size) {
    if (self->is_full)
        return false;

    if (self->capacity - self->size >= size)
        return true;

    size_t capacity = self->capacity == 0 ? 256 : self->capacity;

    while (capacity - self->size < size)
        capacity = capacity > SIZE_MAX / 2 ? self->size + size : capacity * 2;

    uint8_t *data = realloc(self->data, capacity);

    if (data == NULL) {
        deflate_free(self);
        self->is_full = true;
        return false;
    }

    self->data = data;
    self->capacity = capacity;
    return true;
}

void deflate_add(struct deflate_buffer *self, const void *data, size_t size) {
    if (size == 0 || !reserve(self, size))
        return;

    memcpy(self->data + self->size, data, size);
    self->size += size;
}

void deflate_free(struct deflate_buffer *self) {
    free(self->data);
    *self = (struct deflate_buffer){.is_full = self->is_full};
}
#pragma endregion

uint32_t deflate_crc(uint32_t crc, const uint8_t *data, size_t size) {
    // One half of a byte at a time, so the table is small enough to be here
    static const uint32_t table[] = {0x00000000,
                                     0x1db71064,
                                     0x3b6e20c8,
                                     0x26d930ac,
                                     0x76dc4190,
                                     0x6b6b51f4,
                                     0x4db26158,
                                     0x5005713c,
                                     0xedb88320,
                                     0xf00f9344,
                                     0xd6d6a3e8,
                                     0xcb61b38c,
                                     0x9b64c2b0,
                                     0x86d3d2d4,
                                     0xa00ae278,
                                     0xbdbdf21c};

    crc = ~crc;

    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }

    return ~crc;
}

#pragma region codes
// Gives each symbol its code from how long the codes are. They're the wrong way around, since that's how they're
// written
static void make_codes(const uint8_t *lengths, int count, uint16_t *codes) {
    int counts[MAX_CODE + 1] = {0}, next[MAX_CODE + 1] = {0};

    for (int i = 0; i < count; i++)
        counts[lengths[i]]++;

    counts[0] = 0;

    for (int i = 1, code = 0; i <= MAX_CODE; i++) {
        code = (code + counts[i - 1]) << 1;
        next[i] = code;
    }

    for (int i = 0; i < count; i++) {
        int code = lengths[i] > 0 ? next[lengths[i]]++ : 0, reversed = 0;

        for (int bit = 0; bit < lengths[i]; bit++)
            reversed |= ((code >> bit) & 1) << (lengths[i] - 1 - bit);

        codes[i] = (uint16_t)reversed;
    }
}

static void use_fixed_lengths(uint8_t *literals, uint8_t *distances) {
    for (int i = 0; i < LITERAL_CODES; i++)
        literals[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;

    memset(distances, 5, DISTANCE_CODES);
}
#pragma endregion

#pragma region writing
struct writer {
    struct deflate_buffer *out;
    uint64_t bits; // That don't fill a byte yet
    int count;
};

// Matches have a distance, and the length instead of a byte
struct symbol {
    uint16_t value;
    uint16_t distance;
};

struct block {
    struct symbol symbols[BLOCK_SYMBOLS];
    int count;
    uint32_t literal_uses[LITERAL_CODES];
    uint32_t distance_uses[DISTANCE_CODES];
    int32_t heads[1 << HASH_BITS]; // The last place where three bytes with this hash were, or -1
    int32_t previous[WINDOW];      // The one before each place
};

static void put(struct writer *self, uint32_t value, int count) {
    self->bits |= (uint64_t)value << self->count;
    self->count += count;

    while (self->count >= 8) {
        uint8_t byte = (uint8_t)self->bits;

        deflate_add(self->out, &byte, 1);
        self->bits >>= 8;
        self->count -= 8;
    }
}

static void fill_byte(struct writer *self) {
    if (self->count > 0)
        put(self, 0, 8 - self->count);
}

static int find_code(const uint16_t *bases, int count, int value) {
    int low = 0, high = count - 1;

    while (low < high) {
        int middle = (low + high + 1) / 2;

        if (bases[middle] <= value)
            low = middle;

        else
            high = middle - 1;
    }

    return low;
}

static int find_length_code(int length) {
    return find_code(length_base, 29, length);
}

static int find_distance_code(int distance) {
    return find_code(distance_base, 30, distance);
}

struct leaf {
    uint32_t uses;
    int symbol;
};

static int compare_leaves(const void *a, const void *b) {
    const struct leaf *x = a, *y = b;
    return x->uses != y->uses ? (x->uses > y->uses) - (x->uses < y->uses) : x->symbol - y->symbol;
}

// Huffman's way: puts the two that are used the least together until there's only one left. What's used often gets a
// short code then
static void make_lengths(const uint32_t *uses, int count, int most, uint8_t *lengths) {
    struct leaf leaves[LITERAL_CODES];
    int leaf_count = 0;

    memset(lengths, 0, (size_t)count);

    for (int i = 0; i < count; i++)
        if (uses[i] > 0)
            leaves[leaf_count++] = (struct leaf){uses[i], i};

    // Some programs can't read less than two codes
    for (int i = 0; leaf_count < 2; i++)
        if (uses[i] == 0)
            leaves[leaf_count++] = (struct leaf){1, i};

    for (;;) {
        // Nodes come after the leaves, in the order in which they're made. That's also from small to big
        uint32_t sums[LITERAL_CODES];
        int parents[2 * LITERAL_CODES], depths[2 * LITERAL_CODES];
        int leaf = 0, node = 0, deepest = 0;

        qsort(leaves, (size_t)leaf_count, sizeof(struct leaf), compare_leaves);

        for (int made = 0; made < leaf_count - 1; made++) {
            sums[made] = 0;

            for (int i = 0; i < 2; i++) {
                bool is_leaf = leaf < leaf_count && (node == made || leaves[leaf].uses <= sums[node]);

                sums[made] += is_leaf ? leaves[leaf].uses : sums[node];
                parents[is_leaf ? leaf++ : leaf_count + node++] = made;
            }
        }

        depths[2 * leaf_count - 2] = 0;

        for (int i = 2 * leaf_count - 3; i >= 0; i--) {
            depths[i] = depths[leaf_count + parents[i]] + 1;
            deepest = depths[i] > deepest ? depths[i] : deepest;
        }

        if (deepest <= most) {
            for (int i = 0; i < leaf_count; i++)
                lengths[leaves[i].symbol] = (uint8_t)depths[i];

            return;
        }

        // Too deep, so all of them get closer to each other
        for (int i = 0; i < leaf_count; i++)
            leaves[i].uses = leaves[i].uses / 2 + 1;
    }
}

// The lengths of the codes are written with codes too, and those that repeat only once
struct lengths_writer {
    uint8_t symbols[LITERAL_CODES + DISTANCE_CODES];
    uint8_t extra[LITERAL_CODES + DISTANCE_CODES];
    int count;
    int literal_count;
    int distance_count;
    int order_count;
    uint8_t lengths[LENGTH_CODES];
};

static int get_repeat_bits(int symbol) {
    return symbol == 16 ? 2 : symbol == 17 ? 3 : symbol == 18 ? 7 : 0;
}

// Returns how many bits all of that takes
static size_t plan_lengths(struct lengths_writer *self, const uint8_t *literals, const uint8_t *distances) {
    uint8_t all[LITERAL_CODES + DISTANCE_CODES];
    uint32_t uses[LENGTH_CODES] = {0};

    self->literal_count = LITERAL_CODES - 2;
    self->distance_count = DISTANCE_CODES - 2;
    self->count = 0;

    while (self->literal_count > 257 && literals[self->literal_count - 1] == 0)
        self->literal_count--;

    while (self->distance_count > 1 && distances[self->distance_count - 1] == 0)
        self->distance_count--;

    int count = self->literal_count + self->distance_count;

    memcpy(all, literals, (size_t)self->literal_count);
    memcpy(all + self->literal_count, distances, (size_t)self->distance_count);

    for (int i = 0; i < count;) {
        int same = 1;

        while (i + same < count && all[i + same] == all[i])
            same++;

        int symbol = all[i], extra = 0, taken = 1;

        if (all[i] == 0 && same >= 3) {
            taken = same > 138 ? 138 : same;
            symbol = taken > 10 ? 18 : 17;
            extra = taken - (taken > 10 ? 11 : 3);

        } else if (i > 0 && all[i] == all[i - 1] && same >= 3) {
            taken = same > 6 ? 6 : same;
            symbol = 16;
            extra = taken - 3;
        }

        self->symbols[self->count] = (uint8_t)symbol;
        self->extra[self->count++] = (uint8_t)extra;
        uses[symbol]++;
        i += taken;
    }

    make_lengths(uses, LENGTH_CODES, 7, self->lengths);
    self->order_count = LENGTH_CODES;

    while (self->order_count > 4 && self->lengths[length_order[self->order_count - 1]] == 0)
        self->order_count--;

    size_t bits = 14 + 3 * (size_t)self->order_count;

    for (int i = 0; i < LENGTH_CODES; i++)
        bits += uses[i] * (size_t)(self->lengths[i] + get_repeat_bits(i));

    return bits;
}

static void write_lengths(struct writer *out, const struct lengths_writer *self) {
    uint16_t codes[LENGTH_CODES];

    make_codes(self->lengths, LENGTH_CODES, codes);
    put(out, (uint32_t)self->literal_count - 257, 5);
    put(out, (uint32_t)self->distance_count - 1, 5);
    put(out, (uint32_t)self->order_count - 4, 4);

    for (int i = 0; i < self->order_count; i++)
        put(out, self->lengths[length_order[i]], 3);

    for (int i = 0; i < self->count; i++) {
        put(out, codes[self->symbols[i]], self->lengths[self->symbols[i]]);
        put(out, self->extra[i], get_repeat_bits(self->symbols[i]));
    }
}

static size_t count_bits(const struct block *block, const uint8_t *literals, const uint8_t *distances) {
    size_t bits = 0;

    for (int i = 0; i < LITERAL_CODES; i++)
        bits += block->literal_uses[i] * (size_t)(literals[i] + (i > END && i < 286 ? length_extra[i - 257] : 0));

    for (int i = 0; i < 30; i++)
        bits += block->distance_uses[i] * (size_t)(distances[i] + distance_extra[i]);

    return bits;
}

static void write_stored(struct writer *out, const uint8_t *in, size_t size, bool is_last) {
    do {
        size_t part = size > MAX_STORED ? MAX_STORED : size;
        uint8_t head[] = {(uint8_t)part, (uint8_t)(part >> 8), (uint8_t)~part, (uint8_t)(~part >> 8)};

        put(out, is_last && part == size, 1);
        put(out, 0, 2);
        fill_byte(out);
        deflate_add(out->out, head, 4);
        deflate_add(out->out, in, part);
        in += part;
        size -= part;
    } while (size > 0);
}

// Takes whatever is the shortest: codes that fit this block, the ones that are always the same, or the bytes as they
// are
static void write_block(struct writer *out, struct block *block, const uint8_t *in, size_t size, bool is_last) {
    uint8_t literals[LITERAL_CODES], distances[DISTANCE_CODES];
    uint8_t fixed_literals[LITERAL_CODES], fixed_distances[DISTANCE_CODES];
    uint16_t literal_codes[LITERAL_CODES], distance_codes[DISTANCE_CODES];
    struct lengths_writer lengths;

    block->literal_uses[END]++;
    make_lengths(block->literal_uses, 286, MAX_CODE, literals);
    memset(literals + 286, 0, 2);
    make_lengths(block->distance_uses, 30, MAX_CODE, distances);
    memset(distances + 30, 0, 2);
    use_fixed_lengths(fixed_literals, fixed_distances);

    size_t bits = plan_lengths(&lengths, literals, distances) + count_bits(block, literals, distances);
    size_t fixed_bits = count_bits(block, fixed_literals, fixed_distances);
    bool is_fixed = fixed_bits <= bits;

    if (size * 8 + 32 * (size / MAX_STORED + 1) <= (is_fixed ? fixed_bits : bits)) {
        write_stored(out, in, size, is_last);

    } else {
        const uint8_t *literal_lengths = is_fixed ? fixed_literals : literals;
        const uint8_t *distance_lengths = is_fixed ? fixed_distances : distances;

        put(out, is_last, 1);
        put(out, is_fixed ? 1 : 2, 2);

        if (!is_fixed)
            write_lengths(out, &lengths);

        make_codes(literal_lengths, LITERAL_CODES, literal_codes);
        make_codes(distance_lengths, DISTANCE_CODES, distance_codes);

        for (int i = 0; i < block->count; i++) {
            int value = block->symbols[i].value, distance = block->symbols[i].distance;

            if (distance == 0) {
                put(out, literal_codes[value], literal_lengths[value]);
                continue;
            }

            int code = find_length_code(value);

            put(out, literal_codes[257 + code], literal_lengths[257 + code]);
            put(out, (uint32_t)(value - length_base[code]), length_extra[code]);
            code = find_distance_code(distance);
            put(out, distance_codes[code], distance_lengths[code]);
            put(out, (uint32_t)(distance - distance_base[code]), distance_extra[code]);
        }

        put(out, literal_codes[END], literal_lengths[END]);
    }

    block->count = 0;
    memset(block->literal_uses, 0, sizeof(block->literal_uses));
    memset(block->distance_uses, 0, sizeof(block->distance_uses));
}

static uint32_t get_hash(const uint8_t *in) {
    return ((uint32_t)in[0] << 16 | (uint32_t)in[1] << 8 | in[2]) * 0x9e3779b1u >> (32 - HASH_BITS);
}

// Returns how long the longest match is, or 0
static int find_match(const struct block *self, const uint8_t *in, size_t at, size_t size, int *distance) {
    int most = size - at > MAX_MATCH ? MAX_MATCH : (int)(size - at), best = MIN_MATCH - 1;

    if (most < MIN_MATCH)
        return 0;

    int32_t place = self->heads[get_hash(in + at)];

    for (int tries = 0; place >= 0 && at - (size_t)place <= WINDOW && tries < MAX_TRIES; tries++) {
        const uint8_t *a = in + at, *b = in + place;

        if (b[best] == a[best] && b[0] == a[0]) {
            int length = 0;

            while (length < most && a[length] == b[length])
                length++;

            if (length > best) {
                best = length;
                *distance = (int)(at - (size_t)place);

                if (length == most)
                    break;
            }
        }

        int32_t next = self->previous[place % WINDOW];

        // This was written over since
        if (next >= place)
            break;

        place = next;
    }

    return best < MIN_MATCH ? 0 : best;
}

static void remember(struct block *self, const uint8_t *in, size_t at, size_t size) {
    if (size - at < MIN_MATCH)
        return;

    uint32_t hash = get_hash(in + at);

    self->previous[at % WINDOW] = self->heads[hash];
    self->heads[hash] = (int32_t)at;
}

void deflate_write(struct deflate_buffer *out, const uint8_t *in, size_t size) {
    struct writer writer = {.out = out};
    struct block *block = calloc(1, sizeof(struct block));

    // Places have to fit into an int32_t. Strings aren't bigger
    if (block == NULL || size > INT32_MAX) {
        free(block);
        deflate_free(out);
        out->is_full = true;
        return;
    }

    memset(block->heads, 0xff, sizeof(block->heads));
    size_t start = 0, at = 0;
    int length = 0, distance = 0;
    bool is_known = false; // The match here was already looked for

    while (at < size) {
        if (!is_known)
            length = find_match(block, in, at, size, &distance);

        is_known = false;
        remember(block, in, at, size);

        // A longer one at the next place is better
        if (length > 0 && length < GOOD_MATCH && at + 1 < size) {
            int next_distance = 0, next = find_match(block, in, at + 1, size, &next_distance);

            if (next > length) {
                length = 0;
                is_known = true;
            }

            if (is_known) {
                block->symbols[block->count++] = (struct symbol){in[at], 0};
                block->literal_uses[in[at]]++;
                at++;
                length = next;
                distance = next_distance;

                if (block->count == BLOCK_SYMBOLS) {
                    write_block(&writer, block, in + start, at - start, false);
                    start = at;
                }

                continue;
            }
        }

        if (length > 0) {
            block->symbols[block->count++] = (struct symbol){(uint16_t)length, (uint16_t)distance};
            block->literal_uses[257 + find_length_code(length)]++;
            block->distance_uses[find_distance_code(distance)]++;

            for (int i = 1; i < length; i++)
                remember(block, in, at + (size_t)i, size);

            at += (size_t)length;

        } else {
            block->symbols[block->count++] = (struct symbol){in[at], 0};
            block->literal_uses[in[at]]++;
            at++;
        }

        if (block->count == BLOCK_SYMBOLS && at < size) {
            write_block(&writer, block, in + start, at - start, false);
            start = at;
        }
    }

    write_block(&writer, block, in + start, size - start, true);
    fill_byte(&writer);
    free(block);
}
#pragma endregion

#pragma region reading
struct reader {
    const uint8_t *in;
    size_t size;
    size_t at;
    uint64_t bits;
    int count;
};

struct decoder {
    uint16_t table[1 << TABLE_BITS]; // For the next bits, the symbol * 16 + how long its code is, or 0
    int counts[MAX_CODE + 1];        // Codes of each length
    uint16_t symbols[LITERAL_CODES]; // In the order of their codes
};

static void refill(struct reader *self) {
    while (self->count <= 56 && self->at < self->size) {
        self->bits |= (uint64_t)self->in[self->at++] << self->count;
        self->count += 8;
    }
}

// Returns -1 at the end
static int take(struct reader *self, int count) {
    refill(self);

    if (self->count < count)
        return -1;

    int result = (int)(self->bits & ((1u << count) - 1));

    self->bits >>= count;
    self->count -= count;
    return result;
}

// Returns false if the codes make no sense together. A single one of length 1 is fine if there are no others
static bool make_decoder(struct decoder *self, const uint8_t *lengths, int count) {
    int starts[MAX_CODE + 2] = {0}, left = 1, used = 0;
    uint16_t codes[LITERAL_CODES];

    memset(self->table, 0, sizeof(self->table));
    memset(self->counts, 0, sizeof(self->counts));

    for (int i = 0; i < count; i++)
        self->counts[lengths[i]]++;

    self->counts[0] = 0;

    for (int i = 1; i <= MAX_CODE; i++) {
        left = left * 2 - self->counts[i];
        used += self->counts[i];
        starts[i + 1] = starts[i] + self->counts[i];

        if (left < 0)
            return false;
    }

    if (left > 0 && !(used == 0 || (used == 1 && self->counts[1] == 1)))
        return false;

    make_codes(lengths, count, codes);

    for (int i = 0; i < count; i++) {
        if (lengths[i] == 0)
            continue;

        self->symbols[starts[lengths[i]]++] = (uint16_t)i;

        for (int bits = codes[i]; lengths[i] <= TABLE_BITS && bits < 1 << TABLE_BITS; bits += 1 << lengths[i])
            self->table[bits] = (uint16_t)(i * 16 + lengths[i]);
    }

    return true;
}

// Returns the symbol, -1 at the end and -2 if there's no such code
static int decode(struct reader *self, const struct decoder *decoder) {
    refill(self);
    int entry = decoder->table[self->bits & ((1 << TABLE_BITS) - 1)];

    if (entry != 0) {
        if ((entry & 15) > self->count)
            return -1;

        self->bits >>= entry & 15;
        self->count -= entry & 15;
        return entry >> 4;
    }

    int code = 0, first = 0, index = 0;

    for (int length = 1; length <= MAX_CODE; length++) {
        if (length > self->count)
            return -1;

        code |= (int)(self->bits >> (length - 1)) & 1;

        if (code - first < decoder->counts[length]) {
            self->bits >>= length;
            self->count -= length;
            return decoder->symbols[index + code - first];
        }

        index += decoder->counts[length];
        first = (first + decoder->counts[length]) * 2;
        code *= 2;
    }

    return -2;
}

static enum deflate_result read_lengths(struct reader *self, struct decoder *literals, struct decoder *distances) {
    uint8_t lengths[LITERAL_CODES + DISTANCE_CODES] = {0};
    int literal_count = take(self, 5), distance_count = take(self, 5), order_count = take(self, 4);

    if (order_count < 0)
        return DEFLATE_ENDS_EARLY;

    literal_count += 257;
    distance_count += 1;

    if (literal_count > 286 || distance_count > 30)
        return DEFLATE_BROKEN;

    for (int i = 0; i < order_count + 4; i++) {
        int length = take(self, 3);

        if (length < 0)
            return DEFLATE_ENDS_EARLY;

        lengths[length_order[i]] = (uint8_t)length;
    }

    // The table for these is only needed until the others are known
    if (!make_decoder(literals, lengths, LENGTH_CODES))
        return DEFLATE_BROKEN;

    memset(lengths, 0, sizeof(lengths));

    for (int i = 0; i < literal_count + distance_count;) {
        int symbol = decode(self, literals);

        if (symbol < 0)
            return symbol == -1 ? DEFLATE_ENDS_EARLY : DEFLATE_BROKEN;

        if (symbol < 16) {
            lengths[i++] = (uint8_t)symbol;
            continue;
        }

        int extra = take(self, get_repeat_bits(symbol));

        if (extra < 0)
            return DEFLATE_ENDS_EARLY;

        int count = extra + (symbol == 18 ? 11 : 3);

        if ((symbol == 16 && i == 0) || i + count > literal_count + distance_count)
            return DEFLATE_BROKEN;

        for (uint8_t length = symbol == 16 ? lengths[i - 1] : 0; count > 0; count--)
            lengths[i++] = length;
    }

    if (lengths[END] == 0 || !make_decoder(literals, lengths, literal_count) ||
        !make_decoder(distances, lengths + literal_count, distance_count))
        return DEFLATE_BROKEN;

    return DEFLATE_FINE;
}

static enum deflate_result read_codes(struct reader *self,
                                      struct deflate_buffer *out,
                                      size_t most,
                                      const struct decoder *literals,
                                      const struct decoder *distances) {
    for (;;) {
        int symbol = decode(self, literals);

        if (symbol < 0)
            return symbol == -1 ? DEFLATE_ENDS_EARLY : DEFLATE_BROKEN;

        if (symbol == END)
            return DEFLATE_FINE;

        if (symbol < END) {
            if (out->size >= most)
                return DEFLATE_TOO_BIG;

            uint8_t byte = (uint8_t)symbol;

            deflate_add(out, &byte, 1);
            continue;
        }

        if (symbol > 285)
            return DEFLATE_BROKEN;

        int extra = take(self, length_extra[symbol - 257]);

        if (extra < 0)
            return DEFLATE_ENDS_EARLY;

        size_t length = length_base[symbol - 257] + (size_t)extra;
        int code = decode(self, distances);

        if (code < 0 || code > 29)
            return code == -1 ? DEFLATE_ENDS_EARLY : DEFLATE_BROKEN;

        extra = take(self, distance_extra[code]);

        if (extra < 0)
            return DEFLATE_ENDS_EARLY;

        size_t distance = distance_base[code] + (size_t)extra;

        if (most - out->size < length)
            return DEFLATE_TOO_BIG;

        if (!reserve(out, length))
            return DEFLATE_TOO_BIG;

        if (distance > out->size)
            return DEFLATE_BROKEN;

        // The two can overlap, which repeats what's there
        for (uint8_t *to = out->data + out->size, *end = to + length; to < end; to++)
            *to = to[-(ptrdiff_t)distance];

        out->size += length;
    }
}

static enum deflate_result read_stored(struct reader *self, struct deflate_buffer *out, size_t most) {
    take(self, self->count % 8);
    int size = take(self, 16), check = take(self, 16);

    if (check < 0)
        return DEFLATE_ENDS_EARLY;

    if (size != (check ^ 0xffff))
        return DEFLATE_BROKEN;

    // Gives back the bytes that were taken in advance
    self->at -= (size_t)self->count / 8;
    self->bits = 0;
    self->count = 0;

    if (self->size - self->at < (size_t)size)
        return DEFLATE_ENDS_EARLY;

    if (most - out->size < (size_t)size)
        return DEFLATE_TOO_BIG;

    deflate_add(out, self->in + self->at, (size_t)size);
    self->at += (size_t)size;
    return DEFLATE_FINE;
}

enum deflate_result
deflate_read(struct deflate_buffer *out, const uint8_t *in, size_t size, size_t most, size_t *taken) {
    struct reader reader = {.in = in, .size = size};
    struct decoder *decoders = malloc(2 * sizeof(struct decoder));
    enum deflate_result result = decoders == NULL ? DEFLATE_TOO_BIG : DEFLATE_FINE;
    bool is_last = false;

    out->is_full = out->is_full || decoders == NULL;

    // How far back a match can go is counted from what's there already
    struct deflate_buffer own = {0};

    while (result == DEFLATE_FINE && !is_last) {
        int last = take(&reader, 1), kind = take(&reader, 2);

        is_last = last == 1;

        if (kind < 0) {
            result = DEFLATE_ENDS_EARLY;

        } else if (kind == 0) {
            result = read_stored(&reader, &own, most);

        } else if (kind == 3) {
            result = DEFLATE_BROKEN;

        } else {
            if (kind == 1) {
                uint8_t literals[LITERAL_CODES], distances[DISTANCE_CODES];

                use_fixed_lengths(literals, distances);
                make_decoder(&decoders[0], literals, LITERAL_CODES);
                make_decoder(&decoders[1], distances, DISTANCE_CODES);

            } else {
                result = read_lengths(&reader, &decoders[0], &decoders[1]);
            }

            if (result == DEFLATE_FINE)
                result = read_codes(&reader, &own, most, &decoders[0], &decoders[1]);
        }

        if (own.is_full)
            result = DEFLATE_TOO_BIG;
    }

    free(decoders);
    out->is_full = out->is_full || own.is_full;
    *taken = reader.at - (size_t)reader.count / 8;

    if (out->size == 0 && !out->is_full) {
        deflate_free(out);
        *out = own;
        return result;
    }

    deflate_add(out, own.data, own.size);
    deflate_free(&own);
    return result;
}
#pragma endregion
