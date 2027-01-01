"""Writes a model of 4 MB for Ollama, which always says the same: TINY_MODEL.py path/to/new/folder

It's a real model, so the server does everything that it does with others. Only its weights are made by hand. All of its
layers do nothing, so the next word only depends on the last one, and the table at the end says which that is:

- An answer is 'Tea is warm 차.'
- If the request has tools, and none was used yet, it asks for the weather in Seoul
- If the answer has to fit a schema, it writes the shortest JSON that does, with no texts and 7 for numbers
"""
import struct
import sys
from pathlib import Path

ANSWER, CALL, USER = "<|answer|>", "<|call|>", "<|user|>"
SAYS = ["Tea", "▁is", "▁warm", "▁차."]
TOOL = ['{"name":▁"weather",', '▁"parameters":▁{"town":▁"Seoul"}}']

# What comes next in JSON, if the schema allows it. Ending a text comes first, since it can have any of the others
JSON_NEXT = ["</s>", "\"", "}", "]", ",", ":", "{", "[", "7", "true", "null"]

TEMPLATE = """{{- range .Messages }}%s{{ .Role }} {{ .Content }}{{ range .ToolCalls }}{{ .Function }}{{ end }}{{ end -}}
{{- $last := index .Messages (len (slice .Messages 1)) -}}
{{- if and .Tools (ne $last.Role "tool") }}%s{{ range .ToolCalls }}{"name": "{{ .Function.Name }}", "parameters": {{ .Function.Arguments }}}{{ end }}{{ else }}%s{{ end -}}
""" % (USER, CALL, ANSWER)


def text(value):
    data = value.encode()
    return struct.pack("<Q", len(data)) + data


def field(name, kind, value):
    return text(name) + struct.pack("<I", kind) + value


def number(name, value):
    return field(name, 4, struct.pack("<I", value))


def array(name, kind, values):
    return field(name, 9, struct.pack("<IQ", kind, len(values)) + b"".join(values))


def write(path):
    special = ["<unk>", "<s>", "</s>", ANSWER, CALL, USER]
    letters = [chr(c) for c in range(33, 127)] + ["▁"]
    tokens = special + [f"<0x{n:02X}>" for n in range(256)] + letters + SAYS + TOOL + ["true", "false", "null"]
    kinds = [2, 3, 3, 4, 4, 4] + [6] * 256 + [1] * (len(tokens) - len(special) - 256)
    size = (len(tokens) + 31) // 32 * 32
    at = {t: i for i, t in reversed(list(enumerate(tokens)))}

    # The row of a word has how much each last word is followed by it
    rows = [[0.0] * size for _ in tokens]

    for last in range(len(tokens)):
        for i, t in enumerate(JSON_NEXT):
            rows[at[t]][last] = 20.0 - i

    for before, after in [*zip([ANSWER, *SAYS], [*SAYS, "</s>"]), *zip([CALL, *TOOL], [*TOOL, "</s>"])]:
        rows[at[after]][at[before]] = 60.0

    def same(shape, value):
        count = 1

        for n in shape:
            count *= n

        return shape, struct.pack("<f", value) * count

    square, flat = [size, size], [size]
    one_each = b"".join(struct.pack(f"<{size}f", *(1.0 if i == j else 0.0 for j in range(size))) for i in range(len(tokens)))
    tensors = {
        "token_embd.weight": ([size, len(tokens)], one_each),
        "blk.0.attn_norm.weight": same(flat, 1.0),
        "blk.0.attn_q.weight": same(square, 0.0),
        "blk.0.attn_k.weight": same(square, 0.0),
        "blk.0.attn_v.weight": same(square, 0.0),
        "blk.0.attn_output.weight": same(square, 0.0),
        "blk.0.ffn_norm.weight": same(flat, 1.0),
        "blk.0.ffn_gate.weight": same([size, 32], 0.0),
        "blk.0.ffn_down.weight": same([32, size], 0.0),
        "blk.0.ffn_up.weight": same([size, 32], 0.0),
        "output_norm.weight": same(flat, 1.0),
        "output.weight": ([size, len(tokens)], b"".join(struct.pack(f"<{size}f", *row) for row in rows)),
    }
    fields = [
        field("general.architecture", 8, text("llama")),
        field("general.name", 8, text("tiny")),
        number("general.file_type", 0),
        number("llama.context_length", 4096),
        number("llama.embedding_length", size),
        number("llama.block_count", 1),
        number("llama.feed_forward_length", 32),
        number("llama.attention.head_count", 1),
        number("llama.attention.head_count_kv", 1),
        number("llama.rope.dimension_count", size),
        number("llama.vocab_size", len(tokens)),
        field("llama.attention.layer_norm_rms_epsilon", 6, struct.pack("<f", 1e-5)),
        field("tokenizer.ggml.model", 8, text("llama")),
        array("tokenizer.ggml.tokens", 8, [text(t) for t in tokens]),
        array("tokenizer.ggml.scores", 6, [struct.pack("<f", 0.0) for _ in tokens]),
        array("tokenizer.ggml.token_type", 5, [struct.pack("<i", k) for k in kinds]),
        number("tokenizer.ggml.bos_token_id", 1),
        number("tokenizer.ggml.eos_token_id", 2),
        number("tokenizer.ggml.unknown_token_id", 0),
    ]
    head = b"GGUF" + struct.pack("<IQQ", 3, len(tensors), len(fields)) + b"".join(fields)
    offset = 0

    for name, (shape, data) in tensors.items():
        head += text(name) + struct.pack(f"<I{len(shape)}QIQ", len(shape), *shape, 0, offset)
        offset += (len(data) + 31) // 32 * 32

    with open(path, "wb") as file:
        file.write(head + b"\0" * (-len(head) % 32))

        for _, data in tensors.values():
            file.write(data + b"\0" * (-len(data) % 32))


folder = Path(sys.argv[1])
folder.mkdir(parents=True, exist_ok=True)
write(folder / "tiny.gguf")
(folder / "Modelfile").write_text(f'FROM ./tiny.gguf\nPARAMETER temperature 0\nTEMPLATE """{TEMPLATE}"""\n')
