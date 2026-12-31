// Gzip (RFC 1952) and zip files, both all in memory. The words for them are in stdlib/init.madi
#include "lib.h"
#include "rt/deflate.h"
#include <string.h>

#define BYTES(v) ((const uint8_t *)MADI_SEQ_DATA(v)->first)
#define SIZE(v) ((size_t)VEC_COUNT(MADI_SEQ_DATA(v)))

static uint32_t get16(const uint8_t *in) {
    return (uint32_t)in[0] | (uint32_t)in[1] << 8;
}

static uint32_t get32(const uint8_t *in) {
    return get16(in) | get16(in + 2) << 16;
}

static uint64_t get64(const uint8_t *in) {
    return get32(in) | (uint64_t)get32(in + 4) << 32;
}

static void add16(struct deflate_buffer *out, uint32_t value) {
    uint8_t bytes[] = {(uint8_t)value, (uint8_t)(value >> 8)};

    deflate_add(out, bytes, 2);
}

static void add32(struct deflate_buffer *out, uint32_t value) {
    add16(out, value & 0xffff);
    add16(out, value >> 16);
}

// Gives the bytes to a string, or raises an error if there wasn't enough memory
static madi_str_t *to_str(madi_vm_t *vm, struct deflate_buffer *from) {
    if (from->is_full || from->size > INT32_MAX) {
        deflate_free(from);
        madi_vm_raise_cstr(vm, "There's not enough memory for this");
    }

    madi_str_t *result = madi_str_new_from_data(vm, from->data != NULL ? (void *)from->data : "", (int)from->size);

    deflate_free(from);
    return result;
}

static noreturn void raise_unreadable(madi_vm_t *vm, struct deflate_buffer *out, const char *kind, const char *why) {
    deflate_free(out);
    madi_vm_raise_cstr(
        vm, "Cannot read this as %s: %s", madi_str_new_from_cstr(vm, kind), madi_str_new_from_cstr(vm, why));
}

static size_t get_most(madi_obj_t *v) {
    int most = MADI_NUM_TO_INDEX(v);
    return most < 0 ? 0 : (size_t)most;
}

static const char *explain(const struct deflate_buffer *out, enum deflate_result result) {
    return out->is_full                   ? "there's not enough memory for what's in it"
           : result == DEFLATE_ENDS_EARLY ? "it ends too early"
           : result == DEFLATE_TOO_BIG
               ? "what's in it is bigger than allowed. A number after it says how many bytes are fine"
               : "it's broken";
}

#pragma region gzip
enum { GZIP_HEAD = 10, GZIP_TAIL = 8 };

static void write_gzip_str(madi_obj_t *self, madi_scope_t *local) {
    // Without a time, so that the same text always gives the same bytes
    static const uint8_t head[GZIP_HEAD] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 0xff};
    struct deflate_buffer out = {0};

    deflate_add(&out, head, sizeof(head));
    deflate_write(&out, BYTES(MADI_ARG(0)), SIZE(MADI_ARG(0)));
    add32(&out, deflate_crc(0, BYTES(MADI_ARG(0)), SIZE(MADI_ARG(0))));
    add32(&out, (uint32_t)SIZE(MADI_ARG(0)));
    MADI_RETURN(to_str(MADI_VM, &out));
}

// Returns where the data starts, or 0 if it ends before that
static size_t skip_head(const uint8_t *in, size_t size) {
    enum { HAS_CHECK = 2, HAS_EXTRA = 4, HAS_NAME = 8, HAS_COMMENT = 16 };

    if (size < GZIP_HEAD)
        return 0;

    size_t at = GZIP_HEAD;

    if (in[3] & HAS_EXTRA) {
        if (size - at < 2)
            return 0;

        at += 2 + get16(in + at);
    }

    for (int flag = HAS_NAME; flag <= HAS_COMMENT; flag *= 2) {
        if (!(in[3] & flag))
            continue;

        while (at < size && in[at] != 0)
            at++;

        at++;
    }

    at += in[3] & HAS_CHECK ? 2 : 0;
    return at < size ? at : 0;
}

