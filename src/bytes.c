// Numbers in bytes, as in the messages of databases and queues. The words for them are in stdlib/bytes.madi
#include "lib.h"
#include "rt/text.h"
#include <float.h>
#include <string.h>

#define BYTES(v) ((const uint8_t *)MADI_SEQ_DATA(v)->first)
#define SIZE(v) ((size_t)VEC_COUNT(MADI_SEQ_DATA(v)))

_Static_assert(sizeof(double) == 8 && sizeof(float) == 4 && DBL_MANT_DIG == 53, "Numbers are in IEEE 754");

static noreturn void raise_end(madi_vm_t *vm) {
    madi_vm_raise_cstr(vm, "The data ends too early");
}

static size_t get_size(madi_vm_t *vm, madi_obj_t *v) {
    int size = MADI_NUM_TO_INDEX(v);

    if (size < 1 || size > 8)
        madi_vm_raise_cstr(vm, "A number has from 1 to 8 bytes");

    return (size_t)size;
}

// The bytes from a position on, with the first one being the biggest unless it's little
static uint64_t read_bytes(madi_vm_t *vm, madi_obj_t *from, madi_obj_t *start, size_t size, bool is_little) {
    int at = MADI_NUM_TO_INDEX(start);

    if (at < 0 || (size_t)at > SIZE(from) || size > SIZE(from) - (size_t)at)
        raise_end(vm);

    const uint8_t *first = BYTES(from) + at;
    uint64_t result = 0;

    for (size_t i = 0; i < size; i++)
        result = result << 8 | first[is_little ? size - 1 - i : i];

    return result;
}

static madi_str_t *write_bytes(madi_vm_t *vm, uint64_t value, size_t size, bool is_little) {
    uint8_t bytes[8];

    for (size_t i = 0; i < size; i++)
        bytes[is_little ? i : size - 1 - i] = (uint8_t)(value >> 8 * i);

    return madi_str_new_from_data(vm, bytes, (int)size);
}

// Position, size, whether the first byte is the smallest, and whether it can be below 0. With 8 bytes it always can
static void number_str(madi_obj_t *self, madi_scope_t *local) {
    size_t size = get_size(MADI_VM, MADI_ARG(1));
    uint64_t bits = read_bytes(MADI_VM, self, MADI_ARG(0), size, MADI_ARG(2) == MADI_VM->t_true);

    if (MADI_ARG(3) == MADI_VM->t_true && size < 8 && bits >> (8 * size - 1) != 0)
        bits |= UINT64_MAX << 8 * size;

    int64_t result;

    memcpy(&result, &bits, sizeof(result));
    MADI_RETURN(madi_num_new_from_int(MADI_VM, result));
}

static void float_str(madi_obj_t *self, madi_scope_t *local) {
    size_t size = MADI_NUM_TO_INDEX(MADI_ARG(1)) == 4 ? 4 : 8;
    uint64_t bits = read_bytes(MADI_VM, self, MADI_ARG(0), size, MADI_ARG(2) == MADI_VM->t_true);
    double result;

    if (size == 4) {
        uint32_t half = (uint32_t)bits;
        float small;

        memcpy(&small, &half, sizeof(small));
        result = small;

    } else {
        memcpy(&result, &bits, sizeof(result));
    }

    MADI_RETURN(madi_num_new_from_double(MADI_VM, result));
}

// Value, size, and whether the first byte is the smallest
static void from_number_str(madi_obj_t *self, madi_scope_t *local) {
    int64_t value = MADI_NUM(MADI_ARG(0))->data.i;
    size_t size = get_size(MADI_VM, MADI_ARG(1));

    if (size < 8 && (value >= INT64_C(1) << 8 * size || value < -(INT64_C(1) << (8 * size - 1))))
        madi_vm_raise_cstr(MADI_VM, "%s doesn't fit in so many bytes", madi_check_describe(MADI_ARG(0)));

    MADI_RETURN(write_bytes(MADI_VM, (uint64_t)value, size, MADI_ARG(2) == MADI_VM->t_true));
}

