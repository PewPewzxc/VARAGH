# VARAGH changelog

VARAGH versions are listed first; the CrossInk history it builds on follows.

## [VARAGH v1.6.0] - 2026-12-28

**This is the last version for now.** I will not be maintaining VARAGH for the foreseeable future, because Xteink's
official firmware has become very good. Everything stays online, and anybody may carry it on
([CONTRIBUTING.md](CONTRIBUTING.md)).

An earlier test version was tried on a real X4 Pro on 15 December 2026. Everything added after that was checked with PC
tests and in the emulator; the X4 Classic version was only built and started. Settings, books, progress and highlights
are kept; every book is indexed once more when it is first opened.

### Added

- **One design for all screens:** yes/no is a switch, every choice is a sheet at the bottom with a tick, a page of its
  own has an arrow. Settings has nine groups, a Date & Time page (Gregorian, Persian or both calendars) and a Font &
  Size page with a live sample. The menu inside a book looks and works the same way, and the page above it changes
  while you choose. **Desk** is one more Home look: clock, dates, your book and six tiles.
- **Dictionary box beside the words:** it opens on the other half of the screen and never covers what you selected.
- **Picture zoom** (2 to 4 times): hold a picture, or use the menu.
- **Back to Previous Position** in the reader menu, after any jump.
- **Text files:** a chapter list, and Go to % for TXT and XTC.
- **Notes on highlights:** hold a highlight and choose Note.
- **Dark Mode at Night:** dark mode switches on and off by the clock (off by default).
- **Low battery message** at 10 and at 5 percent.
- **Browse Files** sorts by name, date, size or type; Persian and German names are in alphabetical order.
- **Persian menus are built in**, together with English and German. ẞ is a real letter, ۀ has its mark everywhere.
- The **hotspot has a password**, shown on the screen and in the QR code.
- Books with copy protection say so.

### Fixed

- **Dictionaries:** many long words that begin with the same 16 letters were never found; l'été, dog's, mußte,
  separable German verbs and Persian words typed with Arabic letters are found too. Damaged dictionaries no longer
  crash the reader.
- **Your data survives a power cut or a full card:** settings, progress, bookmarks, highlights, statistics and saved
  games are replaced in one step, and an unreadable file is never overwritten with an empty one.
- **File transfer:** a file gets its name only when it is complete; the folder with saved passwords cannot be deleted
  or read; other websites cannot send commands to the reader; WebDAV downloads send the whole file.
- **Reader:** the page and Home show the same percent, 100 % only on the last page; following a link no longer loses
  the place; statistics are kept when a menu interrupts reading.
- **Books:** chapter titles stay with their text; careless XHTML no longer cuts a chapter off; each chapter uses its
  own style sheets, so italics in quotes and similar styles appear; footnotes open at the right note; covers inside an
  SVG are found.
- **Pictures:** progressive JPEG covers are sharp, tall PNG covers are no longer garbled, landscape screenshots are upright.
- **Bluetooth:** pairing a second remote no longer forgets the first.
- **KOReader sync** understands positions of the newest KOReader. Catalogs show all entries and say why they fail.
- Crashes when waking up, opening a book right after a tap, opening a settings page, typing fast, or tapping while a list
  is being drawn.

### Changed

- **Faster (X4 Pro, X4 Classic):** the next page is drawn while you read; menus answer taps while the screen is still
  changing; books open faster; a chapter jump shows its first page at once.
- The Home key goes straight Home. Holding something opens its menu. Questions come before anything is deleted.
- **Smaller:** the X4 Pro file is 5,474 KB (1.3.2: 6,270 KB), although much more is in it. About 5,000 lines of unused and
  duplicated code were removed.
- 1.5.0 was never released; everything listed below for 1.5.0 is part of this version.

## [VARAGH v1.5.0] - never released (test build of 2026-12-13, part of 1.6.0)

Checked in the emulator only, not on a real reader. Books, settings and highlights are kept.

### Added

- **Single-Refresh Text (X4 Pro and X4 Classic):** smoothed text appears in one step instead
  of a black page that turns gray at the edges. A page turn took 0.72 s instead of 1.25 s in
  the emulator. On by default; Settings → Reader → Font Options switches it off.
- **Find in Book:** reader menu → More. Lists every match in the book with its chapter; tap
  one to open the page. EPUB only.
- **Pop-Up Footnotes** (off by default, Settings → Reader): a note opens in a window over the
  page, with "Full Page" for the old way.
- **Try Other Dictionaries** (off by default, Settings → Reader): a word the chosen dictionary
  does not have is looked up in the other installed ones.
- **Save Looked-Up Words** (Settings → Reader): writes the words looked up in all books, with
  meaning and book, to `lookups.csv` on the SD card for a spreadsheet or Anki.
- **Letter Spacing and Text Darkness** (both 0 by default, Settings → Reader → Font Options),
  for all books. Letter spacing leaves Persian and Arabic letters joined.

### Fixed

- File transfer (Wi-Fi, WebDAV, USB) could be tricked with short file names into handing out
  the files with saved Wi-Fi, OPDS and KOReader passwords.
- Opening the Wi-Fi screen could crash the X4 Pro and X4 Classic (also in 1.4.0).
- A menu-language file left over from an older version no longer blocks the new one: choosing the language downloads the right file.
- X3/X4: downloading a menu language and Check for Updates ran out of memory and failed.
- Words starting with a capital such as É or П are found in the dictionary.
- A line no longer breaks between a dash and the quotation mark after it, or inside a date.
- Text a book asks to show in capitals or small letters (CSS `text-transform`) is shown so.
- After a crash the reader writes the reason and recent errors to `/.crosspoint/error.log`.

### Changed

- **Books open faster (X4 Pro and X4 Classic):** 0.7 s instead of 2.1 s for a book opened
  before, in the emulator. The cleaning flash moves to the first page turn.
- **Waking into a book is faster** after a black-and-white sleep screen, the same way. A sleep
  picture with gray keeps the cleaning flash.
- **Safer updates:** the new version is read back and compared before it starts. If it cannot
  start, the reader returns to the previous version, when its bootloader supports that.
- **Smaller firmware:** hyphenation for French, Russian, Spanish, Swedish, Ukrainian and Polish
  is a download on the X4 Pro and X4 Classic (Settings → Reader → Page Layout). English, German,
  Italian and Portuguese stay built in; Persian needs none. The X3 / X4 keeps all of them.

## [VARAGH v1.4.0 "Cheetah" 🐆] - 2026-11-12 (pre-release)

A test release: checked in the emulator, not yet on real readers except where noted. Books,
settings and highlights are kept.

### Added

- **AirDrop from an iPhone, iPad or Mac (X4 Pro and X4 Classic):** File Transfer → Nearby
  Device → AirDrop. The reader appears as "VARAGH X4 Pro" or "VARAGH X4 Classic" in the
  AirDrop sheet. Each incoming file asks Accept or Decline, shows progress, and is saved to
  the `AirDrop` folder (30 MB and 200 files at most). A book can be opened straight from the
  Saved screen. Photos are also saved as a screen-size picture the reader can show. About
  6 KB/s, so it suits books and a few photos. Tried on a real X4 Pro with an iPhone.
- **Download Extra Files (X4 Pro and X4 Classic):** Settings → General → Download Extra Files
  fetches the Bitter font and six hyphenation tables over Wi-Fi (see Changed). Files already on
  the card are skipped.

### Fixed

- **"Memory error" when selecting a word:** on a page where a word with a real hyphen
  ("internet-capable", "Figure 5-2") broke at the end of a line, long-pressing any word showed
  "Memory error" and nothing could be selected or looked up. Memory was never short: the space
  for the joined word was counted one letter too small. In 1.3.1 and 1.3.2 on every reader.
- **Chapter headings in a smooth-scaling card font (X4 Pro and X4 Classic):** a heading that
  asked for more than 22 pt was drawn at body size. It is now drawn at 22 pt, as with the
  built-in fonts.
- **Word select names the real problem:** "Memory error" is shown only when memory really ran
  out; any other failure says "Page load error".

### Changed

- **Smaller firmware:** the X4 Pro firmware went from 6,270 KB to 5,454 KB with AirDrop added (about 1,100 KB free
  instead of 283 KB), the X4 Classic from 6,035 KB to 5,230 KB, the X3 / X4 from 5,922 KB to 5,801 KB. Where it came from:
  - **Bitter is a card font on the X4 Pro and X4 Classic** (as on the X3 / X4 since 1.3.1):
    640 KB. From the card it looks exactly as before, at every size from 8 to 22 pt. If Bitter
    was your font and is not on the card yet, the reader uses Lexend Deca until it is.
  - **Hyphenation for French, Russian, Spanish, Swedish, Ukrainian and Polish is read from the
    card on the X4 Pro and X4 Classic:** 115 KB. English, German, Italian and Portuguese stay
    built in. Without its file a language is not hyphenated; nothing else changes.
  - **Menu parts are built once instead of once per screen:** 72 KB.
  - **Menu fonts lost 235 rarely used characters** (historic Cyrillic, sub- and superscripts,
    most currency signs, math signs): 49 KB. A file name or book title using one of them shows
    a replacement mark in menus; text inside books is not affected.
  - **The Wordle word list is packed tighter:** 15 KB. The same 22,230 words.
