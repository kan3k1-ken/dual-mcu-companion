#include "local_model_greedy_decode.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Scratch scratch;
    size_t bytes;
} decode_workspace_t;

static void *alloc_zero(size_t bytes, decode_workspace_t *workspace) {
    void *memory = calloc(1U, bytes);
    if (memory != NULL && workspace != NULL) {
        workspace->bytes += bytes;
    }
    return memory;
}

static void workspace_release(decode_workspace_t *workspace) {
    if (workspace == NULL) {
        return;
    }
    free(workspace->scratch.x);
    free(workspace->scratch.h);
    free(workspace->scratch.qkv);
    free(workspace->scratch.att);
    free(workspace->scratch.g1);
    free(workspace->scratch.g2);
    free(workspace->scratch.ple);
    free(workspace->scratch.tmpP);
    free(workspace->scratch.trow);
    free(workspace->scratch.logits);
    free(workspace->scratch.scores);
    free(workspace->scratch.kcache);
    free(workspace->scratch.vcache);
    (void)memset(workspace, 0, sizeof(*workspace));
}

static bool workspace_init(const Model *model, decode_workspace_t *workspace) {
    const int d = model->c.dim;
    const int layers = model->c.n_layers;
    const int ple = model->c.ple_dim;
    const int ffn = model->c.ffn;
    const int sequence = model->c.seq_len;
    const int activation = ffn > d ? ffn : d;

    workspace->scratch.x = alloc_zero((size_t)d * sizeof(float), workspace);
    workspace->scratch.h = alloc_zero((size_t)activation * sizeof(float), workspace);
    workspace->scratch.qkv = alloc_zero((size_t)3 * d * sizeof(float), workspace);
    workspace->scratch.att = alloc_zero((size_t)d * sizeof(float), workspace);
    workspace->scratch.g1 = alloc_zero((size_t)ffn * sizeof(float), workspace);
    workspace->scratch.g2 = alloc_zero((size_t)(ple > ffn ? ple : ffn) * sizeof(float), workspace);
    workspace->scratch.ple = alloc_zero((size_t)layers * ple * sizeof(float), workspace);
    workspace->scratch.tmpP = alloc_zero((size_t)layers * ple * sizeof(float), workspace);
    workspace->scratch.trow = alloc_zero((size_t)layers * ple * sizeof(float), workspace);
    workspace->scratch.logits = alloc_zero((size_t)model->out_vocab * sizeof(float), workspace);
    workspace->scratch.scores = alloc_zero((size_t)sequence * sizeof(float), workspace);
    workspace->scratch.kcache =
        alloc_zero((size_t)layers * sequence * d * sizeof(float), workspace);
    workspace->scratch.vcache =
        alloc_zero((size_t)layers * sequence * d * sizeof(float), workspace);
    return workspace->scratch.x != NULL && workspace->scratch.h != NULL &&
           workspace->scratch.qkv != NULL && workspace->scratch.att != NULL &&
           workspace->scratch.g1 != NULL && workspace->scratch.g2 != NULL &&
           workspace->scratch.ple != NULL && workspace->scratch.tmpP != NULL &&
           workspace->scratch.trow != NULL && workspace->scratch.logits != NULL &&
           workspace->scratch.scores != NULL && workspace->scratch.kcache != NULL &&
           workspace->scratch.vcache != NULL;
}

static int greedy_argmax(const float *logits, int count) {
    int best = 0;
    for (int index = 1; index < count; ++index) {
        if (logits[index] > logits[best]) {
            best = index;
        }
    }
    return best;
}

bool companion_s3_local_model_greedy_decode(Model *model, const uint16_t *prompt_tokens,
                                            size_t prompt_count, uint32_t max_output_tokens,
                                            uint32_t eos_output_token, char *output,
                                            size_t output_capacity, size_t *output_bytes,
                                            uint32_t *generated_tokens, uint32_t *peak_heap_bytes) {
    decode_workspace_t workspace = {0};
    size_t written = 0U;
    uint32_t generated = 0U;
    int position = 0;

    /* Keep the loader in the same translation unit's verified runtime surface;
     * target preparation calls it before this decoder is entered. */
    (void)llm_load;

    if (model == NULL || prompt_tokens == NULL || prompt_count == 0U || max_output_tokens == 0U ||
        output == NULL || output_capacity == 0U || output_bytes == NULL ||
        generated_tokens == NULL || peak_heap_bytes == NULL || model->c.vocab <= 0 ||
        model->out_vocab <= 0 || model->c.seq_len <= 0 ||
        prompt_count >= (size_t)model->c.seq_len ||
        prompt_count + (size_t)max_output_tokens > (size_t)model->c.seq_len) {
        return false;
    }
    for (size_t index = 0U; index < prompt_count; ++index) {
        if (prompt_tokens[index] >= (uint16_t)model->c.vocab) {
            return false;
        }
    }
    if (!workspace_init(model, &workspace)) {
        workspace_release(&workspace);
        return false;
    }
    for (size_t index = 0U; index < prompt_count; ++index) {
        llm_forward(model, (int)prompt_tokens[index], position++, &workspace.scratch);
    }
    while (generated < max_output_tokens && position < model->c.seq_len) {
        int next = greedy_argmax(workspace.scratch.logits, model->out_vocab);
        if ((uint32_t)next == eos_output_token) {
            break;
        }
        if (written + 1U >= output_capacity) {
            workspace_release(&workspace);
            return false;
        }
        output[written++] = (char)(isprint((unsigned char)next) ? next : '?');
        ++generated;
        if (next >= model->c.vocab) {
            break;
        }
        llm_forward(model, next, position++, &workspace.scratch);
    }
    output[written] = '\0';
    *output_bytes = written;
    *generated_tokens = generated;
    *peak_heap_bytes = workspace.bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)workspace.bytes;
    workspace_release(&workspace);
    return true;
}
