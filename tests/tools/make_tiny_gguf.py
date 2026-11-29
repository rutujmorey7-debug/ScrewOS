"""Writes a tiny llama-architecture GGUF with RANDOM weights. For pipeline tests only: output is gibberish."""
import sys
import numpy as np
sys.path.insert(0, "/home/claude/third_party/llama.cpp/gguf-py")
import gguf

out = sys.argv[1]
rng = np.random.default_rng(1)
E, H, L, F, CTX = 32, 4, 2, 64, 256
tokens = ["<unk>", "<s>", "</s>"] + [f"<0x{i:02X}>" for i in range(256)]
types = [2, 3, 3] + [6] * 256   # unknown, control, control, byte
# a few real pieces so tokenisation of ordinary text is not all single bytes
for w in ["▁", "▁the", "▁a", "e", "t", "a", "o", "n"]:
    tokens.append(w); types.append(1)
V = len(tokens)
scores = [0.0] * V

w = gguf.GGUFWriter(out, "llama")
w.add_name("screw-tiny-random-test-model")
w.add_context_length(CTX); w.add_embedding_length(E); w.add_block_count(L)
w.add_feed_forward_length(F); w.add_head_count(H); w.add_head_count_kv(H)
w.add_layer_norm_rms_eps(1e-5); w.add_rope_dimension_count(E // H)
w.add_file_type(0)
w.add_tokenizer_model("llama"); w.add_token_list(tokens); w.add_token_scores(scores); w.add_token_types(types)
w.add_bos_token_id(1); w.add_eos_token_id(2); w.add_unk_token_id(0)
w.add_add_bos_token(True); w.add_add_eos_token(False)
w.add_chat_template("{% for m in messages %}<start_of_turn>{{ m.role }}\n{{ m.content }}<end_of_turn>\n{% endfor %}<start_of_turn>model\n")

def t(name, *shape, norm=False):
    a = np.ones(shape, dtype=np.float32) if norm else (rng.standard_normal(shape) * 0.05).astype(np.float32)
    w.add_tensor(name, a)

t("token_embd.weight", V, E); t("output_norm.weight", E, norm=True); t("output.weight", V, E)
for i in range(L):
    p = f"blk.{i}."
    t(p + "attn_norm.weight", E, norm=True)
    for n in ("attn_q", "attn_k", "attn_v", "attn_output"):
        t(p + n + ".weight", E, E)
    t(p + "ffn_norm.weight", E, norm=True)
    t(p + "ffn_gate.weight", F, E); t(p + "ffn_down.weight", E, F); t(p + "ffn_up.weight", F, E)
w.write_header_to_file(); w.write_kv_data_to_file(); w.write_tensors_to_file(); w.close()
print("wrote", out)