static void read_gzip_str_num(madi_obj_t *self, madi_scope_t *local) {
    const uint8_t *in = BYTES(MADI_ARG(0));
    size_t size = SIZE(MADI_ARG(0)), most = get_most(MADI_ARG(1)), at = 0;
    struct deflate_buffer out = {0};

    // Several files one after the other are one, and some programs fill it up with zeros
    do {
        if (size - at < 2 || in[at] != 0x1f || in[at + 1] != 0x8b)
            raise_unreadable(MADI_VM, &out, "gzip", at == 0 ? "it isn't" : "there's something else after it");

        size_t head = skip_head(in + at, size - at), taken = 0, start = out.size;

        if (head == 0)
            raise_unreadable(MADI_VM, &out, "gzip", "it ends too early");

        if (in[at + 2] != 8 || in[at + 3] >= 32)
            raise_unreadable(MADI_VM, &out, "gzip", "it's of a kind that nobody knows");

        at += head;
        enum deflate_result result = deflate_read(&out, in + at, size - at, most - start, &taken);

        if (result != DEFLATE_FINE || out.is_full)
            raise_unreadable(MADI_VM, &out, "gzip", explain(&out, result));

        at += taken;

        if (size - at < GZIP_TAIL)
            raise_unreadable(MADI_VM, &out, "gzip", "it ends too early");

        const uint8_t *made = out.data != NULL ? out.data + start : (const uint8_t *)"";

        if (get32(in + at) != deflate_crc(0, made, out.size - start) ||
            get32(in + at + 4) != (uint32_t)(out.size - start))
            raise_unreadable(MADI_VM, &out, "gzip", "it's broken");

        at += GZIP_TAIL;

        while (at < size && in[at] == 0)
            at++;
    } while (at < size);

    MADI_RETURN(to_str(MADI_VM, &out));
}
#pragma endregion

#pragma region zip
// A zip has a part for each file, and a list of them at its end
enum { ZIP_LOCAL = 30, ZIP_ENTRY = 46, ZIP_END = 22, ZIP_BIG_LINK = 20, ZIP_BIG_END = 56, ZIP_MOST = 0xffff };

struct entry {
    const uint8_t *name;
    uint32_t name_size;
    uint32_t flags;
    uint32_t method;
    uint32_t crc;
    uint64_t packed_size;
    uint64_t size;
    uint64_t offset;
    size_t taken; // How long its line in the list is
};

struct zip {
    madi_vm_t *vm;
    const uint8_t *in;
    size_t size;
    uint64_t count;
    size_t list;  // Where the list starts
    size_t front; // How much is in front of the zip, such as a program that unpacks it
};

static noreturn void raise_broken(struct zip *self) {
    raise_unreadable(self->vm, &(struct deflate_buffer){0}, "zip", "it's broken");
}

static void find_list(struct zip *self) {
    size_t at = self->size < ZIP_END ? 0 : self->size - ZIP_END;
    size_t last = at > ZIP_MOST ? at - ZIP_MOST : 0;

    if (self->size < ZIP_END)
        raise_unreadable(self->vm, &(struct deflate_buffer){0}, "zip", "it isn't, or it ends too early");

    // A text of any length can come after it
    while (memcmp(self->in + at, "PK\5\6", 4) != 0 || get16(self->in + at + 20) > self->size - at - ZIP_END) {
        if (at == last)
            raise_unreadable(self->vm, &(struct deflate_buffer){0}, "zip", "it isn't, or it ends too early");

        at--;
    }

    const uint8_t *end = self->in + at;
    uint64_t size = get32(end + 12), offset = get32(end + 16);

    self->count = get16(end + 10);

    // Bigger ones have it all again with more digits
    if (at >= ZIP_BIG_LINK && memcmp(end - ZIP_BIG_LINK, "PK\6\7", 4) == 0) {
        uint64_t big = get64(end - ZIP_BIG_LINK + 8);

        if (at < ZIP_BIG_LINK + ZIP_BIG_END || big > at - ZIP_BIG_LINK - ZIP_BIG_END ||
            memcmp(self->in + big, "PK\6\6", 4) != 0)
            raise_broken(self);

        self->count = get64(self->in + big + 32);
        size = get64(self->in + big + 40);
        offset = get64(self->in + big + 48);
        at = big;
    }

    if (size > at || offset > at - size)
        raise_broken(self);

    self->list = at - size;
    self->front = self->list - offset;
}

static struct entry read_entry(struct zip *self, size_t at) {
    const uint8_t *in = self->in + at;

    if (self->size - at < ZIP_ENTRY || memcmp(in, "PK\1\2", 4) != 0)
        raise_broken(self);

    struct entry entry = {.name = in + ZIP_ENTRY,
                          .name_size = get16(in + 28),
                          .flags = get16(in + 8),
                          .method = get16(in + 10),
                          .crc = get32(in + 16),
                          .packed_size = get32(in + 20),
                          .size = get32(in + 24),
                          .offset = get32(in + 42)};
    size_t extra_size = get16(in + 30);