- **Shared files are kept once:** the Bitter font and the hyphenation files live in the
  [card-files-1](https://github.com/PewPewzxc/VARAGH/releases/tag/card-files-1) release, the
  menu-language packs in `lang-38DB4203`. A later VARAGH version uses the same files unless a
  format or the menu text changes.
- **Codename:** 1.4.0 is "Cheetah", with a cheetah face after the version in Settings.

### For developers

- `scripts/build_guard.py` stops a build whose library links point at another checkout, and a
  second build in the same checkout.
- `test/emulator/word_select/run.sh` long-presses a word on hyphen, Persian, table and footnote
  pages in eink-qemu and fails on any word-select error.

## [VARAGH v1.3.2 "Lion" 🦁] - 2026-11-03

A small fix release on top of 1.3.1. Books, settings and highlights are kept.

### Fixed

- **Settings on Home with the buttons (X4 Classic and X3 / X4):** Up and Down skipped the last
  row, Settings, since 1.3.0 added the Apps row. Every Home row can be reached again.
- **Menu-language downloads on the X4 Pro and X4 Classic:** the reader looked for the packs in a
  release that does not exist (such as "1.3.1-x4-pro"), so a download from
  Settings → General → Language failed. They download again.

### Changed

- **One set of menu-language packs for every reader and version:** the 27 packs are the same on
  the X4 Pro, X4 Classic and X3 / X4. They are kept once, in the release named after the menu
  text they fit (`lang-ECA0AA6E` for 1.3.2), instead of 81 copies in every release. A new VARAGH
  version with the same menu text needs no new packs. A pack that does not fit the firmware is
  still refused.
- For copying by hand: one `varagh-v1.3.2-languages.zip` for every reader; put its `languages`
  folder on the SD card.

## [VARAGH v1.3.1 "Lion" 🦁] - 2026-11-03

Based on VARAGH 1.3.0, with ideas from CrossPoint 2.0. The same on the X4 Pro, X4 Classic
and X3 / X4 (only the X4 Pro's touch and light features differ). Books are laid out again
once, the first time each is opened.

### Changed

- **Faster picture pages:** while you read, the next page's pictures are prepared in the
  background (as the Xteink firmware does), so turning to them skips the wait. On the X4 Pro a
  picture page also skips one extra screen pass. About 1.2 s instead of 3–4 s on the X4 Pro,
  and about 2.5–3 s instead of 3–5.5 s on the X3 / X4.
- **Sudoku answer check:** when the grid is full but not solved, a panel says how many answers
  are wrong, with Show wrong, Clear wrong and Keep looking.
- **More Sudoku:** two harder levels, **Expert** and **Master**, beside Easy, Medium and Hard,
  and a **Daily** puzzle (one new puzzle each day, with the days in a row you solved it).
  **Explaining hints** say why a number goes in a cell ("Only number that fits", "Last empty
  cell", "Only place for 6") instead of only writing it, and offer Show answer when no simple
  step is left.
- **Sudoku settings** (Apps → Manage → Sudoku → Settings), a switch each: Explaining hints and
  Daily puzzle (on), Live mistake check, Repeated numbers, Number painting (pick a number, then
  tap cells), Fill last cell, 3-mistake limit, Restart button and More statistics (averages and
  daily runs), all off until you turn them on.
- **Clock stays right:** the time is fetched again on every Wi-Fi connect (at most hourly), not
  only the first time. New **Automatic Time Zone** (on by default) sets the GMT offset, summer
  time included, from where the network is; turn it off to set the offset by hand.
- **Live Clock** (off by default): the clock in the reader and on Home updates when the minute
  changes, with a quick no-flash update, and without counting toward full refreshes. Pages with
  pictures wait for the next page turn.
- **Settings is a list of groups** (as in CrossPoint 2.0): General, Display, Reader,
  Dictionaries, Controls, Library, Reading Stats and Network, each with an icon and a short
  line saying what is inside. All VARAGH settings are kept. The side buttons move through
  the list.
- **Menu languages:** every reader now builds in English and Deutsch; the other menu
  languages are downloads (Settings → General → Language), as on the X3 / X4 in 1.3.0.
  Keyboards and Persian reading are not affected.

### Added

- **Bluetooth page turner** (from CrossPoint 2.0): Settings → Network → Bluetooth Page
  Turner. Scan, pair a remote, map its buttons (next/previous page, next/previous chapter,
  Confirm, Back, reader menu). In a book the status bar says "Connecting Bluetooth…" until
  the remote links. The radio only runs in a book (and while pairing), stops before sleep,
  and pauses while a chapter is being laid out.
- **Drop caps:** a book's big first letter (CSS `::first-letter`, `initial-letter` or a
  floated letter) spans the first lines, with built-in and downloaded fonts. Persian,
  Arabic and Hebrew letters are left as they are.
- **Text sizes:** CSS `font-size` on paragraphs and headings, and browser heading sizes
  (h1 twice the text size). With Embedded Style off or in Light mode text keeps one size.
  Downloaded fonts (Bitter, NotoVazir and the others) do this too: the size is taken from
  the font sizes installed on the SD card, so installing more sizes gives closer matches.
- **Boxes:** CSS borders and light gray backgrounds around paragraphs. The gray is a light
  dot screen so the text on it stays clear.
- **Line breaks after hyphens and dashes** ("word—word" can break after the dash), also
  with Hyphenation off.
- X3 / X4: choosing Bitter in Font Options before it is on the card says where to get it
  (Font Options → Download Fonts) instead of changing nothing without a word.

### Fixed

- **Persian, German and pronunciations without extra fonts:** the built-in reading fonts now
  carry Persian letters (Vazirmatn, regular and bold) and the pronunciation letters dictionaries use
  (IPA, from Noto Sans), on all three readers. Persian text in a book, Persian and German
  words in a dictionary or flashcard, and pronunciations such as /θɪŋk/ or [haʊ̯s] no longer show as
  diamonds. A downloaded font without Persian letters (Bitter on the X3 / X4) borrows them
  from the built-in font.
- **Focus Reading in Persian books:** every word now starts in bold, as in English: the first
  40 % of its letters (at least one), with the letters staying joined where the bold ends and
  a half-space word (می‌روم) counted as one word. The built-in fonts carry a Vazirmatn bold for
  it, drawn a pixel heavier so it stands out on e-ink, with or without NotoVazir installed.
- **Mixed English and Persian:** a paragraph that starts with an English word reads left to
  right even when Persian follows, and brackets around English words inside a Persian line
  (such as language names in Settings download lists) face the right way.
- Books with thousands of chapters no longer run out of memory while opening.
- Highlights and the Add to… menu show the Flashcards folder's name once instead of twice.
- **Persian and Arabic:** a kasra (and kasratan, hamza or alef below) under a letter that
  reaches below the line (خ ج ع, final ر ن م) is drawn below it instead of inside it.
  The Kurdish letter ە joins the letter before it.
- Chapters without a DOCTYPE line no longer stop at the first `&nbsp;` or other HTML entity
  with "Chapter incomplete".
- A picture listed in a book's reading order is shown on its own page instead of the
  "malformed markup" message.
- With Hyphenation on, the lines beside a drop cap no longer split words in odd places
  further down the paragraph.
- Words no longer run together where a paragraph or heading starts mid-text, and CSS
  `inherit` keeps bold and italic.
- The chapter list opens on the sub-chapter you are reading, not the first one in that file.
- After three followed links, Back still returns from the newest one.
- X3: the battery gauge is told the real 650 mAh battery size, so the percentage stays
  right after the battery runs flat.
- Smaller fixes from CrossPoint: long Wi-Fi names are shortened, the last typed password
  letter shows correctly, CSS on very large books, and even word spacing with downloaded fonts.

## [VARAGH v1.3.0 "Lion" 🦁] - 2026-10-20

Based on VARAGH 1.2.1. Updating keeps your settings, books, reading progress,
highlights, flashcards and saved games. Books are laid out again once, the
first time each is opened (a fix for Persian text). Built and tuned for the X4 Pro.

### Also for the X4 Classic and X3 / X4 (same version, rebuilt 2026-10-21)

The readers without a touch screen now get Lion too:

- **Apps with buttons.** Apps is on the Home screen. A frame shows what is
  picked; the direction buttons move it and Confirm taps it. Hold Confirm on
  New / Give up. Clock: Left/Right change the month, Confirm the clock face.
- **Choices after a button selection.** In Menu → Look Up Word, hold Confirm
  on a word, add words with Left/Right, press Confirm: Look Up, Highlight and Add to appear, as on the
  X4 Pro. The side buttons pick one, Left/Right still change the selection.
- **Menu languages as downloads (X3 / X4 only).** English and Deutsch are
  built in, so the firmware fits. Every other menu language is offered in
  Settings → Language with "(download)" and comes over Wi-Fi from this
  release, or from the `languages` folder in the release zip copied to the
  card. A language takes about 15–35 KB of memory while it is used.
- Not on these readers: Control Center, front light, night light, warmth,
  Tap to Look Up and selection handles (they need touch or a front light).

### Added

- **Control Center.** Swipe down from the top edge of the screen.
  - **Light:** a thin slider with the percentage in its knob. The left half
    covers 0–20 %, so low light can be set finely. Round **−** and **+**
    buttons beside it always move exactly 1 %.
  - **Warmth:** a second slider, cold (snowflake) on the left and warm (flame)
    on the right, with its own − and +.
  - **Eight buttons you choose** in Settings → Controls → **Control Center**,
    from: Tap to Look Up, Wi-Fi, Dark, Touch lock, Light, Night light, Guide
    Dots, Focus Reading, Refresh, Sync, Sleep, Settings, Reading stats,
    Library, Apps, File transfer, Rotate, or Empty. Empty places are left out
    and the card gets shorter. A button is black while its setting is on.
  - **Wi-Fi:** a tap connects to a saved network in range; a hold opens the
    list of networks.
  - Only a swipe opens the Control Center; a tap on the top bar does what it
    did before.
- **Night light** (Settings → Display → Frontlight → Night Light, Night From,
  Night Until): from the evening time to the morning time the reader uses a
  second brightness and warmth, then returns to the day values.
- **Dictionaries** (Settings → Reader → Dictionaries): one page for every
  language you read.
  - A **tab per language**; **+** adds a language (English, Deutsch, فارسی,
    Français, Español, Italiano, Nederlands, Português, Русский, العربية,
    Türkçe, Polski) and holding a tab removes it.
  - Each language has its own **offline dictionary** on the card and a
    **first and second online source**. A language without a choice gets one
    from the card by itself, a dictionary in the same language first (such as
    German–German). If the card has none, the page says so and names the
    folder to copy one into.
  - A book looks words up in the dictionary of its language; Persian words use
    the Persian dictionary in any book.
  - **Keep Wi-Fi on in books** is on the same page.
  - Works with touch and with the buttons (Left / Right switch the language,
    Up / Down and Confirm pick a row).
- **More online sources:** **Datamuse** (English meanings from WordNet),
  **OpenThesaurus** (German synonyms) and **English Wiktionary** (meanings in
  English of German, Persian and other words), next to Wiktionary and
  Wikipedia.
  - The lookup popup names the source ("Online: Datamuse") and offers **Try
    Another Source**. Answers are saved per source.
  - When a word is not in the card's dictionary and Wi-Fi is already on, the
    online sources are asked by themselves. Without Wi-Fi nothing is fetched
    unless you choose Online.
- **Persian menus.** Persian is a menu language (System → Language), written
  right to left. A **Persian keyboard** (standard letter rows with پ چ ژ گ ک ی
  and a half-space key) is in System → Device → Keyboard layouts.
- **Caps Lock** on the keyboard: tap Shift twice or hold it; the key shows a
  bar under its arrow.
- **Better word lookup.** The dictionary's own list of word forms is asked
  first, then spellings with other capitals, then guessed forms: "nodes" finds
  node, "cats" cat (not CATS), "went" go, "kamen" kommen, "می‌روم" رفتن,
  "کتاب‌هایم" کتاب. Looking up several words tries the whole phrase first
  ("good fortune"), then the first word.
- **Resize a selection.** With Long Press on a Word set to **Ask** (now the
  default), drag the handles at either end of the selection, or press Right /
  Down / page forward to add the next word and Left / Up / page back to take
  one off. One press is always one word as it looks on the page.
- **Next in series** at the end of a book: the next book of its series comes
  first, from any folder.
- **Go** in Apps: 9×9, 13×13 or 19×19, against the computer (Easy, Medium) or
  two players. Tap a point twice to place a stone (the first tap shows where),
  or move with the buttons. Undo, Pass, Hint and a score at the end: after two
  passes, tap the dead stones, then Count (or Play on).
- **Tic Tac Toe** in Apps: classic or infinite (three marks each; the oldest,
  drawn faded, leaves next), against the computer or two players.
- **The Lion** on the boot screen and "1.3.0 Lion" in Settings.

### Changed

- **One icon style everywhere.** Every icon in the firmware (Home, Library,
  files, reader, keyboard, Control Center) is redrawn in one bold-line style
  made for e-ink: lines 2.8 px wide on whole pixels, no grey. The Wi-Fi icon
  now has the same size as the others.
- **Rotation turns the buttons and the touch screen with the page.** "Turned
  right 90°" and "Turned left 90°" (were Landscape CW / CCW) always turn
  exactly 90° that way, and the front buttons and touch follow, so the forward
  button is still forward. The separate "orientation aware" settings are gone.
  "Portrait 180°" is now called "Upside down", and a side button can be set to
  Turn Left 90°, Turn Right 90° or Turn 180°. The sleep screen is always drawn
  upright.
- **Battery icon:** a new design in every theme, with the percentage beside
  it, a bolt while charging and "!" at 15 % or less.
- **Hold buttons in apps** (New game, Give up) show "Hold to …" for two
  seconds when tapped, so it is clear they need a hold.
- **Long Press on a Word** is **Ask** by default for new settings.
- **Logs for finding slow spots:** `speed-log.csv` gets battery voltage, the
  time, which input and which screen refresh each page used, the steps of
  opening a book, Wi-Fi steps and each Control Center frame. A crash report
  names the firmware and its commit and keeps only the lines from before the
  crash.

### Fixed

- **Persian text:** Guide Dots sit in the right place in right-to-left lines,
  and Persian lines in dictionary entries are laid out right to left.
- **Sleep from the Control Center** restarted the reader instead of sleeping.
- **Wi-Fi:** the Wi-Fi event handler no longer writes logs from the Wi-Fi task
  (a suspected cause of an old crash on a failed connection).
- **Ask mode:** a word made of two pieces (a dash part, a quote mark, a style
  change inside the word) no longer needs two presses to add or remove.

### Known issues

- **Focus Reading in Persian books** does not bold the word starts yet; it is
  planned for a later version. English and German are not affected.

## [VARAGH v1.2.1 "Tiger"] - 2026-10-13

Based on VARAGH 1.2.0. Updating keeps your settings, books, reading progress,
highlights, flashcards and saved games. Built and tuned for the X4 Pro.

### Added

- **Tap to Look Up** (Settings → Reader, off by default; touch readers). A tap
  on a word in a book opens its meaning at once, with no holding. While it is
  on, a tap never turns the page: swipe left or right for that. Holding still
  selects several words. It needs a dictionary; without one, taps keep turning
  pages.
- **Long Press on a Word** (Settings → Reader): what lifting the finger does
  once a long press has selected a word or more.
  - **Look Up** (as before, the default) opens the dictionary at once.
  - **Ask** keeps the words selected and shows a bubble at them with **Look
    Up**, **Highlight** and **Add to…**, as a phone does. A tap anywhere else
    puts the selection away.
  - **Highlight** saves the selection as a highlight at once.
  - **Add to…** opens the list of Highlights categories at once.
  A word sent to **Flashcards** this way is looked up first, so the card gets
  its meaning; the dictionary popup opens and says that the card was added.
- **Hold to Select** is unchanged: it still sets only how long a finger rests
  on a word before it is selected. What lifting does is now Long Press on a
  Word, and a tap (shorter than that time) is Tap to Look Up. A tap always
  looks up, whatever a long press is set to; with the defaults everything
  behaves as in 1.2.0. FEATURES.md, section 3, has a table of every touch.
- **Book ratings.** Five stars with halves: tap the left half of a star for
  half of it, the right half for all of it, and the value that is set to take
  the rating away.
  - **End of book:** the end screen shows the book's title and asks for your
    rating.
  - **Book menu** (hold a book in Files or Library): **Rating** is at the top
    (the first row in Library, after Rename in Files), with its stars, and
    opens the rating screen.
  - **Reading Stats:** the stars are in the title strip of the book's card;
    tap the strip to rate.
  - **Library list:** a rated book shows its stars at the end of its row.
  A rating is saved the moment you give it, in `/.crosspoint/ratings.txt` (one
  line a book: stars, title, author, file; plain text you can open on a
  computer) and beside the reader's other data for that book. It follows a
  book that the reader moves or renames, such as into the Read folder.

### Changed

- **A new logo.** An open book with a V and a turning page replaces the "AP"
  mark on the boot screen, the default sleep screen and the web file manager.
  On the dark sleep screen it is drawn in light lines on black.
- **Apps stay open across sleep.** When the reader goes to sleep inside an app
  (Wordle, Sudoku, Chess, Checkers, the Clock, or the list of apps), waking it
  returns to that app, the way it already returns to the page of a book. The
  game is as you left it; Back leads to Apps and then Home as before. Holding
  Back while waking opens Home instead.
- **A stronger chess computer.** It now keeps its evaluation up to date move by
  move instead of adding up the board for every position, and remembers the
  positions it has already examined, so it sees further in the same thinking
  time. On a PC, with equal time for each move, it scored 78% in 140 games
  against the 1.2.0 computer. **Hard** thinks as deep as its five seconds
  allow; Easy and Medium look as far ahead as before and answer sooner.
- **Chess and Checkers use the processor better while the computer thinks.**
  The main loop no longer spins, the thinking task rests a tick every 50 ms
  instead of after every thousand positions, and the screen refresh that shows
  your move no longer slows the processor under the thinking that has already
  started.

### Fixed

- **Online lookup with "Keep Wi-Fi On" could hang.** With Wi-Fi connected but
  the internet slow or gone, "Looking up" could stay on the page for minutes
  with no way out. Now Back (the Home key) gives a lookup up at once, the site
  gets 8 seconds at any one step and a lookup 20 seconds in all, and a site
  that does not answer ends the lookup instead of being asked up to three more
  times. If Wi-Fi is connected and Wiktionary cannot be reached, the reader
  says so and stays in the book instead of restarting into its Wi-Fi mode. The
  restart route has the same time limits.
- **Fewer requests for a word that is not there.** A missing English word took
  four requests and takes three; a German word with a capital first letter is
  asked for together with its lower-case spelling in one request.
- **Saved online answers** are no longer limited to 4,000 words a language
  (past that, every new word silently pushed an old one out). Saving a word
  and checking for a saved one read the list an entry at a time instead of
  loading all of it, and a power cut while a word is being saved can no longer
  lose the list.

### For developers

- `CrossPointState::lastSleepApp` (in `state.json`) holds one of
  `AppsActivity`'s resume numbers; `ActivityManager::sleepResumeApp()` finds
  the open app by activity name and `goToApps(resumeId)` opens the list with
  that app on top. The note is cleared before the app is opened, so an app
  that fails to open is not tried again on the next start.
- `chess::Position` carries `lock`, `placed` and `heavy` next to `hash`
  (`recompute()` replaces `recomputeHash()`); `chess::SearchOptions::table`
  takes caller-owned memory for the transposition table (12 bytes an entry;
  `ChessActivity` takes 16,384 entries from PSRAM while it is open).
- `HalPowerManager::beginBackgroundJob()` / `endBackgroundJob()` keep
  `beginPanelWait()` from lowering the clock; `GameThinker` holds one while its
  job runs, and has `requestStop()` / `stopRequested()` for a job that is
  abandoned rather than waited for.
- `HttpDownloader::DownloadOptions` has `timeoutMs` and `httpStatus`;
  `OnlineDictionary::fetch()` takes `FetchOptions` (time limit, cancel) and can
  return `Cancelled`. `onlinedict::Extractor` reads an answer for two spellings;
  `probeUrl()` is gone.
- Asking de.wiktionary for two titles returns the text of one page only, the
  capitalised one first, whatever the order asked. That is why only a
  capitalised word is combined with its other spelling: the other way round
  the answer would be the wrong word.
- `CrossPointSettings::tapToLookUp` and `wordHoldAction`;
  `DictionaryWordSelectActivity` takes the release action and draws the bubble
  (`finishTouchSelection`, `layoutAskBubble`, `handleAskInput`);
  `WordSelectNavigator::renderCompletedSelection`;
  `DictionaryDefinitionActivity::addToCategoryOnEnter`.
- Ratings: `src/util/BookRatingText.h` (pure, host-tested) and
  `src/util/BookRatings.*` (the list and the per-book copy, `Index` for
  lists), `src/components/StarRating.h` (the large stars and their hit test),
  `BookRatingActivity`, `FileBrowserAction::Rate`,
  `FileBrowserActionActivity::MenuItem::valueText`.
- A rating given where no author is known (Files, Reading Stats) keeps the
  title and author its line in `ratings.txt` already has.
- Logo: `src/images/varagh-logo.png` is the master drawing;
  `scripts/generate_logo.py` writes `src/images/BootLogo192.h` (the shadow as
  a dot screen) and `web/assets/logo.png` from it. The web portal's dark
  theme inverts the logo (`--logo-filter`).
- The menu symbol font (`ui_symbols_10`) has three more glyphs: U+2605, U+2606
  and U+2BEA, the stars of a rating in a line of text
  (`lib/EpdFont/scripts/generate-ui-symbols.sh`).

## [VARAGH v1.2.0 "Tiger"] - 2026-10-07

Based on VARAGH 1.1.1. Updating keeps your settings, books, reading progress,
highlights and flashcards. Built and tuned for the X4 Pro.

### Added

- **Apps** on the Home screen (touch readers, every theme; in Cover Grid it is
  the icon of four squares in the row under the covers):
  a tile per app with its icon and a line about what is going on in it.
  **Manage** (top right) lists the apps with a switch each; an app that is
  switched off is only hidden. Apps are part of the firmware: a hidden or
  closed app uses no memory, processor time or battery. **New** and **Give
  up**, in the top right corner, have to be held and fill while you hold them.
  Every app screen uses the same margins and gaps.
  - **Wordle**: a full QWERTY keyboard with tall keys that show what is known
    about each letter (black = right place, grey = other place, faded = not in
    the word). About 1,900 everyday answer words, and every five-letter English
    word of the VARAGH English dictionary (about 22,000) is accepted as a guess.
    Tap any box of the row you are typing to put the next letter there, so the
    boxes can be filled in any order. Taps made while the screen is still
    refreshing are kept. **Give up** sits in the top right corner and has to be
    held; it fills while you hold it. The round is saved; after it, the keyboard
    gives way to your statistics, and **Look up word** opens the answer in your
    English dictionary.
  - **Sudoku**: tap a cell, then a number. Every puzzle has exactly one
    solution; Easy and Medium can be solved without guessing. A cell can hold
    several small numbers until you write its answer: switch **Notes** on and
    the number keys write small numbers, or hold a number key for half a second
    to write the other kind without switching. **Fill** writes the still
    possible numbers into every empty cell at once, and an answer removes its
    number from the small numbers in the same row, column and box. Also Undo,
    Erase and Hint; the row, column and box of the selected cell are tinted and
    equal digits are ringed; each number key shows how many of that digit are
    still missing. A wrong digit is not marked and mistakes are not counted
    while you play: finding them is part of the puzzle (the count is shown once
    the puzzle is solved). The level stands in the header, next to **New**,
    which has to be held. The grid, the solving time and the best time per
    level are saved.
  - **Chess**: against the computer (Easy, Medium, Hard) or two people on one
    reader, as White or Black. Tap a piece and dots show where it may go; the
    last move is marked. Full rules, including castling, en passant, promotion
    with a choice of piece, stalemate and the draws by repetition, by 50 moves
    and by too few pieces. Undo, Hint and Flip. The computer thinks for at most
    1.5, 2.5 or 5 seconds, depending on the level, on a task of its own, so
    Back always answers. The game is saved after every move.
  - **Checkers** (American / English rules): against the computer or two
    players. Pieces move and capture forwards, kings one square in any
    direction; a capture must be taken and a multiple jump finished; a piece
    reaching the far row is crowned and its move ends. Undo and Hint.
  - **Clock**: the time above a month calendar, repainted once a minute while it
    is open. A tap on the clock steps through three faces: large digits, an
    analog clock, and a calendar with the Persian day under every date. The
    Persian (Solar Hijri) date is shown in Latin letters ("14 Mehr 1405"). The
    arrows or a swipe turn the months; a tap on the month's name returns to
    today. It uses the reader's clock, time zone and summer time from Settings
    and does not keep the reader awake. **Settings** on the Clock's row in
    Manage: the clock face, the Persian date on or off, the first day of the
    week (Monday, Saturday or Sunday) and the week number on or off.
- **Clock & Calendar sleep screen** (Settings > Display > Sleep Screen): the
  weekday, a large day number, the month, the Persian date and the month's
  calendar with today marked, following the Clock settings. The reader is off
  while it sleeps, so the screen shows no time; the date is the one of the
  moment it went to sleep.
- **Online dictionary**: in a word lookup, Switch Dictionary now ends with
  **Online (Wiktionary)**. It asks Wiktionary in the language of the word
  (English, German or Persian) and, when Wiktionary has no entry, Wikipedia for
  a short summary. The answer is laid out like the VARAGH dictionaries and saved
  on the card, so the same word is answered offline from then on. Wi-Fi is only
  on for the lookup: the reader restarts into its Wi-Fi mode and back into the
  book, which takes roughly 10 to 15 seconds for a new word.
- **Online Lookup: Keep Wi-Fi On** (Settings > Reader, off by default,
  experimental): Wi-Fi is joined in the background while a book is open and a
  new word is fetched with the book open, without the two restarts. This costs
  battery for as long as a book is open; switching it on asks first. Whenever
  Wi-Fi is not there (no saved network, out of range, too little memory) the
  lookup takes the restart route as before.
- **Mirror RTL Page Turns** (Settings > Controls > Taps & Gestures, on by
  default) and a separate **Home** choice for the Home key; see
  [docs/controls.md](docs/controls.md).

### Changed

- **Carousel theme**:
  - A swipe that begins on a side cover moves the carousel once. Covers now
    answer to a finished tap only; before, touching a side cover selected it and
    the swipe then moved it a second time.
  - A slow drag across the covers counts as a swipe (before, only a flick
    finished within 0.7 s did).
  - Readers with PSRAM keep the picture of every carousel position in memory
    and prepare the other positions right after Home appears, so a swipe only
    waits for the screen. Before, each swipe drew or read the next picture and
    wrote it to the card.
- **Home, all themes**: Home no longer repeats its first screen refresh, which
  made it deaf to touches for about 0.7 s after it appeared.
- **Cover Grid theme**: Home is painted once when it opens. Before, it was
  painted, painted again unchanged and painted a third time with the covers.
- **Changing the theme**: the cover pictures of the new theme are prepared
  behind a single "Preparing covers" message and Home is then painted once,
  complete, instead of placeholders, a progress refresh per book and a repaint.

### For developers

- New host tests: the chess move generator against the published position
  counts (perft), chess and checkers games played out by the computer, the
  calendar arithmetic including Persian dates, Wordle, Sudoku and the text
  handling of the online dictionary.
- `HalPowerManager::setWifiIdleLowPowerAllowed` lets the idle clock drop while
  Wi-Fi is only kept associated; only the "Keep Wi-Fi On" setting uses it.

## [VARAGH v1.1.1 "Tiger"] - unreleased

Based on CrossInk v1.6.1 (release candidate) and VARAGH 1.1.0. Still "Tiger". Everything
CrossInk 1.6.1 adds is included (see [v1.6.1] below), and every VARAGH feature
stays: picture shading, Automatic indexing, fast SD card and chapter writing, the
PSRAM font copy, Persian/IPA fallback font, Highlights hub, flashcards, German
dictionary tools, swipe to delete, Summer Time and Faster Screen Link.

Updating keeps your settings, books, reading progress, highlights and flashcards.
Book pages are laid out once more the first time each book is opened (page
format v181), because CrossInk 1.6.1 changes how small pictures and dialogue
spacing are placed. Side-button settings move to the new per-button settings;
"Orientation Change" becomes Rotate Page CCW on one button and Rotate Page CW on
the other.

### Added (from CrossInk 1.6.1)

- **Library** replaces Recent Books: search, sort by title, author, date added,
  series, genre or recently read, hide finished books, and a cover grid for
  recently opened books.
- **TTF fonts**: put a `.ttf` font into the `fonts` folder and pick it like any
  other font (8–22 pt), with a TTF Rendering menu. Lexend Deca and Bitter are
  built in as TTF. NotoVazir and other `.cpfont` fonts work as before. Under a
  TTF reader font, Persian and IPA words still fall back to an installed
  `.cpfont` font that has them (NotoVazir); TTF fonts themselves are never used
  as that fallback.
- Small pictures inside a paragraph are drawn within the text line. They use the
  VARAGH picture shading like every other picture.
- Short- and long-press actions for each side button, including Rotate Page CCW,
  CW and 180°.
- Separate top and bottom status bars with left, centre and right slots.
- Footnotes can be chosen on the page; reading stats per book and an on/off switch.
- X4 Pro: chapter and book progress in the frontlight drawer; brightness and
  warmth move one step at a time.

### Added (VARAGH)

- **Go to % shows where you will land**: under the percent, the chapter title
  and the page in that chapter ("page 8 of 21"). The page count is exact for
  chapters already laid out with the current settings and marked with ~ when it
  is estimated from the chapter's size (CrossPoint issue #3739).

### Changed

- **Flashcards**: the end of a practice round now shows two separate numbers:
  what you tapped this round ("This round: 3 Know it · 1 Again · 2 skipped") and
  how many cards of the category are learned ("Learned: 5 of 20 cards"). A card
  counts as learned after Know it in several rounds (box 4 or higher), so one
  Know it alone does not raise the learned number. Saved progress is unchanged.
- Swipe left to delete now works in the Library list: sorted by Recently Read it
  removes the book from the recent books (the file stays), as in Recent Books;
  in the other sorts it asks before deleting the book file.
- Carousel Home reuses saved cover pictures after reading and prepares other
  covers only when shown (CrossInk #743).
- The X4 Pro Home button steps back through menus instead of jumping Home
  (CrossInk #770).

### Fixed (from CrossInk 1.6.1)

- EPUBs with unusual XML tags no longer open at "End of Book" (#790).
- Changing the global font applies to an open book that has no own settings (#772).
- KOReader sign-in rejects oversized server replies instead of crashing (#783).
- Persian and other right-to-left books turn pages in reading direction on swipe
  and tap.
- Dialogue spacing from empty inline spans is kept (#748).

### For developers

- Merged CrossInk `release/v1.6.1` (3b67ad68). FreeInk SDK moved to 8bbc44c with
  the VARAGH display/SD-card changes reapplied on top.
- `SECTION_FILE_VERSION` 181 / partial 0xE1: VARAGH numbers start at 181 so its
  page caches never match a CrossInk cache with the same number.
- `SdCardFontManager`: TTF sizes skip script-fallback (other family) files, and
  changing TTF render options frees and re-attaches the script fallback.

## [VARAGH v1.1.0 "Tiger"] - 2026-10-01

Based on CrossInk v1.6.0 and VARAGH 1.0.1. Tiger is a speed and picture-quality
release for the X4 Pro: pictures in books look smoother and sharper, chapters open
sooner, and the processor rests more. Some speed ideas were inspired by studying
[microreader](https://github.com/CidVonHighwind/microreader) (ideas only, no code).

Updating keeps your settings, books, reading progress, highlights and flashcards.
Books are not indexed again (the page layout format stays v78). Pictures you
already viewed are prepared once more the first time you see them. If your
Indexing Method was the old default (Full Section), it changes to the new default,
Automatic, once; any other choice stays.

### Added

- **Indexing Method: Automatic**, the new default (Settings → Reader → Indexing
  Method, and per book in Reader Options). It uses Full Section for chapters up to
  32 KB of text, which build in about a second and a half, and Incremental for
  longer ones. Long chapters therefore show their first page as soon as the first
  pages are laid out, instead of after the whole chapter; normal chapters behave as
  before and still have their final page count right away. The next chapter is
  still prepared in the background near the end of a chapter when it is one that
  Automatic builds in full. Full Section and Incremental remain available.
- **Settings → Display → Faster Screen Link** (off by default; X4 Pro screens with
  the SSD1677 controller): sends each screen image to the display at the chip's
  rated 20 MHz instead of 10 MHz. After turning it on you have 10 seconds to
  confirm the screen looks right, otherwise it switches back by itself; leaving
  Settings before confirming (also with the Home key) switches it back too. It can
  only be turned on on the reader, not from the web settings page.
- **Speed log** in `/.crosspoint/speed-log.csv` on the SD card: page turns, chapter
  indexing, pictures, opening books and loading Home, plus a battery reading every
  5 minutes. Chapter indexing is split into its steps (unzipping, styles, parsing,
  layout, hyphenation, fonts, pictures, writing, screen), and opening a book and
  loading Home are timed step by step. It holds timings and device state only,
  never book titles or text.
- Settings → System and the boot screen show the version as **1.1.0 Tiger** with a
  small tiger mark. Check for Updates still shows the full version string.

### Changed

**Pictures in books**

- Pictures are shrunk by averaging every pixel of the original instead of picking
  every n-th pixel, so lines and edges are no longer jagged.
- Greys are drawn with Floyd-Steinberg error diffusion instead of a 4×4 ordered
  (Bayer) dither: fine, even dots instead of a visible crosshatch, and smooth
  gradients in skies and faces.
- A levels step before shading maps everything at or below 16 to black and at or
  above 232 to white (with a linear stretch in between), so the paper of scanned
  pages and near-white backgrounds stay clean white instead of speckled grey.
- The new method is used for JPEG and PNG pictures that are shown at their size or
  smaller; enlarged pictures keep the previous method. Prepared pictures are cached
  in a new file type (`.pxt`), so pictures are prepared again once after updating.
- Before/after pictures: [FEATURES.md, section 7](FEATURES.md#7-speed-pictures-and-battery).

**Chapter indexing and the SD card**

- The X4 Pro runs its SD card at 40 MHz (the card's high-speed mode, as the stock
  X4 Pro firmware does) instead of 20 MHz: reads are about 70% faster. A card that
  cannot start at 40 MHz is retried at 20 MHz automatically (four tries at 40 MHz,
  then two at 20 MHz).
- Chapter indexing writes to the SD card in large pieces instead of one small write
  per value: when a whole chapter is built, all its pages and the page index are
  written through one 8 KB buffer; otherwise one page at a time. Writing had been
  about half of the indexing time.
- A chapter that builds in full in about a second (up to 32 KB) no longer shows the
  **Indexing** popup. Drawing the popup and the extra screen cleaning it forced on
  the next page took about 2.4 seconds, longer than the indexing itself. Larger
  chapters still show it.
- Letter shapes of SD-card fonts (such as NotoVazir) are kept in the X4 Pro's 8 MB
  memory (PSRAM) once read, so page turns and chapter indexing stop reading them
  from the card again.
- The book, picture and drawing code is compiled for speed (-O2) instead of size.

**Battery and responsiveness**

- Buttons and touch wake the processor immediately; after 1 second without input it
  drops to its low-power clock (was 3 seconds). On the X4 Pro it also stays at the
  low-power clock while the screen refreshes, since the screen does that work
  itself.
- The main loop gets a 12 KB stack on the X4 Pro (was 8 KB), leaving room for
  background indexing.

### Fixed

- Some PNG pictures showed a corrupted lower part: the PNG decoder's bundled zlib
  copied repeated data four bytes at a time even when source and destination
  overlapped. It now copies byte by byte (`scripts/patch_pngdec.py`).
- A PNG picture partly above the top of the screen could be drawn outside the
  screen buffer (memory corruption in portrait orientations).
- JPEG decoder: Huffman table setup no longer shifts by a negative count
  (undefined behaviour, now guarded; `scripts/jpegdec_patches/0004`). No visible
  change.

### Measured on an X4 Pro

Literata 14 pt with text anti-aliasing, VARAGH test builds before and after each
change:

| What | Before | After |
|---|---|---|
| SD card read speed | 2.0 MB/s (20 MHz) | 3.4 MB/s (40 MHz) |
| Indexing a 40-page chapter | 1.21 s | 0.73 s |
| … of which writing to the card | 0.62 s | 0.21 s |
| First page of a 256-page chapter | 7.7 s (whole chapter first) | only the first pages are waited for (Automatic) |
| Start of a chapter that was not prepared | popup + extra refresh (~2.4 s) | no popup for chapters up to 32 KB |

A page turn takes about 1.45 s, of which 1.37 s is the screen's own refresh with
anti-aliased text, so page turns are limited by the screen, not the processor.

### For developers

- New: `lib/EpdFont/FontFileMirror` (PSRAM font copy), `lib/Epub/Epub/converters/ToneMappedImage`
  (picture shading; output identical to `freeink::ImageToneMapper` with the levels
  table applied), `lib/SpeedLog` (speed log and `SpeedProfile` timers),
  `src/components/TigerMark`, `HalFile::beginWriteBatch` / `endWriteBatch`.
- New build scripts: `scripts/tiger_speed_flags.py` (-O2 for hot paths),
  `scripts/patch_pngdec.py`, `scripts/jpegdec_patches/0004-guard-negative-huffman-shifts.patch`.
- FreeInk SDK changes (in the full-source zip): `EpdBus::setSpiHz`,
  `FreeInkDisplay::spiClockHz` / `setSpiClockHz`, SD card at `SDMMC_FREQ_HIGHSPEED`
  with a 20 MHz fallback.
- Settings: `indexingMethod` gains `INDEXING_AUTOMATIC` (2); the settings file
  records `indexingMethodSchema` so the Full Section → Automatic move happens once.
- New tests: font memory copy, picture shading and its JPEG path, speed log, and
  chapter files written through one batch across 5,000 pages.
- Repository clean-up: removed files that only served CrossInk's own project and
  are not used to build VARAGH: AI assistant instructions (`AGENTS.md`,
  `CLAUDE.md`, `.claude/`), the CrossInk website (`site/`, `docs/index.md`,
  `docs/catalog`), `SCOPE.md`, the copy of CrossInk's README, CrossInk's release
  scripts, the code-style CI workflow and its helpers (`bin/`, `.githooks/`),
  `.clangd`, the Nix setup, template READMEs, unused pictures and the Tabler icon
  source submodule (the icons VARAGH uses are already converted). The README is
  shorter; details are in FEATURES.md.

## [VARAGH v1.0.1] - 2026-09-24

Based on CrossInk v1.6.0.

### Fixed

- X4 Pro: Settings → System → Check for Updates and KOReader Sync → Authenticate no longer crash and restart the reader. Both screens now get the same 16 KB drawing memory as the other Wi-Fi screens (CrossInk issue [#762](https://github.com/uxjulia/CrossInk/issues/762)).

## [VARAGH v1.0.0] - 2026-09-24

Based on CrossInk v1.6.0.

### Added

- Persian/Arabic books switch to an installed font that covers Arabic script for that book.
- On the X4 Pro, words the reader font cannot show (Persian, IPA) are drawn in an installed font that can (NotoVazir).
- German → English lookup: German stemming and repair of broken apostrophes/hyphens before lookup.
- Highlights hub on Home: Favorite Lines, Flashcards, custom categories, By Book; "Add to…" from the dictionary.
- Flashcards with Leitner boxes, Again / Know it, and a Practice button.
- Swipe a row left to delete it in files, recent books, highlights, bookmarks, lookup history and categories.
- Settings → Reader → Hold to Select (Fast / Normal / Slow / Very slow) and iOS-style selection handles.
- Settings → System → Device → Summer Time (Off / EU / US).
- IPA letters in the built-in menu font.
- Warning before any firmware update that a CrossInk release replaces VARAGH.

### Changed

- Name VARAGH and the AP logo on the boot screen, the sleep screen and the web portal.
- Online updates come from github.com/PewPewzxc/varagh releases.
- "Clippings" are called Highlights.
- The last selected dictionary stays the default.
- Word selection handles punctuation and hyphenated line breaks better.
- X4 Pro: the display power stage turns off 5 s after the last screen update.
- Faster glyph drawing and shared SD-font interval tables (CrossPoint #3633, #3616).
- Book page caches are rebuilt once after updating (layout format v78).

### Fixed

- IPA and symbol characters in dictionary definitions showed as boxes.
- Flashcards and saved entries showed boxes with SD-card reader fonts.

# CrossInk changelog

## [v1.6.1] - 2026-09-30

### Added

- Turn reading stats tracking on or off for the whole device or individual EPUB and XTC books, while keeping saved history and Time Left estimates.
- Assign separate short-press and long-press actions to the Left/Up and Right/Down side buttons; existing side-button layouts migrate to matching individual actions.
- Assign a side-button shortcut to flip the reading screen 180°, alongside clockwise and counterclockwise turns.
- TTF font support on ESP32-S3 devices. Whole-point sizes from 8pt to 22pt will be automatically available.
- Library replaces Recent Books with a searchable book list, and adds various book metadata sort options.
- Assign Library to power, long-press, button-chord, Home-button, or Quick Actions shortcuts to open the book list directly.
- Customize the top and bottom reader status bars separately, including item positions and progress bars, in EPUB, TXT, and XTC books. Each bar can be previewed where it appears while reading.
- Assign actions to upward and downward slides along either screen edge on touch devices.
- View a selected book's reading stats from its Library or File Browser action menu.
- Reset a book's reader settings from the in-reader Settings tab.
- View chapter pages and book progress in the X4 Pro frontlight drawer while reading.
- Add a Cover Grid Home theme on devices with PSRAM, showing the current book and six library covers.
- Show small EPUB images within the surrounding text line instead of separating them from the paragraph.

### Changed

- Set Power short-press and long-press to Sleep, Wake, or Sleep/Wake separately; holding Power can always wake the device. Chord shortcuts and the home button can also now sleep the device.
- Brightness and warmth gestures now respond while you drag, with longer swipes allowing finer one-point adjustments.
- Text drawing resolves clipping and screen rotation once per glyph, reducing work when painting menus and book pages.
- Library reuses its index on return visits and refreshes after file changes, instead of scanning the card every time.
- Home reads saved EPUB progress and chapter metadata without opening or indexing the book, and stops saved-item checks after the first file.
- Optional EPUB background work yields immediately when rendering is busy, keeping input polling responsive.
- SD-card fonts share identical character lookup tables across styles, reducing memory use and repeated card reads.
- EPUB reader menus now share five tabs across devices. X3, X4, and X4 Classic gain live font and margin previews, Reading Stats, and in-book transfer options.
- The on-screen keyboard now uses wider outlined keys with clearer spacing on touch and button devices.
- Long status titles shorten faster when they do not fit the screen.
- Leaving an EPUB or TXT reader releases rebuildable font buffers for other screens.
- Menu buttons now follow the device layout: Left/Right switch tabs and Up/Down select rows in reader menus and global settings.

### Fixed

- File Transfer choices no longer appear preselected when opened on a touch device.
- Saved clipping lists now show a scrollbar when more clippings are available below the visible rows.
- EPUB Safe Mode no longer pins inherited fonts and page layout as personal book settings.
- The X4 Pro Home button now steps back through dictionary lookup, chapter selection, and nested settings instead of jumping to Home.
- OPDS downloads now use the first listed author for filename templates when a catalog also lists translators or other contributors.
- Retain the CSS spacing supplied by empty inline spans.
- Improve stability when connecting to Wi-Fi for update checks and KOReader authentication on X4 Pro.
- Crash reports now identify the primary CPU core, show task names when available, preserve both cores' backtraces, and include the firmware ELF hash needed to decode them.
- Release clipping index memory after closing a book or clearing its clippings.
- Keep clipped text, exported excerpts, and chapter titles on complete characters when shortened.
- Keep clipping-selection button hints from covering book text.
- Changing a reader font with incremental indexing now returns after the current reading position is ready, instead of waiting for the whole chapter to be re-indexed.
- Release builds use the pinned PlatformIO core during nested ESP-IDF configuration.
- Adding the sleep moon to the last screen no longer flashes white in night mode.
- Waking the reader skips the intermediate loading icon refresh.
- Screenshot folder names keep complete non-English characters when shortened.
- Longer power-on instructions wrap on the finished update screen.
- Sticky now records periodic heap and PSRAM statistics over its ROM logging path.
- RTL EPUBs use reading-order swipe and tap directions.
- Korean text keeps natural syllable spacing when justified and wraps by word.
- Footnote choices can be selected directly on the reading page, with a list fallback for links without a visible target.
- Changing global font or page layout settings from the pull-down panel on touch devices now updates the open book when it inherits those settings.
- KOReader authentication now rejects unexpectedly large server responses to avoid crashes.
- EPUBs rewritten with alternate XML namespace prefixes now open normally instead of jumping straight to End of Book.
- Carousel Home screen reuses cached cover artwork after reading and prepares other positions only when viewed, while keeping progress, reading time, and menu choices current.

## [v1.6.0] - 2026-09-21

### Added

- EPUBs with stable page numbers can jump directly to a specific stable page from the reader menu.
- Hidden folders can be created using the web file manager now when prefixed with a dot.
- Choose whole numbers, one decimal, or two decimals for the book progress percentage in status bar settings.
- Two-finger Screen Rotation can be turned off in Settings > Controls > Taps & Gestures on multi-touch devices.
- Go to % and Go to Stable Page use a numeric keypad for typing an exact destination, including decimal percentages. Touch devices use the keypad exclusively; button-only devices keep the slider by default and hold Confirm/Select to switch to the keypad.
- Files can be renamed from the File Browser action menu while keeping reading progress, bookmarks, clippings, and recent-book entries linked to the new name.
- Firmware builds can include only selected UI languages to reduce flash usage while preserving English fallback.

### Changed

- PNG, XTC, and image-dithering scratch buffers use fewer heap allocations to reduce fragmentation.
- The shared settings catalog keeps its initial allocation instead of retaining unused vector capacity.
- SPI SD-card transfers are batched through the ESP32 hardware FIFO for faster reads.
- SD-card font prewarming releases temporary lookup buffers before allocating large glyph bitmaps.
- UC8179 grayscale images use a slightly longer waveform for stronger midtone separation.
- EPUB image preparation writes extracted data in chunks and reuses two cached images on PSRAM readers.
- Font menus and the web portal use a persistent catalog that loads one family's details at a time, preventing crashes with larger font collections.
- Web portal pages reuse browser-cached content after checking for firmware updates.
- Rapid queued EPUB page turns defer text anti-aliasing and image loading until the final page, making intermediate turns faster.
- Grayscale sleep screen images use the panel's direct grayscale waveform where supported, which folds the base frame into the grayscale pass instead of refreshing the screen separately first.

### Fixed

- The web EPUB optimizer now accepts books that use standard Adobe or IDPF font obfuscation, while leaving DRM-protected books unchanged.
- Frontlight schedule time pickers now use the compact number keypad from Go To screens.
- X4 Classic's left/right tilt direction labels now match the physical page-turn direction.
- Touch keyboards no longer show button-only hold and navigation hints.
- The web settings page no longer offers the Up + Down shortcut on devices that cannot use it.
- OPDS Wi-Fi selection and search entry stay awake while the user is actively choosing or typing.
- USB Drive exits cleanly when a connected host is unplugged without ejecting first.
- EPUB ordered lists show numbers, respect marker-free styles, and retain their container indentation.
- EPUB chapter layout releases rebuildable font caches first, reducing low-memory failures on X3/X4.
- KOReader Sync uploads retain exact text-node positions, including zero offsets and UTF-8 text.
- Saved clipping highlights now retain Focus Reading's custom-font glyphs instead of showing replacement characters.
- EPUB dictionary lookup can select an individual part of a hyphenated word.
- Short Power-button frontlight and touchscreen shortcuts in EPUB books no longer run the configured long-press action.
- Silent restarts now preserve the frontlight state instead of applying wake or schedule settings.
- The Home button now returns from Status Bars to the previous menu instead of leaving the reader.
- OPDS book downloads can follow secure redirects without sharing catalog credentials with the download host.
- Larger EPUB stylesheets work on PSRAM readers, including rules that hide duplicate images.
- JPEG-heavy EPUBs can use PSRAM for decoding on supported readers, leaving internal memory available for reading.
- Importing CrossPoint settings preserves tap and swipe modes without carrying over a stale reader touchscreen lock.
- Saved clippings no longer highlight unrelated single words at page boundaries when matching text after a layout change.
- Quick Lock sleep now respects the configured short Power-button wake behavior.
- Quick Lock now clears when the device wakes after an automatic sleep timeout.
- EPUB content marked with the HTML hidden attribute no longer appears in the reader.
- EPUB paragraphs without source indentation no longer gain a synthetic first-line indent.
- End-of-book selection remains consistent during concurrent redraws.
- Image dithering reports low-memory failures instead of aborting during buffer allocation.
- The debugging monitor plots CrossInk heap and PSRAM logs separately; ZIP failures identify the affected EPUB entry.
- Many progressive JPEG images that store brightness and color in separate scans now render instead of appearing blank.
- PNG sleep overlays preserve four evenly spaced grayscale levels on supported displays.
- Exiting Calibre Wireless on X4 now returns Home with one clean screen refresh instead of repeated blank flashes.
- Manage Fonts no longer crashes after Wi-Fi connects on ESP32-S3 readers.
- Editing font settings from the top drawer's global settings within a book now applies those changes when no per-book font settings exist.
- Per-book reading stats now write to a backup file first.
- Paragraph-alignment previews remain available on text-heavy pages instead of disappearing when the preview sample is full.
- Quick Actions assignments stay visible in button-combo settings, and X4 Classic can use the Up + Down shortcut.
- Sync Progress from the reader menu opens KOReader setup when credentials have not been configured.
- Button-combo settings no longer offer Sleep because the same combo cannot wake the reader.
- EPUB variation selectors no longer appear as missing-glyph boxes after otherwise supported symbols.
- Cancelling Word Spacing on button readers no longer briefly changes the slider value.
- The File Browser now displays decomposed Hangul and accented filenames copied from macOS correctly.

## [v1.5.1] - 2026-09-10

### Added

- Xteink X4 Pro and X4 Classic support, including device-specific firmware and USB Drive access; X4 Pro also supports direct USB file transfers.
- The built-in EPUB optimizer can keep cover art in color while still resizing it to a reader-safe baseline JPEG.
- Custom BMP boot screens, selected in the File Browser or rotated from `/bootscreen` or `/.bootscreen`; sleep screens can also be selected from any folder.
- Quick Lock, assignable button combinations, and shortcuts for Previous Page and Nearby Position Sync. Quick Actions can also be assigned to Power + Up and X4 Pro Home-button gestures.
- Configurable touch page-turn gestures, pinch-to-resize text, two-finger rotation and swipe actions, and a tap-to-hide reader status bar.
- Selectable keyboard layouts, switchable from the keyboard's language key.
- Clippings from dictionary lookups on touch devices, plus selection of text inside EPUB tables.

### Changed

- Touch EPUB readers use a half-height, five-tab menu. Sticky opens the menu with a swipe up and book details with a swipe down; X4 Pro frontlight controls include reading stats and reader shortcuts.
- Screen margins have separate Top/Bottom and Left/Right controls, adjustable up to 200 pixels.
- Night Mode applies system-wide on ESP32-S3 devices; frontlit readers can disable periodic full-screen refreshes.
- Waking keeps the sleep screen visible until the reader or Home is ready, unless a custom boot screen is enabled.
- Font choices show available point sizes, Download Fonts replaces the font-manager label, and Wi-Fi passwords are visible during entry.
- Reader controls, shortcut pickers, touch targets, and File Browser settings are easier to reach; Book Options is last in the button reader menu.
- EPUB indexing, image decoding, fonts, and reading-state updates use fewer resources; the web optimizer prefers natural boundaries when splitting chapters.

### Removed

- The undocumented X4 Pro power-button double-click frontlight toggle.
- Built-in reader-font emoticons and hand gestures; SD-card fonts retain emoji fallback support.

### Fixed

- Clipping highlights stay aligned after font changes, retain multi-paragraph text, and remain readable in Dark Mode. Selection stays on its final page, and browsing saved clippings responds reliably.
- Dictionary lookup respects landscape controls and selected fonts, handles repeated lookups more reliably, and returns to the reader cleanly when dismissed.
- EPUB tables retain column widths and wrap long labels; mixed-direction text, Arabic/Persian shaping, ruby annotations, and footnote styling render correctly.
- EPUB contents links, split-chapter navigation, footnote resumes, and end-of-book exits preserve the intended reading position.
- Large EPUBs, image pages, and SD-font preparation recover more safely from limited memory and SD read errors.
- XTC/XTCH page turns no longer overlap, tables of contents show all entries, and covers retain their grayscale detail. TXT font-size controls and Home progress work reliably.
- Quick Resume, custom sleep images, transparent overlays, and X3/X4 wake refreshes avoid blank screens, grid artifacts, and lingering images.
- Long-press shortcuts no longer trigger an extra action on release; Quick Actions, Quick Lock, and Dark Mode shortcuts respond consistently.
- Touch scrolling, page gestures, font-download cancellation, and reader settings behave reliably across orientations and UI scales.
- KOReader Sync preserves orientation and settings, handles missing remote positions, and avoids repeated screen flashes during network transitions.
- Nearby sync, OPDS search, file listings, and image actions handle input and errors more reliably; Calibre Wireless shows the full IP address.
- S3 sleep, charger detection, and power-button wake behavior are more reliable. USB Drive recovers from storage failures, USB transfers avoid watchdog errors, and updates reject firmware for a different board.
- Book-specific settings stay separate from global defaults, and Recent Books and KOReader credentials survive network restarts.

## [v1.5.0] - 2026-08-08

### Added

- X4 Pro readers can lock the Home button while reading, with a Power-button shortcut to toggle it.
- End-of-book suggestions can now be opened directly by tapping their rows on touch devices.
- Quick Actions lets readers assign up to five favorite reader commands to one Power, Back, or Menu shortcut.

### Fixed

- EPUB tables now lay out a row at a time in both Incremental and Full Section indexing, keeping regular tables readable without whole-table buffering.
- Touch support for Seeed Studio Sticky
- Nearby File Transfer can send EPUB, TXT, XTC, XTCH, PNG, and BMP files directly between two CrossInk devices without a Wi-Fi network.
- Recent Books and image-file long-press actions can send files directly to a nearby CrossInk device.
- Dictionary lookup and lookup history
- EPUB books can use a dedicated SD-card dictionary font while keeping a different reader font.
- EPUB books can set a dedicated dictionary font size independently of the reader font size.
- Dictionary font and size defaults can be set globally from Settings > Reader > Font Options, with per-book choices still taking precedence.
- Reusable dictionary SD-font builder with IPA coverage and per-family ZIP packaging
- RTC-enabled devices can now choose the date format and numeric separator shown in headers from Settings > System > Device.
- The web EPUB optimizer now splits oversized chapters into memory-friendlier sections before sending them to the reader.
- Reader indexing can now use `Incremental` or `Full Section` mode globally or per book; changing modes keeps the current chapter readable and applies when the next chapter needs indexing.
- Look Up Word can now be assigned to short- and long-press Power button shortcuts.
- EPUB readers can now choose from five word-spacing levels, from normal through extra-wide.
- EPUB inline-image pages on X3 now use the grayscale-aware display base before the image grayscale overlay, reducing the moment where images appear too dark before settling.
- EPUB publisher small-caps styling now renders ASCII lowercase text as smaller capital letters without needing extra font files.
- When incremental EPUB indexing runs out of memory at the first unindexed page, the reader now silently restarts once and resumes the book with a fresh heap.

### Changed

- PSRAM-equipped readers now keep EPUB grayscale and image-cache working buffers in external memory, preserving more internal RAM for layout and reducing repeated SD reads on image pages.
- Reader font sizes now persist as actual point sizes, keeping the closest matching size when font families or installed files change.
- SD-card fonts now include the built-in reader fallback stack for common symbols, emoji, and selected CJK glyphs while retaining Noto Sans fallback coverage.
- Downloadable SD-card fonts are now rendered with the same darker anti-aliasing as the built-in reading fonts.
- Full-section EPUB indexing now prepares one-page chapters and direct jumps to a chapter's last page, while avoiding repeated checks after the next chapter is ready.
- EPUB grayscale rendering now reuses its 8 KB strip buffer across stable pages, reducing repeated heap allocation and release during long reading sessions.
- Reading progress is now saved in batches during ordinary page turns, immediately after layout changes, and when leaving a book, reducing repeated SD-card writes without carrying stale pagination into the next session.
- SD-card font discovery now waits until a custom font is selected or font settings are opened, reducing SD-card work during normal startup with built-in fonts.
- EPUB page turns using SD-card fonts now prepare the next page's glyphs while the reader is idle.
- Dictionary lookups now reuse open index files for stem matching, reducing repeated SD-card work after a miss.
- The web file manager now batches directory listings into fewer network packets, improving large-folder response time.
- Firmware releases now identify the supported device type: X3/X4 or Seeed Sticky.
- Image-heavy EPUB chapters now index by reading image headers first and extract each full image only when its page is shown.
- EPUB books with repeated byte-identical stylesheets now parse each unique stylesheet only once when building caches.
- SD-card fonts now reuse their page-sized glyph buffers, reducing heap fragmentation during long reading sessions.
- Firmware builds now prioritize usable heap over oversized system timer stacks and maximum WiFi throughput, leaving more memory for reading and network operations.
- Downloaded-font size range options now show their actual point-size ranges instead of firmware build names.
- KOReader Sync and authentication, OTA updates, and OPDS browsing now restart into a lightweight network mode that leaves reader and Home data unloaded, providing more contiguous memory for WiFi and secure connections.
- The web file manager can now delete non-empty folders recursively and, when hidden files are shown, remove hidden or system-managed SD card items after confirmation.
- SD-font, OPDS catalogs, and other unneeded settings now stay out of memory while reading unless their settings are open.
- EPUB books can now keep more saved clippings without loading every clipping's text into memory while reading.

### Removed

- The font download manager no longer offers a Download All action; fonts can still be downloaded individually or updated together.

### Fixed

- Book menu tab navigation, popup scrolling, customized Reading Stats hints, and short button presses after low-power mode now work reliably.
- Sleep screens now honor the current orientation, avoid X4 transition flashes, fall back to a valid wallpaper when needed, and handle low-memory image decoding without rebooting.
- Choosing Set Cover uses the selected image in place, and Home no longer repeatedly generates missing EPUB covers.
- Finished-book suggestions are now collected before an EPUB is moved to `/Read`.
- Manage Fonts now opens and scans large catalogs more safely on X3/X4, reports low-memory failures instead of restarting, and returns to Font Options when cancelled.
- Network screens refresh cleanly on X4; long errors wrap correctly; saved Wi-Fi networks and KOReader connections recover more reliably after restart or a missing address.
- Translated Wi-Fi and clock labels no longer truncate text or time values, and clock sync no longer risks a reboot while saving settings on memory-constrained X3/X4 devices.
- KOReader Sync no longer crashes during time setup, re-triggers while connecting, or loses precise EPUB positions; CrossPoint-only data stays on the official CrossPoint Sync server.
- Firmware updates reject images for the wrong chip family, and saved Wi-Fi settings safely handle concurrent access and corrupted values.
- EPUB opening, reflow, and background indexing now handle fragmented memory more safely, retry recoverable work, remain responsive to input and setting changes, and show useful errors instead of rebooting or silently returning Home.
- Low-memory EPUB grayscale and sleep rendering now fall back safely without leaving stale display content.
- Full-section indexing preserves more memory for large chapters and cancels speculative work on page turns, keeping the reader responsive.
- SD-card font and clipping work now release temporary data at the right time, preserving memory for reflow, dictionary use, covers, and thumbnails on X3/X4.
- EPUBs with book-specific built-in fonts no longer load an unnecessary global SD-card font, and custom fonts retain ligatures.
- EPUB styling choices apply before style caches load; CSS-heavy books use less temporary memory; and disabling Embedded Style consistently skips unused stylesheet work.
- EPUB layout now keeps CJK ruby and spaces, Russian paragraph continuations, Focus Reading, underline/strikethrough runs, and right-to-left text correct.
- EPUBs with flowing `<br>` elements, image-led or decorative chapter headings, unsupported images, and dense final pages now lay out without excess gaps, clipping, dropped images, or misleading low-memory warnings.
- EPUB footnote and cross-reference previews now show complete notes, including targets in the middle of a paragraph.
- Saved EPUB positions, clipping highlights, and selections now stay accurate after font, orientation, or indexing changes; selections also remain readable in dark mode and on memory-tight pages.
- Dictionary misses can switch dictionaries without leaving the reader, and dictionary read failures now report an error instead of a false “not found.”
- Reader popups, KOReader Wi-Fi labels, Lyra battery headers, and the sleep message now remain correctly oriented and positioned.
- Manual refreshes preserve EPUB and TXT text anti-aliasing; XTC and XTCH status bars show the configured time-left estimate.
- Watchdog panics with captured diagnostics open crash reporting, while reset-only events return normally; power-button wake timing no longer depends on SD-card startup.
- The web file manager and uploads now handle simulator/device ports and stalled connections safely; unsupported settings stay hidden, and the optimizer removes empty chapter stubs without breaking table-of-contents links.

## [v1.4.0.1] - 2026-07-28

### Added

- Updates to support Xteink device detection so the correct display panel driver is used.

## [v1.4.0] - 2026-07-10

### Added

- Dashboard UI theme for the Home screen, showing the current book cover and reading stats.
- Nearby Position Sync for sending or applying the current EPUB position between two CrossInk devices over ESP-NOW.
- Web EPUB optimizer support for CrossInk location metadata, so optimized EPUBs can keep better progress and stable page numbers.
- Reading Stats support for XTC and XTCH books, including reader menus, Home and sleep screen stats, mark finished, delete stats, and preserving stats when clearing book caches.
- Web file manager image previews, so PNG, JPEG, BMP, GIF, and WebP files can be viewed inline before downloading.

### Changed

- Large EPUBs, SD-card font-heavy books, and cover thumbnails now open, index, and generate more reliably under low-memory conditions.
- Home and sleep screens now load more cover and thumbnail data only when needed, reducing reader startup work and reusing cached cover data where possible.
- Built-in reader font choices have been reduced to Lexend Deca and Bitter, reducing firmware size while keeping fallback glyph coverage.

### Removed

- Teensy firmware builds are no longer produced for releases or release candidates.

### Fixed

- EPUB render-mode and Safe Mode toast messages now clear reliably, even when the reader is low on memory.
- EPUB Reading Stats no longer drops unsaved page-turn counts after viewing the stats screen mid-session.
- KOSync is more reliable with many SD-card fonts installed, reducing low-memory failures during secure sync requests and uploads.
- Web file manager actions now handle filenames with special characters safely and reject unsafe rename characters before saving.
- Auto Turn interval settings and related action prompts opened from long-press shortcuts now stay open after releasing the shortcut button.
- EPUB footnote previews no longer show clipped status-bar labels or misleading reader progress indicators, and clipping selection now works from footnote previews.
- Font selection no longer reopens the font preview after choosing a font.
- EPUB chapters with stale publisher style data now rebuild it instead of opening without the book's styling.
- Large SD-card font EPUBs no longer overlap characters after font or line-spacing changes, and clipping selection can fall back to a built-in UI font when needed.
- EPUB cover and thumbnail generation is more reliable with custom SD-card fonts selected and optimized books under low-memory conditions.
- Web EPUB optimizer now preserves more PNG and SVG artwork on-device, including transparent PNGs, dividers, and images in malformed or XML-declared chapters.
- Unsupported SVG images in EPUB chapters are now skipped silently instead of triggering low-memory image warnings.
- Nearby Position Sync now silently restarts back into the reader after using ESP-NOW, matching other WiFi sync flows and reducing post-sync memory fragmentation.
- EPUB page cache loading now uses fewer small heap allocations, reducing fragmentation-related reader failures.
- EPUB grayscale page turns on X3 now use the grayscale-aware display base, reducing the moment where new text appears too dark before the anti-aliased overlay finishes.
- EPUB chapters with many inline anchors, footnote links, malformed XHTML, large publisher styles, or SD-card fonts are less likely to fail or get stuck on the indexing screen.
- EPUB opening and image rendering now recover from more low-memory conditions instead of rebooting, including landscape image pages and books that need lighter render modes.
- EPUB clipping selection now follows right-to-left line order when selecting Hebrew and other RTL text.
- Lyra Carousel no longer shows a blank carousel after returning from WiFi-related File Transfer screens and moving between the menu row and book row.
- Generated SD-card font packages now include the same core glyph coverage as built-in reader fonts.
- Manage Fonts no longer crashes while loading or reloading large SD-card font lists.
- Minimal Home no longer swaps to another recent book when returning from Settings when Back button is mapped to the first button.
- Cancelling a font download now stops on the first Cancel button press instead of needing several presses.
- The `Inverted` sleep cover filter now keeps book covers unchanged on Minimal and Dashboard sleep screens while switching the background to white.
- Rare EPUB open or thumbnail crashes during ZIP decompression are fixed.

## [v1.3.4] - 2026-06-24

### Added

- File Browser now indexes large SD-card folders so directories with many books can be browsed without loading every filename into memory at once.
- EPUB text clipping with saved highlights, clipping lists, and Kindle-style `/My Clippings.txt` export.
- `Create Clipping` is now available as a reader shortcut for short/long Power, long-press Menu, and long-press Back actions.
- Per-book EPUB options for font, layout, styling, reading aids, and render modes, including `CrossInk Default`, `Balanced`, and `Light` modes for difficult books.
- Arena allocator (`lib/Memory/Arena.h`) for burst-then-discard allocation patterns - reduces heap fragmentation during EPUB parsing and page layout over long reading sessions.
- Optimized EPUBs now store location metadata at `META-INF/x-locations.json`.
- X3 SD-card writes now use the RTC for file timestamps when the clock is available.

### Changed

- The EPUB reader menu now splits the growing menu into 3 screens, labels per-book settings as `Book Options`, and avoids showing duplicate `Orientation` controls.
- The `Inverted` sleep cover filter now flips Minimal and Reading Stats sleep screens to black text on a white background.

### Fixed

- Quick Resume no longer shows a blank page after EPUB next-chapter indexing.
- Calibre Wireless transfer status no longer stacks the last received-file message on top of the upload percentage.
- X3 Tilt Direction now labels left/right choices as `Left-Right` and `Right-Left`, with existing left/right preferences migrated to keep the same physical tilt behavior.
- EPUB layout now honors publisher page-break CSS, avoids stretching justified spaces before closing punctuation, and keeps large CSS rule sets in a smaller disk-backed lookup cache.
- EPUB first-open conversion now uses more compact OPF manifest lookups and streams cover-wrapper parsing to avoid large temporary heap buffers on books with huge manifests.
- EPUB chapters that run out of memory now retry with `Balanced`, `Light`, and final `Safe Mode` rendering before showing an error, apply the same fallbacks during next-chapter pre-indexing, and let book action menus reset a book's reader settings if Safe Mode still cannot open it.
- EPUB reader font-size changes now restore the current chapter position by content instead of jumping far backward after re-indexing.
- Reading Stats now use the reader's last live book time-left estimate instead of showing a separate fallback estimate.
- Per-book reading stats now migrate compatible legacy `stats.bin` files into the `stats_v5.bin` flow instead of resetting when only the old filename exists.
- Lyra Carousel Home menu rendering now avoids extra label allocations that could crash builds under low memory.
- Lyra Carousel Home cover refresh no longer risks a reboot when memory is tight after returning to or selecting a recent book.
- EPUB image-heavy chapters no longer risk a reboot while saving their reading cache under low memory.
- TXT readers now stay open when pressing a page-turn button at the end of the file.
- Long-press reader shortcuts that open another screen no longer close or confirm it again when releasing the shortcut button.
- RoundedRaff's header battery icon and percentage now sit lower to avoid clipping at the top edge.
- Lyra Carousel now keeps the Home header current when rendering the menu or restoring cached carousel frames, preventing stale battery and clock values while navigating between books.
- Web file manager multi-delete now handles larger selections without failing after a small batch.
- Portuguese EPUBs now use Portuguese hyphenation rules instead of leaving long words unhyphenated when Hyphenation is enabled.
- Progressive JPEG EPUB covers now render more smoothly in generated cover and thumbnail BMP assets.
- EPUB section layout now flushes long text runs earlier when Focus Reading or Guide Dots are enabled, reducing low-memory failures on difficult books.
- Footnotes in EPUBs with very large shared notes sections no longer cause long stalls when opened.
- Firmware updates now follow GitHub asset redirects before streaming the install.
- Tiled grayscale rendering now serializes display transfers on the shared SPI bus to avoid display glitches during SD activity.

## [v1.3.3] - 2026-06-13

### Added

- `File Browser Display` in `Settings > System > Files & Cache` for choosing one-line or two-line file browser rows across all themes, while preserving Minimal users' existing two-line display on upgrade.
- `Hide File Extension` in `Settings > System > Files & Cache` for expanding file-browser filenames by hiding the right-side extension label.
- Device Name in Settings > System > Device for customizing the KOReader Sync and Nearby Stats Sync device label.
- Additional shortcut options and new ability to add custom shortcuts for Long-press Back Action.
- Delete Reading Stats actions in the EPUB reader and book action menus for clearing one book's stats without deleting its cache.

### Changed

- CrossInk settings now save to `/.crosspoint/crossink-settings.json`, with a one-time fallback migration from `/.crosspoint/settings.json`, so switching between firmware builds is less likely to reset preferences.
- The X3 clock visibility setting is now phrased as `Hide Clock`, with existing `Show Clock` preferences migrated to the matching hide behavior.

### Fixed

- RoundedRaff's date shown in settings now sits lower on X3 devices instead of overlapping the battery.
- Clear Bookmark List now asks for confirmation before deleting a book's bookmarks.
- Clear Reading Cache now preserves per-book reading stats while continuing to leave all-time reading stats untouched.
- Moving finished EPUBs to `/Read` now consistently preserves reading progress, per-book stats, bookmarks, and resume state.
- Book settings option lists now return to the submenu they were opened from when pressing Back.
- Lyra Carousel now refreshes its cached Home icon row after OPDS, Reading Stats, or Bookmarks icons appear or disappear.
- KOReader Sync failure screens now wrap long error messages and shut down WiFi cleanly before returning to the book.
- Sleep Screen > Cover now generates the current book cover on demand instead of falling back to the dark sleep screen when the setting is changed after opening a book.
- File Browser now previews PNG images instead of trying to open them as EPUBs, and hides common macOS and Windows metadata files.
- File Browser now refreshes immediately after falling back to the root folder from a stale saved path.
- File Browser now stops loading oversized folders before low memory can crash the device and shows a memory error instead.
- TXT reader long-press Power page turns now work when Long Power Button is set to Page Turn.
- SD-card font read failures no longer risk a reboot while cleaning up the failed file read.
- Page Overlay sleep screens no longer force EPUB chapters to re-index after waking.
- Page Overlay sleep screens now use the current screen as the overlay background outside the reader instead of trying to rebuild a stale book page.

## [v1.3.2] - 2026-06-10

### Added

- Current date in the top-right Settings header on X3 devices.
- Dark Reader Mode for EPUB and TXT reading screens, plus shortcut actions for the power button and front-button long press.
- File Browser long-press folder action for choosing a custom sleep-image folder instead of only `/.sleep` or `/sleep`.
- Expanded X3 Reading Stats, including streaks, time charts, editable dates, all-time backups, reset controls, an idle-time threshold, and the `Minimal Stats` sleep screen.
- `Reset Reading Pace` in the EPUB reader menu when Time Left is enabled, for clearing only the time-left pace estimate while keeping book reading stats.

### Changed

- Display, Reader, and Controls settings now open list menus instead of cycling through options one by one.
- The X3 clock visibility setting is now phrased as `Hide Clock`, with existing `Show Clock` preferences migrated to the matching hide behavior.
- Reading time and time-left pace tracking now ignore page intervals longer than the configured idle-time threshold.
- Web portal pages now use shared templates, stylesheet, and logo assets, reducing on-device page size and improving browser caching.
- Already-cached EPUBs now open directly to the first page without an extra book-loading popup refresh.
- Reader font-size choices now show point sizes like `10 pt` instead of names like `Tiny`.

### Fixed

- Inverted reader menus now honor orientation-aware side-button navigation.
- EPUB book time-left estimates now wait for more session pace samples and use a progress-based floor after pace data exists, reducing swings from unusually short or long pages.
- Deleting an EPUB book cache now preserves that book's reading stats and pace data.
- X3 clock settings now have clearer UTC offset editing, and `Sync Date/Time` can use saved WiFi networks automatically.
- Home, Lyra Carousel, WiFi setup, and SD-card font flows now release memory more aggressively to avoid freezes or crashes on constrained builds.
- Vietnamese settings labels no longer show replacement diamonds after generated translation offsets shifted.
- KOReader Sync now lands correctly at chapter starts and shows more specific connection guidance.
- EPUB bookmarks saved under the old unstable path hash now show up again, including for books moved to `/Read`.
- SD-card font downloads now use versioned direct S3-hosted HTTP endpoints with CRC validation, avoiding GitHub release redirects and ESP32-C3 TLS stalls when loading the font catalog.
- EPUB text blocks now keep the book's alignment style when an inline image appears before the text.

## [v1.3.1] - 2026-05-28

### Added

- EPUB reading-position improvements, including bookmark anchors, bookmark preview snippets, and optional chapter/book time-left estimates.
- Nearby Reading Stats sync with separate totals for this device and all synced CrossInk readers.
- Per-server OPDS filename settings so downloaded books can use either Author - Title or Title - Author.
- EPUB render heap diagnostics that include the largest allocatable block, not just total free heap.

### Changed

- Moved the X3 reader clock into a new top-centered status bar and moved clock settings to Settings > System > Device.
- Reworked Display, Reader, Controls, in-reader options, and larger System settings groups so related options open as submenus.
- Improved OPDS and font download responsiveness by reducing progress-update overhead and temporarily disabling WiFi power saving during transfers.
- Book selection now shows a loading popup before EPUB indexing or cache loading begins.
- Delayed the automatic finished-book prompt until the reader leaves the chapter where they reach 99%.

### Fixed

- WiFi settings screen now keeps the displayed MAC address consistent with the router-visible WiFi address.
- Reader UI issues with inverted menu button hints, Lyra Carousel popups, and Auto Page Turn interval persistence.
- Web uploads and KOReader Sync progress saves now preserve progress, stats, settings, and valid resume data for refreshed book files.
- OPDS low-memory handling now shows a specific parser-buffer memory message and releases SD-card fonts before catalog loading.
- EPUB cache, CSS, table, SD-card font, and allocation failure paths now recover, retry, or stop cleanly under low memory instead of opening unstyled pages, failing unnecessarily, or risking a reboot.
- EPUB text with invisible word-joiner characters no longer shows replacement diamonds for missing font glyphs.
- Clarified the low-memory EPUB image warning so it says some or all images may be missing.

## [v1.3.0] - 2026-05-21

### Added

- Back/Cancel support while downloading books from OPDS catalogs.
- Recent Books long-press menu in both List and Grid views with delete, cache delete, completion, and remove-from-recents actions.
- Minimal sleep screen option that shows the current book cover and reading progress on a dark background.
- More detailed WiFi connection debug logs for scans, selected networks, status changes, disconnect reasons, and timeouts.
- 9pt `Itty Bitty` reader font size, plus build flags for omitting Itty Bitty and Large reader font assets in size-constrained firmware variants.
- In-reader confirmation message when a shortcut turns tilt-to-turn on or off.

### Fixed

- WiFi and OPDS connection-flow edge cases: manual Settings connections now show the connected status before continuing, copied or corrupted saved-password files are rejected before use, OPDS retries show loading before requests, and large OPDS feeds fail safely under low memory instead of rebooting.
- Reader and Home UI polish issues, including landscape status-bar settings, missing Vietnamese labels, File Browser and Lyra Carousel icon alignment, cover thumbnail artifacts, and duplicate Home progress/stat loading.
- EPUB cache and low-memory handling now use stable cache folder keys, migrate older cache folders where possible, rebuild stale section caches, lay out very long text blocks earlier, stream table fallback content when heap is tight, and clarify the warning text.
- Sleep-entry, network, and SD-card font download reliability improvements: cached sleep-screen assets are reused, OPDS pages idle normally after load, the X3 tilt sensor sleeps outside the reader, WiFi power saving is disabled during transfers, WebDAV stack usage is lower, longer stalls are tolerated, interrupted font files are retried, and active reader fonts are freed when needed.
- Remaining reader service edge cases, including an XTC chapter selector crash on memory-constrained builds, SD-card font size selection, SD-card font-size shortcuts skipping manually installed sizes, and KOReader Sync login compatibility with self-hosted servers that return valid JSON on success.

### Changed

- Modified upstream "page-as-sleep" behavior into a new `Sleep Screen > Quick Resume` option, which also keeps `Quick Resume on Timeout` on, and renamed the timeout-only toggle.
- Improved reader and browser menu behavior by moving the Footnotes shortcut above Select Chapter, wrapping long book titles in action menus, and reducing progress-screen repaint work during OPDS and SD font downloads.

## [v1.2.11.1] - 2026-05-15

### Changed

- Removed Medium font size from `xlarge` build to get it below the size limit

### Fixed

- Lyra Carousel is now included by activating the build flag `DCROSSINK_ENABLE_LYRA_CAROUSEL=1`

---

## [v1.2.11] - 2026-05-14

### Added

- New personal theme: "Minimal"
- Custom sleep timer picker so `Time to Sleep` can be set from 1 to 30 minutes instead of cycling fixed presets.
- In-reader Controls shortcut for customizing buttons without leaving the book.
- Bookmark cleanup shortcuts: hold Select on a bookmark to delete it, or hold Open on a book in Bookmarks to clear that book's bookmark list.
- Confirmation message after deleting a book's cache from the reader or File Browser.
- File Browser long-press action for deleting an EPUB or XTC book's cache.
- Downloaded-font size range setting so SD-card fonts can use compact, default, or large point-size sets.
- File Browser long-press action for marking EPUB books as finished or unfinished.

### Changed

- Hardened deep sleep entry by shutting WiFi down before waiting for the power button to be released.
- Raised the web file-transfer filename limit from 100 to 150 bytes so longer uploaded filenames are preserved.
- Made the in-reader Reader Options menu include the same Reader settings and actions as Settings > Reader.
- Split SD-card font descriptions and supported languages into separate lines in the font download screen.

### Fixed

- Inline EPUB images no longer disappear in landscape when their bottom edge slightly overlaps the screen margin.
- Reduced unnecessary low-memory image suppression for JPEG-heavy EPUB chapters and added CSS heap diagnostics during chapter rebuilds.
- Allowed wider inline JPEG images in EPUBs to render when they still fit the total pixel and heap safety limits.
- SD-card font picker no longer reopens immediately after selecting a font from Settings > Reader > Font Family.
- In-reader font-size changes now work for SD-card fonts.
- In-reader SD-card font changes now rebuild the current EPUB page layout consistently.

## [v1.2.10] - 2026-05-11

### Added

- `Recent Books View` setting so the dedicated Recent Books screen can switch between the classic list and a 3x3 cover grid.
- More flexible reader controls, including orientation-aware front/side button settings, nav-only or all-button front inversion, tilt page turn shortcuts, and side-button long-press rotation actions.
- Per-session auto page turn interval picker with values from 5 to 120 seconds.
- File Browser Home/Back long-press action for toggling hidden files and folders.
- EPUB rendering and diagnostics improvements, including visible `<hr>` separators and heap logs around section rebuilds, image extraction, page serialization, and sleep-cache rebuilds.
- Reader font coverage for block redactions, black-square ornaments, Greek category letters, and turned-comma punctuation (PR #104).
- Simulator tools for testing sleep/wake behavior and smoke-testing common screens and EPUB reader menus.

### Changed

- Reduced Controls settings section spacing so the grouped controls fit better on X3 screens.
- Made front reader long-press actions trigger when the hold delay is reached while normal page turns still trigger on release.
- Used the fast EPUB spine/TOC indexing path for books with 300+ spine entries so heavily split books build `book.bin` faster on first open.
- Allowed the web file manager and WebDAV to browse dot-prefixed hidden files when hidden files are enabled, matching the device file browser.

### Fixed

- Reader button and shortcut behavior, including X3 power-button wake filtering, folder delete long-press timing, and WiFi scan/connect screens that could not be exited while work was in progress.
- RoundedRaff home-menu, keyboard, and button-hint rendering issues so Settings remains reachable and compact labels no longer overlap or disappear.
- Font and glyph handling now reduces persistent SD-card font advance-cache memory, releases optional font caches before image extraction only when heap is tight, and shows a visible replacement symbol when compact UI fonts lack `U+FFFD`.
- KOReader Sync authentication diagnostics and an in-reader sync crash, including clearer handling when a server or proxy returns non-JSON content.
- EPUB text rendering for redactions, whitespace-only XHTML text nodes, simple black CSS span backgrounds, list bullets in `<li><p>...</p></li>` items, and very long base64-like text runs.
- EPUB image, thumbnail, and section-rebuild stability so image-heavy chapters use less temporary memory, scale images more reliably, avoid stale dimensions, and suppress optional image work earlier under heap pressure.
- EPUB low-memory and cache safety now skips optional next-chapter indexing and sleep-page cache rebuilds when heap is tight, fails safely with a malformed-book warning and Home exit path, rebuilds incompatible fork-written caches, and handles low-memory CSS parsing, truncated SD writes, invalid serialized strings, and failed temp-cache promotion.
- Home no longer crashes after clearing reading cache when the source EPUB cache is missing.
- Reader prewarm behavior now skips image decoding, keeps mixed-style font glyphs cached together, and avoids section rebuilds for render-quality-only option changes.
- Concurrent render/storage crashes are avoided by serializing `GfxRenderer` scratch-buffer access, shared SPI bus access, and failed SPI lock cleanup.
- Recent Books, EPUB/XTC thumbnail caches, deleted-folder metadata, and XTC cover scaling now keep cached book data in sync and grid covers fill their slots correctly.
- Simulator build configuration now lets SDL2 and simulator-provided network/OTA shims compile cleanly.

---

## [v1.2.9.1] - 2026-05-03

### Changed

- Cleaned up EPUB table rendering by removing synthetic row/cell labels and defaulting table cells to readable left alignment
- Allow simple EPUB tables with full-width note rows so a single `colspan` cell spanning the whole table no longer forces the entire table back to paragraph fallback

### Fixed

- Power-button shortcut conflicts outside the reader so reader-only actions fall back to `Confirm` while Sleep, Refresh, Screenshot, Sync Progress, and File Transfer remain real power actions.
- Potential crash when using `Go to %` in EPUBs.
- Potential crash when entering sleep with Page Overlay enabled if the cached EPUB page data is invalid.
