# Home paging hooks

Pages the Home menu in the list themes so no row runs under the button hints
(RST-21). The paging math is `src/readingstats/ui/HomeMenuPage.h`;
`test/reading_stats/home_layout/` checks it in every list theme.

| File | Line | Why |
| --- | --- | --- |
| src/activities/home/HomeActivity.cpp | 30 | Includes the Home menu paging helper. |
| src/activities/home/HomeActivity.cpp | 511 | Maps menu touches to the rows of the page on screen. |
| src/activities/home/HomeActivity.cpp | 639 | Draws one menu page; its height counts the cover tile, which fixes the upstream RoundedRaff height. |

## Behavior

- Rows that do not fit go to the next page. The page follows the selected row,
  so Down on the last row opens the next page and Up on the first row goes back.
- Rows end above the button hints. The page leaves `verticalSpacing` free
  there; Classic uses that space above its first row.
- No theme shows a page indicator on Home. RoundedRaff gets one page of rows,
  so its scroll bar stays hidden, as it did upstream.
- Flag off, Home keeps the upstream single-page menu and its menu height.

## Shared calls

Each hook sets values in its `#if`/`#else` branches, and one upstream call
below it uses them, so a later upstream edit to that call is made once:

- `mappedInput.rowTouch(...)` after line 511 takes `touchRows`, and the
  touched index adds `touchFirst`.
- `GUI.drawButtonMenu(...)` after line 639 takes `menuRect`, `menuRows`,
  `selectedRow` and `menuFirst`.

With the flag off these values are the upstream ones (`touchFirst` and
`menuFirst` are 0).