    entry.taken = ZIP_ENTRY + (size_t)entry.name_size + extra_size + get16(in + 32);

    if (self->size - at < entry.taken)
        raise_broken(self);

    // Numbers that don't fit are in here, in this order
    const uint8_t *extra = entry.name + entry.name_size, *extra_end = extra + extra_size;

    while (extra_end - extra >= 4) {
        const uint8_t *part = extra + 4, *part_end = part + get16(extra + 2);
        uint64_t *numbers[] = {&entry.size, &entry.packed_size, &entry.offset};

        if (part_end > extra_end)
            break;

        for (int i = 0; i < 3 && get16(extra) == 1; i++) {
            if (*numbers[i] != 0xffffffff || part_end - part < 8)
                continue;

            *numbers[i] = get64(part);
            part += 8;
        }

        extra = part_end;
    }

    return entry;
}

static noreturn void
raise_for_entry(struct zip *self, struct deflate_buffer *out, struct entry *entry, const char *why) {
    deflate_free(out);
    madi_vm_raise_cstr(self->vm,
                       "Cannot read '%s' in this zip: %s",
                       madi_str_new_from_data(self->vm, entry->name, (int)entry->name_size),
                       madi_str_new_from_cstr(self->vm, why));
}

static madi_str_t *unpack(struct zip *self, struct entry *entry, size_t most) {
    struct deflate_buffer out = {0};

    if (entry->flags & 1)
        raise_for_entry(self, &out, entry, "it needs a password");

    if (entry->method != 0 && entry->method != 8)
        raise_for_entry(self, &out, entry, "it's packed in a way that Madi doesn't know");

    if (entry->offset > self->size - self->front || self->size - self->front - entry->offset < ZIP_LOCAL)
        raise_for_entry(self, &out, entry, "it's broken");

    size_t at = self->front + (size_t)entry->offset;
    const uint8_t *in = self->in + at;
    size_t head = ZIP_LOCAL + (size_t)get16(in + 26) + get16(in + 28);

    if (memcmp(in, "PK\3\4", 4) != 0 || self->size - at < head || self->size - at - head < entry->packed_size)
        raise_for_entry(self, &out, entry, "it's broken");

    // Programs could show one name and use the other
    if (get16(in + 26) != entry->name_size || memcmp(in + ZIP_LOCAL, entry->name, entry->name_size) != 0)
        raise_for_entry(self, &out, entry, "it has another name in the list");

    in += head;

    if (entry->size > most)
        raise_for_entry(self, &out, entry, explain(&out, DEFLATE_TOO_BIG));

    if (entry->method == 0) {
        deflate_add(&out, in, (size_t)entry->packed_size);

    } else {
        size_t taken;

        // It can't be bigger than it says
        enum deflate_result result = deflate_read(&out, in, (size_t)entry->packed_size, (size_t)entry->size, &taken);

        if (result != DEFLATE_FINE || out.is_full)
            raise_for_entry(self, &out, entry, out.is_full ? explain(&out, result) : "it's broken");
    }

    if (out.size != entry->size || deflate_crc(0, out.data, out.size) != entry->crc)
        raise_for_entry(self, &out, entry, "it's broken");

    return to_str(self->vm, &out);
}

// Returns a list with a name and what's in that file, one after the other. Folders are only names that end with /
static void read_zip_str_num(madi_obj_t *self, madi_scope_t *local) {
    struct zip zip = {.vm = MADI_VM, .in = BYTES(MADI_ARG(0)), .size = SIZE(MADI_ARG(0))};
    size_t most = get_most(MADI_ARG(1));
    madi_list_t *result = madi_list_new(MADI_VM);

    find_list(&zip);
    size_t at = zip.list;

    for (uint64_t i = 0; i < zip.count; i++) {
        struct entry entry = read_entry(&zip, at);

        at += entry.taken;

        if (entry.name_size > 0 && entry.name[entry.name_size - 1] == '/')
            continue;

        // Other programs would only see the part in front of it
        if (memchr(entry.name, 0, entry.name_size) != NULL)
            raise_for_entry(&zip, &(struct deflate_buffer){0}, &entry, "there's a zero byte in its name");

        madi_str_t *data = unpack(&zip, &entry, most);

        most -= SIZE(data);
        madi_str_t *name = madi_str_new_from_data(MADI_VM, entry.name, (int)entry.name_size);

        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(name)));
        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(data)));
    }

    MADI_RETURN(result);
}

