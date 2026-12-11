#ifndef FZX_GUEST_GRID_H
#define FZX_GUEST_GRID_H

/* Stock is six columns by five rows. Guest slot numbers index grid_identity;
 * their session IDs are 33 and 34. Remember the entry cell on the stock edge. */
typedef enum { GRID_LEFT, GRID_RIGHT, GRID_UP, GRID_DOWN } grid_direction_t;

static inline unsigned guest_grid_move(unsigned slot, grid_direction_t direction,
                                       unsigned row_layout, unsigned guests,
                                       unsigned *entry) {
    const unsigned row = slot / 6u, col = slot % 6u;
    if (slot >= 30u) {
        if ((row_layout && direction == GRID_UP) || (!row_layout && direction == GRID_LEFT))
            return *entry;
        if (row_layout ? (direction == GRID_LEFT || direction == GRID_RIGHT)
                       : (direction == GRID_UP || direction == GRID_DOWN))
            return slot == 30u ? 31u : 30u;
        return slot;
    }
    if (guests && ((row_layout && row == 4u && direction == GRID_DOWN) ||
                   (!row_layout && col == 5u && direction == GRID_RIGHT))) {
        *entry = slot;
        return 30u + (row_layout ? col >= 3u : row >= 2u);
    }
    switch (direction) {
    case GRID_LEFT:  return row * 6u + (col + 5u) % 6u;
    case GRID_RIGHT: return row * 6u + (col + 1u) % 6u;
    case GRID_UP:    return ((row + 4u) % 5u) * 6u + col;
    case GRID_DOWN:  return ((row + 1u) % 5u) * 6u + col;
    }
    return slot;
}
#endif