static void from_float_str(madi_obj_t *self, madi_scope_t *local) {
    double value = MADI_NUM_TO_DOUBLE(MADI_ARG(0));
    size_t size = MADI_NUM_TO_INDEX(MADI_ARG(1)) == 4 ? 4 : 8;
    uint64_t bits;

    if (size == 4) {
        // What's bigger than any of them has no value in C
        if (value > FLT_MAX || value < -FLT_MAX) {
            if (value - value == 0)
                madi_vm_raise_cstr(MADI_VM, "%s doesn't fit in so many bytes", madi_check_describe(MADI_ARG(0)));
        }

        float small = (float)value;
        uint32_t half;

        memcpy(&half, &small, sizeof(half));
        bits = half;

    } else {
        memcpy(&bits, &value, sizeof(bits));
    }

    MADI_RETURN(write_bytes(MADI_VM, bits, size, MADI_ARG(2) == MADI_VM->t_true));
}

// Where a text is, counted in bytes, or Nil
static void find_bytes_str_num(madi_obj_t *self, madi_scope_t *local) {
    int from = MADI_NUM_TO_INDEX(MADI_ARG(1));
    int at = from < 0 || (size_t)from > SIZE(self)
                 ? -1
                 : vec_find_vec(MADI_SEQ_DATA(self), MADI_SEQ_DATA(MADI_ARG(0)), from);

    MADI_RETURN(at < 0 ? MADI_NIL : MADI_OBJ(madi_num_new_from_int(MADI_VM, at)));
}

// UTF-16, where the smaller byte comes first. A byte that isn't part of a character is an error, since it has no place
static void to_utf16_str(madi_obj_t *self, madi_scope_t *local) {
    const uint8_t *at = BYTES(self), *end = at + SIZE(self);
    madi_str_t *result = madi_str_new(MADI_VM);

    while (at < end) {
        uint32_t c;

        if (text_char_size(at, end) == 0)
            madi_vm_raise_cstr(MADI_VM, "This has bytes that aren't text");

        at += text_read(at, end, &c);

        uint32_t units[] = {c, 0};

        if (c > 0xffff) {
            units[0] = 0xd800 + ((c - 0x10000) >> 10);
            units[1] = 0xdc00 + ((c - 0x10000) & 0x3ff);
        }

        for (int i = 0; i < (c > 0xffff ? 2 : 1); i++) {
            vec_str_push(MADI_SEQ_DATA(result), units[i] & 0xff);
            vec_str_push(MADI_SEQ_DATA(result), units[i] >> 8);
        }
    }

    MADI_RETURN(result);
}

// Half of a character becomes the sign for what can't be read
static void from_utf16_str(madi_obj_t *self, madi_scope_t *local) {
    const uint8_t *bytes = BYTES(MADI_ARG(0));
    size_t count = SIZE(MADI_ARG(0)) / 2;
    madi_str_t *result = madi_str_new(MADI_VM);

    for (size_t i = 0; i < count; i++) {
        uint32_t c = (uint32_t)bytes[2 * i] | (uint32_t)bytes[2 * i + 1] << 8;

        if (c >= 0xd800 && c < 0xe000) {
            uint32_t next = i + 1 < count ? (uint32_t)bytes[2 * i + 2] | (uint32_t)bytes[2 * i + 3] << 8 : 0;

            if (c < 0xdc00 && next >= 0xdc00 && next < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (next - 0xdc00);
                i++;

            } else {
                c = 0xfffd;
            }
        }

        text_push(MADI_SEQ_DATA(result), c);
    }

    MADI_RETURN(result);
}

// The checksum of Kafka, which is CRC-32C
static void crc32c_str(madi_obj_t *self, madi_scope_t *local) {
    (void)local;

    uint32_t table[256], crc = UINT32_MAX;

    for (uint32_t i = 0; i < 256; i++) {
        uint32_t value = i;

        for (int bit = 0; bit < 8; bit++)
            value = value & 1 ? value >> 1 ^ 0x82f63b78u : value >> 1;

        table[i] = value;
    }

    for (size_t i = 0; i < SIZE(self); i++)
        crc = crc >> 8 ^ table[(crc ^ BYTES(self)[i]) & 0xff];

    MADI_RETURN(madi_num_new_from_int(MADI_VM, crc ^ UINT32_MAX));
}

// One bit after the other, as SCRAM and MySQL hide a password
static void xor_str_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *other = MADI_ARG(0);

    if (SIZE(self) != SIZE(other))
        madi_vm_raise_cstr(MADI_VM, "Both need as many bytes");

    madi_str_t *result = madi_str_new(MADI_VM);

    for (size_t i = 0; i < SIZE(self); i++)
        vec_str_push(MADI_SEQ_DATA(result), (uint8_t)(BYTES(self)[i] ^ BYTES(other)[i]));

    MADI_RETURN(result);
}

