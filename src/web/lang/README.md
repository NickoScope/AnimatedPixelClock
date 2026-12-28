# The pages in two languages

Every web page of the panel is shown in English or Russian, as its reader likes: the button EN / RU stands in the bar of each page.
The choice is kept in the browser, so two people may read the same panel each in his own language. Without a choice the browser's
language decides.

- A page is written in one language and says which: `<html lang="ru">`. It loads `/lang.js` in its head, and that is all it does.
- `lang.js` finds each text in the dictionary and shows its pair: what stands in the page, what the page's script writes later, hints
  and labels, `alert` and `confirm`, and what the panel answers.
- The dictionary is `*.tsv`: English, a tab, Russian. A text a script puts together from pieces and numbers is translated by its
  pieces, so each piece is a line. `same*.txt` holds what needs no pair: names, units, code.
- `data-own` on an element: these are somebody's own words (the agent's answers, names of files), leave them.
- `window.T(text)` translates, `window.LANG` is `en` or `ru`, `window.langLeft` collects what had no pair.

After changing any text of a page or an answer:

    python3 tools/lang/lang.py strings      # what has no pair yet, with the file it comes from
    python3 tools/lang/lang.py gen          # src/web/lang_js.h
    python3 tools/lang/lang.py check        # run_tests.sh does it too: a text without its pair does not pass
