#define _POSIX_C_SOURCE 200809L
#include "aft_editor_state.h"

#include <stdlib.h>
#include <string.h>

static char *copy_string(const char *text) {
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

static void clear_stack(AftEditorStack *stack) {
    for (int i = 0; i < stack->count; i++)
        aft_editor_snapshot_free(&stack->states[i]);
    stack->count = 0;
}

static bool snapshot(AftEditorSnapshot *out, const AftEditorState *state,
                     char *const *lines, int count) {
    memset(out, 0, sizeof(*out));
    out->lines = calloc((size_t)count, sizeof(char *));
    if (!out->lines && count) return false;
    for (int i = 0; i < count; i++) {
        out->lines[i] = copy_string(lines[i]);
        if (!out->lines[i]) {
            out->count = i;
            aft_editor_snapshot_free(out);
            return false;
        }
    }
    out->count = count;
    out->row = state->row;
    out->col = state->col;
    return true;
}

static bool push(AftEditorStack *stack, AftEditorSnapshot *value) {
    if (stack->count == AFT_EDITOR_HISTORY) {
        aft_editor_snapshot_free(&stack->states[0]);
        memmove(&stack->states[0], &stack->states[1],
                (AFT_EDITOR_HISTORY - 1) * sizeof(stack->states[0]));
        stack->count--;
    }
    stack->states[stack->count++] = *value;
    memset(value, 0, sizeof(*value));
    return true;
}

void aft_editor_snapshot_free(AftEditorSnapshot *snapshot) {
    for (int i = 0; i < snapshot->count; i++) free(snapshot->lines[i]);
    free(snapshot->lines);
    memset(snapshot, 0, sizeof(*snapshot));
}

void aft_editor_state_init(AftEditorState *state) {
    memset(state, 0, sizeof(*state));
    state->anchor_row = -1;
    state->anchor_col = -1;
}

void aft_editor_state_free(AftEditorState *state) {
    clear_stack(&state->undo);
    clear_stack(&state->redo);
}

bool aft_editor_remember(AftEditorState *state, char *const *lines, int count) {
    AftEditorSnapshot current;
    if (!snapshot(&current, state, lines, count)) return false;
    clear_stack(&state->redo);
    return push(&state->undo, &current);
}

bool aft_editor_undo(AftEditorState *state, char *const *lines, int count,
                     AftEditorSnapshot *restored) {
    if (!state->undo.count) return false;
    AftEditorSnapshot current;
    if (!snapshot(&current, state, lines, count)) return false;
    push(&state->redo, &current);
    state->undo.count--;
    *restored = state->undo.states[state->undo.count];
    memset(&state->undo.states[state->undo.count], 0,
           sizeof(state->undo.states[state->undo.count]));
    return true;
}

bool aft_editor_redo(AftEditorState *state, char *const *lines, int count,
                     AftEditorSnapshot *restored) {
    if (!state->redo.count) return false;
    AftEditorSnapshot current;
    if (!snapshot(&current, state, lines, count)) return false;
    push(&state->undo, &current);
    state->redo.count--;
    *restored = state->redo.states[state->redo.count];
    memset(&state->redo.states[state->redo.count], 0,
           sizeof(state->redo.states[state->redo.count]));
    return true;
}

void aft_editor_clear_selection(AftEditorState *state) {
    state->selecting = false;
    state->anchor_row = -1;
    state->anchor_col = -1;
}

void aft_editor_start_selection(AftEditorState *state) {
    if (!state->selecting) {
        state->selecting = true;
        state->anchor_row = state->row;
        state->anchor_col = state->col;
    }
}

void aft_editor_selection_bounds(const AftEditorState *state,
                                 int *start_row, int *start_col,
                                 int *end_row, int *end_col) {
    if (state->row < state->anchor_row ||
        (state->row == state->anchor_row &&
         state->col < state->anchor_col)) {
        *start_row = state->row;
        *start_col = state->col;
        *end_row = state->anchor_row;
        *end_col = state->anchor_col;
    } else {
        *start_row = state->anchor_row;
        *start_col = state->anchor_col;
        *end_row = state->row;
        *end_col = state->col;
    }
}

bool aft_editor_find(AftEditorState *state, char *const *lines, int count,
                     int direction) {
    size_t query_length = strlen(state->search);
    if (!query_length || count <= 0) return false;
    int backwards = direction < 0;
    for (int inspected = 0; inspected < count; inspected++) {
        int row = (state->row + (backwards ? -inspected : inspected) +
                   count) % count;
        const char *line = lines[row];
        size_t length = strlen(line);
        if (backwards) {
            int from = inspected == 0 ? state->col - 1 : (int)length;
            if (from > (int)length) from = (int)length;
            for (int col = from; col >= 0; col--) {
                if ((size_t)col + query_length <= length &&
                    memcmp(line + col, state->search, query_length) == 0) {
                    state->row = row;
                    state->col = col;
                    return true;
                }
            }
        } else {
            int from = inspected == 0 ? state->col + 1 : 0;
            if (from < 0) from = 0;
            for (int col = from; (size_t)col + query_length <= length; col++) {
                if (memcmp(line + col, state->search, query_length) == 0) {
                    state->row = row;
                    state->col = col;
                    return true;
                }
            }
        }
    }
    return false;
}

static int previous_utf8(const char *line, int col) {
    if (col <= 0) return 0;
    int at = col - 1;
    while (at > 0 && ((unsigned char)line[at] & 0xc0) == 0x80) at--;
    return at;
}

static int next_utf8(const char *line, int col, int length) {
    if (col >= length) return length;
    int at = col + 1;
    while (at < length && ((unsigned char)line[at] & 0xc0) == 0x80) at++;
    return at;
}

static bool prepare_move(AftEditorState *state, bool extend) {
    if (extend) {
        aft_editor_start_selection(state);
    } else {
        aft_editor_clear_selection(state);
    }
    return extend;
}

void aft_editor_move_left(AftEditorState *state, char *const *lines,
                          int count, bool extend) {
    prepare_move(state, extend);
    if (state->col > 0)
        state->col = previous_utf8(lines[state->row], state->col);
    else if (state->row > 0) {
        state->row--;
        state->col = (int)strlen(lines[state->row]);
    }
    (void)count;
}

void aft_editor_move_right(AftEditorState *state, char *const *lines,
                           int count, bool extend) {
    prepare_move(state, extend);
    int length = (int)strlen(lines[state->row]);
    if (state->col < length)
        state->col = next_utf8(lines[state->row], state->col, length);
    else if (state->row + 1 < count) {
        state->row++;
        state->col = 0;
    }
}

void aft_editor_move_vertical(AftEditorState *state, char *const *lines,
                              int count, int amount, bool extend) {
    prepare_move(state, extend);
    int row = state->row + amount;
    if (row < 0) row = 0;
    if (row >= count) row = count - 1;
    state->row = row;
    int length = (int)strlen(lines[row]);
    if (state->col > length) state->col = length;
    while (state->col > 0 &&
           ((unsigned char)lines[row][state->col] & 0xc0) == 0x80)
        state->col--;
}