// A whole number as text, as databases write it
static madi_obj_t *read_whole(madi_vm_t *vm, const uint8_t *at, size_t size) {
    bool is_negative = size > 0 && *at == '-';
    int64_t result = 0;

    // Goes down instead of up, since there's one more number below 0 than above
    for (size_t i = is_negative; i < size; i++) {
        int digit = at[i] - '0';

        if (digit < 0 || digit > 9 || __builtin_mul_overflow(result, 10, &result) ||
            __builtin_sub_overflow(result, digit, &result))
            madi_vm_raise_cstr(vm, "This isn't a whole number");
    }

    if (size == (size_t)is_negative || (!is_negative && result == INT64_MIN))
        madi_vm_raise_cstr(vm, "This isn't a whole number");

    return MADI_OBJ(madi_num_new_from_int(vm, is_negative ? result : -result));
}

// Adds the rows that Postgres sent from a position on to a list, and returns where the first message begins that's
// something else, or that isn't all there yet. Each column has a letter: i for whole numbers, b for yes or no, and
// anything else stays text. https://www.postgresql.org/docs/current/protocol-message-formats.html has DataRow
static void postgres_rows_str_num_str_list(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    size_t at = MADI_NUM_TO_INDEX(MADI_ARG(0)), size = SIZE(self), count = SIZE(MADI_ARG(1));
    const uint8_t *data = BYTES(self), *kinds = BYTES(MADI_ARG(1));
    madi_obj_t *rows = MADI_ARG(2);

    while (at < size && size - at >= 7 && data[at] == 'D') {
        size_t length = (size_t)data[at + 1] << 24 | (size_t)data[at + 2] << 16 | data[at + 3] << 8 | data[at + 4];

        if (length > size - at - 1)
            break;

        size_t end = at + 1 + length;
        madi_obj_t *row = MADI_OBJ(madi_list_new(vm));

        if (length < 6 || ((size_t)data[at + 5] << 8 | data[at + 6]) != count)
            raise_end(vm);

        at += 7;

        for (size_t i = 0; i < count; i++) {
            if (end - at < 4)
                raise_end(vm);

            size_t part = (size_t)data[at] << 24 | (size_t)data[at + 1] << 16 | data[at + 2] << 8 | data[at + 3];
            madi_obj_t *value = vm->t_nil;

            at += 4;

            // Nothing at all has the size -1
            if (part != UINT32_MAX) {
                if (part > end - at)
                    raise_end(vm);

                if (kinds[i] == 'i')
                    value = read_whole(vm, data + at, part);

                else if (kinds[i] == 'b')
                    value = part == 1 && data[at] == 't' ? vm->t_true : vm->t_false;

                else
                    value = MADI_OBJ(madi_str_new_from_data(vm, data + at, (int)part));

                at += part;
            }

            vec_ptr_push(MADI_SEQ_DATA(row), madi_obj_add_ref(row, value));
        }

        vec_ptr_push(MADI_SEQ_DATA(rows), madi_obj_add_ref(rows, row));
        at = end;
    }

    MADI_RETURN(madi_num_new_from_int(vm, (int64_t)at));
}

void madi_bytes_lib_init(madi_vm_t *vm) {
    madi_obj_t *str = vm->t_str;

    madi_obj_set_cfunc_madi(str, "_number", number_str, vm->t_int, vm->t_int, vm->t_bool, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(str, "_float", float_str, vm->t_int, vm->t_int, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(str, "_from_number", from_number_str, vm->t_int, vm->t_int, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(str, "_from_float", from_float_str, vm->t_num, vm->t_int, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(str, "_find_bytes", find_bytes_str_num, str, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(str, "_to_utf16", to_utf16_str, NULL);
    madi_obj_set_cfunc_madi(str, "_from_utf16", from_utf16_str, str, NULL);
    madi_obj_set_cfunc_madi(str, "_crc32c", crc32c_str, NULL);
    madi_obj_set_cfunc_madi(str, "_xor", xor_str_str, str, NULL);
    madi_obj_set_cfunc_madi(str, "_postgres_rows", postgres_rows_str_num_str_list, vm->t_int, str, vm->t_list, NULL);
}
