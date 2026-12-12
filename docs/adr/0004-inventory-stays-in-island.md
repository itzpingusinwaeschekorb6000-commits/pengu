# 4. The inventory stays in Island

- Status: accepted, 2026-12-12
- Decided by: 💡 Claude in an architecture review; the user delegated the call

## Context

The review suggested one economy module owning the balance, the payouts,
buying and the inventory, leaving Island as only the map.

## Decision

Keep the inventory in Island and the balance in Profile. What can be placed
is "owned minus placed", so placing and the inventory belong together;
moving them apart would only move complexity and need a save migration.
`HabitBook` keeps the payout and refund rules, which are well tested.

What did change: `HabitBook` now reports each payout with `paidOut(fish)`, so
QML no longer diffs the balance to show "+N". The `fish >= price` check in
the shop delegate is a one-line display rule and stays there.

## Revisit when

- sardines are earned or spent in a third place (focus sessions, gifts
  between friends), or
- prices or discounts start to depend on more than the item.
