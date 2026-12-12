# Shop

The shop is a grid of items with prices in sardines. Searching, sorting and
filters narrow it; tapping a single item buys one into the inventory (an item
with variants opens its variant page first). Buying shows "<item> bought.
Place it in build mode." and an "Added" mark; too few sardines shows "Not
enough sardines yet. Finish some habits!".

## Sub-features

- `shop-search` finds items by name in the current language and English.
- `shop-buy` buys one item and takes its price.
- `shop-too-poor` refuses a purchase without enough sardines.
- `shop-variants` opens an item's variants and buys one.

## How to get to it (user POV)

- Press `S`, or choose the cart button on the island screen.
- In build mode, choose "Shop" in an empty tray.

## Driving it with bin/shot

Preconditions:

- Baseline fresh save: 10 sardines, nothing owned beyond the starting camp.

- **Search and buy.** `run shop-buy 'key:S' 'wait:400' 'tap:Search items' 'type:shell' 'wait:300' 'tap:Shells' 'wait:200' 'png:bought.png'`.
  `bought.png` shows the toast "Shells bought. Place it in build mode.",
  "Owned 1", "Added" and 5 sardines at the top. `save.json` has
  `island.owned.shell == 1` and `profile.fish == 5`.
- **Too poor.** `run shop-too-poor 'key:S' 'wait:400' 'tap:Search items' 'type:lighthouse' 'wait:300' 'tap:Lighthouse' 'wait:200' 'png:refused.png'`.
  The toast says "Not enough sardines yet. Finish some habits!" and
  `save.json` still has `profile.fish == 10` and no `lighthouse` in
  `island.owned`.

## Gotchas

- Items below the window's edge are not "visible": search (or sort) first
  instead of scrolling.
- The search field is found by its placeholder, "Search items".
- An item with variants ("Tiles", "Beach Hut") opens a page instead of
  buying; tap the variant's name there.
