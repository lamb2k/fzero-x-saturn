#ifndef FZX_GUEST_GRID_H
#define FZX_GUEST_GRID_H

/* Stock is six columns by five rows. Guest slot numbers index grid_identity;
 * their session IDs are 33 and 34. Remember the entry cell on the stock edge. */
typedef enum { GRID_LEFT, GRID_RIGHT, GRID_UP, GRID_DOWN } grid_direction_t;

static inline unsigned guest_grid_move(unsigned slot, grid_direction_t direction,
                                       unsigned guests,
                                       unsigned *entry) {
    const unsigned row = slot / 6u, col = slot % 6u;
    if (slot >= 30u) {
        if (direction == GRID_UP)
            return *entry;
        if (direction == GRID_LEFT || direction == GRID_RIGHT)
            return slot == 30u ? 31u : 30u;
        return slot;
    }
    if (guests && row == 4u && direction == GRID_DOWN) {
        *entry = slot;
        return 30u + (col >= 3u);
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