static void
add_sizes(struct deflate_buffer *out, uint32_t method, uint32_t crc, size_t packed, size_t size, size_t name) {
    // Names are in UTF-8. The time is always the first one there is, so that the same files always give the same bytes
    enum { NEEDS_VERSION = 20, IS_UTF8 = 1 << 11, FIRST_DAY = 1 << 5 | 1 };

    add16(out, NEEDS_VERSION);
    add16(out, IS_UTF8);
    add16(out, method);
    add16(out, 0);
    add16(out, FIRST_DAY);
    add32(out, crc);
    add32(out, (uint32_t)packed);
    add32(out, (uint32_t)size);
    add16(out, (uint32_t)name);
    add16(out, 0);
}

// Takes a list like the one that read_zip_str_num returns
static void write_zip_list(madi_obj_t *self, madi_scope_t *local) {
    vec_t *files = MADI_SEQ_DATA(MADI_ARG(0));
    int count = VEC_COUNT(files) / 2;

    if (count >= ZIP_MOST)
        madi_vm_raise_cstr(MADI_VM, "A zip can only have 65534 files");

    for (int i = 0; i < count * 2; i++) {
        madi_obj_t *v = VEC_AT_PTR(files, i);

        if (!MADI_OBJ_IS_TYPE(v, MADI_VM->t_str))
            madi_vm_raise_cstr(MADI_VM, "Zip.write needs text");

        if (i % 2 == 0 && (SIZE(v) > ZIP_MOST || memchr(BYTES(v), 0, SIZE(v)) != NULL))
            madi_vm_raise_cstr(MADI_VM, "The name of a file in a zip is too long, or has a zero byte in it");
    }

    struct deflate_buffer out = {0}, list = {0};

    for (int i = 0; i < count && !out.is_full; i++) {
        madi_obj_t *name = VEC_AT_PTR(files, i * 2), *data = VEC_AT_PTR(files, i * 2 + 1);
        struct deflate_buffer packed = {0};
        uint32_t crc = deflate_crc(0, BYTES(data), SIZE(data));

        deflate_write(&packed, BYTES(data), SIZE(data));
        bool is_smaller = !packed.is_full && packed.size < SIZE(data);
        uint32_t method = is_smaller ? 8 : 0;
        size_t size = is_smaller ? packed.size : SIZE(data), offset = out.size;

        deflate_add(&out, "PK\3\4", 4);
        add_sizes(&out, method, crc, size, SIZE(data), SIZE(name));
        deflate_add(&out, BYTES(name), SIZE(name));
        deflate_add(&out, is_smaller ? packed.data : BYTES(data), size);
        deflate_free(&packed);

        // Everyone can read it, as with most files on Linux and macOS
        deflate_add(&list, "PK\1\2", 4);
        add16(&list, 3 << 8 | 20);
        add_sizes(&list, method, crc, size, SIZE(data), SIZE(name));
        add16(&list, 0);
        add16(&list, 0);
        add16(&list, 0);
        add32(&list, 0100644u << 16);
        add32(&list, (uint32_t)offset);
        deflate_add(&list, BYTES(name), SIZE(name));
    }

    size_t offset = out.size;

    deflate_add(&out, list.data, list.size);
    deflate_add(&out, "PK\5\6\0\0\0\0", 8);
    add16(&out, (uint32_t)count);
    add16(&out, (uint32_t)count);
    add32(&out, (uint32_t)list.size);
    add32(&out, (uint32_t)offset);
    add16(&out, 0);
    out.is_full = out.is_full || list.is_full;
    deflate_free(&list);
    MADI_RETURN(to_str(MADI_VM, &out));
}
#pragma endregion

void madi_pack_lib_init(madi_vm_t *vm) {
    madi_obj_t *gzip = madi_obj_alloc(vm->t_obj), *zip = madi_obj_alloc(vm->t_obj);

    madi_global_set("Gzip", gzip);
    madi_obj_set_cfunc_madi(gzip, "write", write_gzip_str, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(gzip, "_read", read_gzip_str_num, vm->t_str, vm->t_num, NULL);
    madi_obj_set_cfunc_result(gzip, vm->t_str, "write", NULL);

    madi_global_set("Zip", zip);
    madi_obj_set_cfunc_madi(zip, "_read", read_zip_str_num, vm->t_str, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(zip, "_write", write_zip_list, vm->t_list, NULL);
}
