# Build mode

Build mode edits the island: pick an owned item in the tray at the bottom
and click tiles to place it, drag placed things to move them, select one to
flip or remove it. Failures show a toast: "That needs solid ground. Terrain
tiles can extend the island.", "Something is already standing there.",
"None left. Buy more in the Shop.".

## Sub-features

- `build-place` places an owned item on a tile.
- `build-move` drags a placed item to another tile; water or an occupied
  tile is refused with a message.
- `build-flip-remove` mirrors a selected item or puts it back in the
  inventory.
- `build-terrain` extends the island with terrain tiles.

## How to get to it (user POV)

- Press `B`, or choose the pencil button on the island screen. "Finish" or
  `B` again leaves.

## Driving it with bin/shot

Preconditions:

- Baseline fresh save. The starting boulder stands on 17,14, the nest on
  14,13. Placing needs an owned, unplaced item: buy one first (see
  `shop.md`).

- **Move and a refused move.** `run build-move 'key:B' 'wait:400' 'dragtile:17,14,16,16' 'wait:300' 'png:moved.png' 'dragtile:16,16,22,14' 'wait:100' 'png:into-sea.png'`.
  `moved.png` shows the boulder on its new tile; `into-sea.png` shows "That
  needs solid ground…". `save.json` has the `boulder-small` object at
  x 16, y 16.
- **Buy and place.** `run build-place 'key:S' 'wait:400' 'tap:Search items' 'type:shell' 'wait:300' 'tap:Shells' 'wait:200' 'key:Esc' 'key:B' 'wait:400' 'tap:Rocks & Wood' 'tap:Shells' 'tile:15,15' 'wait:300'`.
  `out.png` shows shells on 15,15 and the tray "None owned yet.";
  `save.json` has a `shell` object at x 15, y 15 and `profile.fish == 5`.

## Gotchas

- `tile:` and `dragtile:` need the tile on screen. With the default camera
  the island and a ring of shallow water are visible (about 8–22 on both
  axes); 0,0 is not.
- A click lands on the picture under the pointer first: a tall tree's crown
  can cover the tile behind it.
- `Esc` in the shop clears the search first; one `key:Esc` is enough before
  `key:B` because `B` switches screens anyway.
