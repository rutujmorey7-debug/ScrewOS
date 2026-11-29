`tiny-random.gguf` is a 159 KB llama-architecture model with RANDOM weights, produced by
`tests/tools/make_tiny_gguf.py`. It exists only to test the inference pipeline (loading, tokenising,
streaming, cancellation, context limits). Its output is meaningless; it is NOT Gemma and not a language model.
