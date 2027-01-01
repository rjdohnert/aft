#ifndef AFT_EDITOR_STATE_H
#define AFT_EDITOR_STATE_H

#include <stdbool.h>

#define AFT_EDITOR_HISTORY 16

typedef struct {
    char **lines;
    int count;
    int row;
    int col;
} AftEditorSnapshot;

typedef struct {
    AftEditorSnapshot states[AFT_EDITOR_HISTORY];
    int count;
} AftEditorStack;

typedef struct {
    int row;
    int col;
    int scroll;
    int horizontal_scroll;
    bool selecting;
    int anchor_row;
    int anchor_col;
    AftEditorStack undo;
    AftEditorStack redo;
    char search[128];
} AftEditorState;

void aft_editor_state_init(AftEditorState *state);
void aft_editor_state_free(AftEditorState *state);
void aft_editor_snapshot_free(AftEditorSnapshot *snapshot);
bool aft_editor_remember(AftEditorState *state, char *const *lines, int count);
bool aft_editor_undo(AftEditorState *state, char *const *lines, int count,
                     AftEditorSnapshot *snapshot);
bool aft_editor_redo(AftEditorState *state, char *const *lines, int count,
                     AftEditorSnapshot *snapshot);
void aft_editor_clear_selection(AftEditorState *state);
void aft_editor_start_selection(AftEditorState *state);
void aft_editor_selection_bounds(const AftEditorState *state,
                                 int *start_row, int *start_col,
                                 int *end_row, int *end_col);
bool aft_editor_find(AftEditorState *state, char *const *lines, int count,
                     int direction);
void aft_editor_move_left(AftEditorState *state, char *const *lines,
                          int count, bool extend);
void aft_editor_move_right(AftEditorState *state, char *const *lines,
                           int count, bool extend);
void aft_editor_move_vertical(AftEditorState *state, char *const *lines,
                              int count, int amount, bool extend);

#endif
